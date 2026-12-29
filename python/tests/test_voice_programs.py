"""Voices of a program that the player has added: a real one, in a process of its own."""

from __future__ import annotations

import json
import sys
import time
import wave

import pytest

import spf
from spf import _voice_programs, narrator, runtime_loop

SPEAK = """
import json, pathlib, sys, wave
for line in sys.stdin.buffer:
    order = json.loads(line)
    if order["text"] == "die":
        sys.exit(1)
    if not order["text"]:
        pathlib.Path(order["file"] + ".txt").write_text("")
    elif order["text"] == "bad":
        pathlib.Path(order["file"] + ".txt").write_text("cannot say it")
    else:
        with wave.open(order["file"], "wb") as out:
            out.setparams((1, 2, 8000, 0, "NONE", ""))
            out.writeframes(b"\\x00\\x40" * 800)
"""


@pytest.fixture
def played(isolated_spf_runtime, tmp_path, monkeypatch):
    monkeypatch.setenv("LOCALAPPDATA", str(tmp_path))
    monkeypatch.setattr(_voice_programs, "_found", (0.0, []))
    folder = _voice_programs.home() / "mine"
    folder.mkdir(parents=True)
    (folder / "speak.py").write_text(SPEAK, "utf-8")
    voices = [{"id": "anna", "name": "Anna"}]
    data = {"name": "Mine", "command": [sys.executable, "speak.py"], "voices": voices}
    (folder / "voices.json").write_text(json.dumps(data), "utf-8")
    (_voice_programs.home() / "broken").mkdir()
    (_voice_programs.home() / "broken" / "voices.json").write_text("{", "utf-8")
    heard = []

    def play(path: str) -> float:
        with wave.open(path) as sound:
            heard.append(sound.readframes(1))
        return 0.05

    monkeypatch.setattr(narrator, "_play", play)
    yield heard, isolated_spf_runtime
    spf.stop_narration()
    _voice_programs.program.stop()


def live(until) -> None:
    end = time.monotonic() + 15.0
    while not until():
        assert time.monotonic() < end, "it did not come to this"
        runtime_loop.tick([], [], time.monotonic())
        time.sleep(0.005)


def get_ready() -> None:
    anna = _voice_programs.pick("anna")
    live(lambda: _voice_programs.program.warm(anna))


def windows_said(mock) -> list[str]:
    return [args[0] for name, args in mock.mutations if name == "speech_speak"]


def test_a_line_in_an_added_voice(played) -> None:
    heard, mock = played
    assert ("program:mine/anna", "Anna (Mine)") in [(v.id, v.name) for v in spf.voices()]
    get_ready()
    task = spf.spawn_task(spf.narrate("Привет", voice="program:mine/anna", volume=0.5), name="t")
    live(lambda: task.done)
    assert task.result is True and not windows_said(mock)
    assert heard == [b"\x00\x20"]  # half as loud
    assert not list((_voice_programs.home().parent / "voices_said").iterdir())


def test_windows_speaks_until_it_is_ready_and_when_it_fails(played) -> None:
    heard, mock = played
    for text in ("early", "bad", "die"):
        spf.spawn_task(spf.narrate(text, voice="Anna"), name="t")
        live(lambda text=text: text in windows_said(mock))
        if text == "early":
            get_ready()
    assert not heard and _voice_programs.program.state() == "the program has ended by itself"
    get_ready()  # and it is started again
    assert _voice_programs.program.state() == ""


def test_a_voice_of_windows_is_not_taken_for_another(played) -> None:
    _, mock = played
    spf.spawn_task(spf.narrate("Hey", voice="Mark"), name="t")
    live(lambda: windows_said(mock))
    assert _voice_programs.program.folder is None
