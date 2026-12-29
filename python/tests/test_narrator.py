"""spf.narrate: which voice, how long the line stays, where it is shown, silence of NPCs."""

from __future__ import annotations

import time
import wave

import pytest

import spf
from spf import _undo, narrator, runtime_loop


@pytest.fixture
def mock(isolated_spf_runtime):
    mock = isolated_spf_runtime
    narrator._asked_until, narrator._line_quiet = 0.0, False
    _undo._undo.clear()
    yield mock
    spf.stop_narration()


def live(until, seconds: float = 6.0) -> None:
    end = time.monotonic() + seconds
    while not until():
        assert time.monotonic() < end, "it did not come to this"
        runtime_loop.tick([], [], time.monotonic())
        time.sleep(0.005)


def say(*args, **how):
    return spf.spawn_task(spf.narrate(*args, **how), name="test")


def done(mock, op):
    return [args for name, args in mock.mutations if name == op]


def test_a_voice_that_reads_the_text() -> None:
    assert narrator._pick("Hello", "").id == "david"  # the one of Windows
    assert narrator._pick("Hello", "mark").id == "mark"
    assert narrator._pick("Привет, Mark", "mark").id == "irina"
    assert narrator._pick("こんにちは", "") is None


def test_the_line_lives_as_long_as_the_voice(mock) -> None:
    task = say("Look <there> & run", "Claude", volume=0.5, quiet=True)
    live(lambda: done(mock, "speech_speak"))
    assert done(mock, "speech_speak") == [("Look <there> & run", "david", 50, 0)]
    who, text, _ = done(mock, "show_subtitle_as")[0]
    assert "Claude" in who and text == "Look &lt;there&gt; &amp; run"
    assert done(mock, "quiet_npcs")[0][0] > 0 and not task.done
    mock.speech_now = 1
    live(lambda: task.done)
    assert task.result is True
    assert done(mock, "hide_subtitle_as") and done(mock, "quiet_npcs")[-1] == (0.0,)


def test_no_voice_is_no_silence(mock) -> None:
    mock.windows_voices = []
    task = say("Hey", seconds=0.2)
    live(lambda: task.done)
    assert task.result is False and len(done(mock, "show_subtitle_as")) == 1
    assert not done(mock, "speech_speak")


def test_a_new_line_ends_the_old_one(mock) -> None:
    first = say("One", quiet=True)
    live(lambda: len(done(mock, "speech_speak")) == 1)
    second = say("Two")
    live(lambda: first.done)
    assert not second.done and mock.speech_now == 0  # the old one has not silenced it
    assert done(mock, "quiet_npcs")[-1] == (0.0,)  # the second one lets NPCs speak
    spf.stop_narration()
    live(lambda: second.done)


def test_a_plate_over_a_menu(mock, monkeypatch) -> None:
    where = ["menu"]
    monkeypatch.setattr(narrator, "_covered", lambda: where[0])
    task = say("Under the menu", "Claude")
    live(lambda: "spf_narration" in mock.ui_surfaces)
    assert not done(mock, "show_subtitle_as")
    where[0] = ""  # the menu is closed while the voice goes on
    live(lambda: done(mock, "show_subtitle_as"))
    assert "spf_narration" not in mock.ui_surfaces
    mock.speech_now = 1
    live(lambda: task.done)


def test_a_recording(mock, monkeypatch, tmp_path) -> None:
    path = tmp_path / "line.wav"
    with wave.open(str(path), "wb") as sound:
        sound.setnchannels(1)
        sound.setsampwidth(2)
        sound.setframerate(8000)
        sound.writeframes(bytes(1600))
    played = []
    winsound = pytest.importorskip("winsound")
    monkeypatch.setattr(winsound, "PlaySound", lambda what, flags: played.append(what))
    task = say("Hey", sound=path)
    live(lambda: task.done)
    assert task.result is True and played == [str(path), None]
    assert not done(mock, "speech_speak")


def test_silence_ends_with_the_script(mock) -> None:
    assert spf.quiet_npcs(30)
    _undo.undo_for("")
    assert done(mock, "quiet_npcs") == [(30.0,), (0.0,)]


def test_a_longer_silence_outlives_a_line(mock) -> None:
    spf.quiet_npcs(100)
    task = say("Hey", quiet=True, voice=False, seconds=0.2)
    live(lambda: task.done)
    assert 90 < done(mock, "quiet_npcs")[-1][0] < 100
