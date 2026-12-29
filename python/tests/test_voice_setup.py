"""Whisper from the command line: the same files as in the core, and honest answers."""

from __future__ import annotations

import importlib.util
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


@pytest.fixture
def voice(tmp_path, monkeypatch):
    spec = importlib.util.spec_from_file_location("voice_setup", ROOT / "ai" / "voice_setup.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    monkeypatch.setenv("LOCALAPPDATA", str(tmp_path / "Игрок"))
    monkeypatch.setattr(module, "microphone", lambda: (True, "A microphone."))
    monkeypatch.setattr(module, "has_nvidia", lambda: False)
    return module


def test_the_same_files_as_in_the_core(voice) -> None:
    core = (ROOT / "src" / "Runtime" / "Whisper.cpp").read_text(encoding="utf-8")
    for address, sha256, size in (file for kind in voice.PACKAGES.values() for file in kind):
        name = address.rsplit("/", 1)[1]
        assert re.search(rf'{re.escape(name)}", "{sha256}", {size}\b', core), name
        assert address.split("/", 3)[3].rsplit("/", 1)[0] in core


def test_a_failed_download_leaves_nothing(voice, monkeypatch, capsys) -> None:
    monkeypatch.setattr(voice, "_run", lambda *a, **k: (6, "no such host"))
    assert voice.main("--voice-setup", []) == 1
    assert "no such host" in capsys.readouterr().out and not voice.folder("quick").exists()


def test_a_wrong_file_is_refused(voice, monkeypatch) -> None:
    def run(*command, cwd, longest):
        (cwd / command[command.index("-o") + 1]).write_bytes(b"something else")
        return 0, ""

    monkeypatch.setattr(voice, "_run", run)
    good, text = voice.setup("quick", tell=lambda _: None)
    assert not good and "not the expected file" in text and voice.installed() == []


def test_check_and_remove(voice, monkeypatch) -> None:
    assert voice.check() == (False, "Whisper is not installed: run --voice-setup.")
    assert not voice.setup("best")[0]  # no such card
    there = voice.folder("quick")
    there.mkdir(parents=True)
    (there / "ready").write_text("1")

    def run(*command, cwd, longest):
        assert (cwd / "check.wav").is_file()
        (cwd / "check.txt").write_text(" Hello\n there", encoding="utf-8")
        return 0, ""

    monkeypatch.setattr(voice, "_run", run)
    good, text = voice.check()
    assert good and "(quick) works" in text and not (there / "check.wav").exists()
    assert voice.recognise("quick") == (True, "Hello there")
    assert voice.remove()[0] and voice.installed() == []
