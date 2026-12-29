"""Voices of programs that the player has put next to SPF: any generator of speech can be one.

A folder in %LOCALAPPDATA%/TheElderPythonScrolls/voices with a `voices.json`:
    {"name": "My voices", "command": ["python", "speak.py"],
     "voices": [{"id": "anna", "name": "Anna", "language": "en"}]}
The program gets one JSON line for each thing to say, {"text", "voice", "file"}, and writes a 16-bit
wav under that name, or the reason why not under the name + ".txt". An empty text means: get ready
with this voice; an empty ".txt" answers that it is.
It ends when its input ends. SPF ships no such program and no voices for one.
"""

from __future__ import annotations

import contextlib
import json
import os
import shutil
import subprocess
import time
import wave
from array import array
from dataclasses import dataclass
from pathlib import Path

from spf._backend import get_backend
from spf.tasks import sleep

_PREFIX = "program:"
_GET_READY = 120.0  # seconds: models are large
_SAY = 8.0  # longer than this nobody waits for a line
_LOOK_AGAIN = 5.0


@dataclass(frozen=True, slots=True)
class ProgramVoice:
    id: str  # "program:folder/id"
    name: str
    language: str
    folder: Path
    command: tuple[str, ...]


_found: tuple[float, list[ProgramVoice]] = (0.0, [])


def home() -> Path:
    return Path(os.environ.get("LOCALAPPDATA", ".")) / "TheElderPythonScrolls" / "voices"


def _read(folder: Path) -> list[ProgramVoice]:
    data = json.loads((folder / "voices.json").read_text(encoding="utf-8-sig"))
    command = data["command"]
    if not isinstance(command, list) or not command:
        raise ValueError("`command` must be a list: the program and its arguments")
    title = str(data.get("name") or folder.name)
    return [
        ProgramVoice(
            f"{_PREFIX}{folder.name}/{one['id']}",
            f"{one.get('name') or one['id']} ({title})",
            str(one.get("language", "")),
            folder,
            tuple(map(str, command)),
        )
        for one in data["voices"]
    ]


def found() -> list[ProgramVoice]:
    global _found
    when, known = _found
    if when and time.monotonic() - when < _LOOK_AGAIN:
        return known
    known = []
    for file in sorted(home().glob("*/voices.json")):
        try:
            known += _read(file.parent)
        except Exception as exc:  # noqa: BLE001
            if not when:  # once
                get_backend().log_warn(f"[Voices] {file}: {exc!r}")
    _found = (time.monotonic(), known)
    return known


def pick(wanted: str) -> ProgramVoice | None:
    """By id, or by a part of the name."""
    key = wanted.casefold()
    known = found() if key else []
    exact = next((v for v in known if v.id == wanted), None)
    return exact or next((v for v in known if key in v.name.casefold()), None)


class _Program:
    """One at a time: a model may take gigabytes of the video card."""

    def __init__(self) -> None:
        self.folder: Path | None = None
        self.error = ""
        self._process: subprocess.Popen[bytes] | None = None
        self._file: Path | None = None  # what it is busy with
        self._since = 0.0
        self._ready: set[str] = set()
        self._count = 0

    def stop(self) -> None:
        process, self._process, self.folder = self._process, None, None
        self._ready.clear()
        self._drop()
        if process is not None:
            with contextlib.suppress(OSError):
                if process.stdin is not None:
                    process.stdin.close()
            with contextlib.suppress(OSError):
                process.terminate()

    def _drop(self) -> None:
        if self._file is not None:
            for path in (self._file, Path(f"{self._file}.txt")):
                with contextlib.suppress(OSError):
                    path.unlink(missing_ok=True)
        self._file = None

    def _fail(self, why: str) -> None:
        self.stop()
        self.error = why[:200]
        get_backend().log_warn(f"[Voices] {self.error}")

    def _start(self, voice: ProgramVoice) -> bool:
        if self._process is not None and self.folder == voice.folder:
            if self._process.poll() is None:
                return True
            self._fail("the program has ended by itself")
            return False
        self.stop()
        self.error = ""
        first, *rest = voice.command
        near = voice.folder / first
        program = str(near) if near.is_file() else shutil.which(first)
        if program is None:
            self._fail(f"there is no program {first}")
            return False
        # The game has a Python of its own: its settings would break that of the program.
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("PYTHON")}
        try:
            self._process = subprocess.Popen(
                [program, *rest],
                cwd=voice.folder,
                env=env,
                stdin=subprocess.PIPE,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
        except OSError as exc:
            self._fail(f"{first}: {exc}")
            return False
        self.folder = voice.folder
        return True

    def _ask(self, voice: ProgramVoice, text: str) -> bool:
        assert self._process is not None and self._process.stdin is not None
        self._count += 1
        folder = home().parent / "voices_said"
        name = f"{os.getpid()}_{self._count}.wav"
        order = {"text": text, "voice": voice.id.partition("/")[2], "file": str(folder / name)}
        try:
            folder.mkdir(parents=True, exist_ok=True)
            self._process.stdin.write(json.dumps(order, ensure_ascii=False).encode() + b"\n")
            self._process.stdin.flush()
        except OSError as exc:
            self._fail(f"the program does not listen: {exc}")
            return False
        self._file, self._since = folder / name, time.monotonic()
        return True

    def _whole(self) -> Path | None:
        """The file once all of it is written: the length in its head is put there last."""
        assert self._file is not None
        with contextlib.suppress(OSError, EOFError, wave.Error), wave.open(str(self._file)) as w:
            need = w.getnframes() * w.getnchannels() * w.getsampwidth()
            if need and self._file.stat().st_size >= need:
                return self._file
        return None

    def look(self) -> bool:
        """Is it free for the next line? Takes note of what has become of the last one."""
        if self._file is None:
            return self._process is not None
        why = Path(f"{self._file}.txt")
        if why.is_file():
            reason = why.read_text(encoding="utf-8", errors="replace").strip()
            self._drop()
            if reason:
                self.error = reason[:200]
                get_backend().log_warn(f"[Voices] {self.error}")
        elif self._whole() is not None:
            self._drop()
        elif self._process is None or self._process.poll() is not None:
            self._fail("the program has ended by itself")
        elif time.monotonic() - self._since > _GET_READY:
            self._fail("the program does not answer")
        return self._process is not None and self._file is None

    def warm(self, voice: ProgramVoice) -> bool:
        """True when the voice can speak at once. Else it is asked to get ready."""
        if not self._start(voice) or not self.look():
            return False
        if voice.id in self._ready:
            return True
        if self._ask(voice, ""):
            self._ready.add(voice.id)
        return False

    async def say(self, voice: ProgramVoice, text: str) -> Path | None:
        if not self.warm(voice) or not self._ask(voice, text):
            return None
        mine, end = self._file, time.monotonic() + _SAY
        while self._file == mine and self._process is not None and time.monotonic() < end:
            if (done := self._whole()) is not None:
                self.error = ""
                self._file = None  # the caller plays and deletes it
                return done
            if self.look():
                return None  # it has said why not
            await sleep(0.05, pause_in_menus=False)
        return None

    def state(self) -> str:
        if self.error:
            return self.error
        return "" if self._process is None or self.look() else "..."


program = _Program()


def set_volume(path: Path, volume: float) -> None:
    """winsound knows no volume."""
    if volume >= 1.0:
        return
    with wave.open(str(path)) as sound:
        shape, data = sound.getparams(), sound.readframes(sound.getnframes())
    if shape.sampwidth != 2:
        return
    louder = array("h", (int(v * volume) for v in array("h", data)))
    with wave.open(str(path), "wb") as sound:
        sound.setparams(shape)
        sound.writeframes(louder.tobytes())
