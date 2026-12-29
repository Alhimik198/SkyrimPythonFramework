"""A voice that belongs to nobody in the world: a line on the screen, said aloud."""

from __future__ import annotations

import contextlib
import html
import re
import textwrap
import time
import wave
from dataclasses import dataclass
from os import PathLike
from pathlib import Path
from typing import Any

from spf import _undo, _voice_programs
from spf._backend import get_backend
from spf.subtitles import time_to_read
from spf.tasks import sleep, spawn_task

__all__ = ["Voice", "narrate", "quiet_npcs", "stop_narration", "voices"]

_GOLD = "#D9A441"
_SPEAKING, _OVER, _FAILED = 0, 1, 2
_LONGEST = 1000
_AFTER = 0.6  # the line stays a little longer than the voice
_SCRIPTS = (  # letters -> the languages whose voices can read them
    (re.compile("[\u0400-\u04ff]"), ("ru", "uk", "bg", "sr", "be")),
    (re.compile("[\u3040-\u30ff]"), ("ja",)),
    (re.compile("[\uac00-\ud7af]"), ("ko",)),
    (re.compile("[\u4e00-\u9fff]"), ("zh", "ja")),
)
_OTHER_LETTERS = {code for _, codes in _SCRIPTS for code in codes}

_line = 0  # the newest line: an older one ends when it sees another number
_file_plays = False
_asked_until = 0.0  # silence of NPCs that a script has asked for by itself
_line_quiet = False  # silence that belongs to the line being said


@dataclass(frozen=True, slots=True)
class Voice:
    """A voice of Windows, or of a program that the player has added (its id begins "program:").

    `language` is like "en-US", empty when it reads any; `usual`: the one chosen in Windows.
    """

    id: str
    name: str
    language: str
    usual: bool = False


def voices() -> list[Voice]:
    """The voices of this computer. More of them: Windows settings, Time and language, Speech."""
    added = [Voice(v.id, v.name, v.language) for v in _voice_programs.found()]
    return _windows_voices() + added


def _windows_voices() -> list[Voice]:
    look = getattr(get_backend(), "speech_voices", None)
    return [Voice(*row) for row in look()] if look is not None else []


async def _by_program(text: str, wanted: str, volume: float) -> Path | None:
    """The line in the voice of a program; None when a voice of Windows has to say it."""
    if any(wanted.casefold() in voice.name.casefold() for voice in _windows_voices()):
        return None
    voice = _voice_programs.pick(wanted)
    if voice is None:
        return None
    path = await _voice_programs.program.say(voice, text)
    if path is not None:
        _voice_programs.set_volume(path, volume)
    return path


def _pick(text: str, wanted: str) -> Voice | None:
    """The wanted voice if it can read these letters, else one that can."""
    able = next((codes for letters, codes in _SCRIPTS if letters.search(text)), None)

    def rank(voice: Voice) -> int:
        code = voice.language.partition("-")[0].lower()
        if able is None:
            return 9 if code in _OTHER_LETTERS else (0 if voice.usual else 1 + (code != "en"))
        return able.index(code) if code in able else 9

    fit = [voice for voice in _windows_voices() if rank(voice) < 9]
    key = wanted.casefold()
    for voice in fit:
        if key and (voice.id == wanted or key in voice.name.casefold()):
            return voice
    return min(fit, key=rank, default=None)


def _covered() -> str:
    """What hides the subtitles of the game now: "panel" of Krypton, any "menu", or ""."""
    from spf._player_ui import get_ui
    from spf.plugins import invoke_plugin_command

    backend = get_backend()
    if backend.control_center_state()[0]:
        return "menu"
    with contextlib.suppress(Exception):  # not installed
        if invoke_plugin_command("Krypton", "state", {}).get("panel"):
            return "panel"
    ui = get_ui()
    return "menu" if ui is not None and ui.is_paused else ""


class _Screen:
    """The line itself: a subtitle of the game, or a plate where that would not be seen."""

    def __init__(self, who: str, text: str, color: str, seconds: float) -> None:
        self._who, self._text, self._color, self._seconds = who, text, color, seconds
        self._where: str | None = None
        self._plate: Any = None

    def show(self) -> None:
        from spf.ui import HudPanel

        where = _covered()
        if where == self._where:
            return
        self._where = where
        self._drop_plate()
        if not where:
            name = f"<font color='{self._color}'>{html.escape(self._who)}</font>"
            text = html.escape(self._text, quote=False)
            get_backend().show_subtitle_as(name if self._who else "", text, self._seconds)
            return
        get_backend().hide_subtitle_as()
        panel = where == "panel"  # it takes the right side of the screen
        self._plate = HudPanel(
            "spf_narration",
            x=0.32 if panel else 0.5,
            y=0.88 if panel else 0.95,  # its line of state is along the lower edge
            pivot_x=0.5,
            pivot_y=1.0,
            bg_alpha=0.8,
            font_size=22,
            show_in_menus=True,
            hide_when_paused=False,
        )
        line = f"{self._who}: {self._text}" if self._who else self._text
        self._plate.text(textwrap.fill(line, 50 if panel else 80))
        self._plate.show()

    def _drop_plate(self) -> None:
        if self._plate is not None:
            self._plate.destroy()
            self._plate = None

    def leave(self, newest: bool) -> None:
        """A newer line has taken the place already, the plate too: it has the same id."""
        if newest:
            self._drop_plate()
            get_backend().hide_subtitle_as()


def _play(path: str) -> float:
    global _file_plays
    import winsound

    with wave.open(path) as sound:
        seconds = sound.getnframes() / sound.getframerate()
    winsound.PlaySound(path, winsound.SND_FILENAME | winsound.SND_ASYNC | winsound.SND_NODEFAULT)
    _file_plays = True
    return seconds


def _hush() -> None:
    global _file_plays
    backend = get_backend()
    if hasattr(backend, "speech_stop"):
        backend.speech_stop()
    if _file_plays:
        import winsound

        _file_plays = False
        winsound.PlaySound(None, 0)


def stop_narration() -> None:
    """End the line that is being said."""
    global _line
    _line += 1
    _hush()
    _end_line_quiet()
    backend = get_backend()
    if hasattr(backend, "hide_subtitle_as"):
        backend.hide_subtitle_as()


async def narrate(
    text: str,
    who: str = "",
    *,
    voice: str | bool = True,
    volume: float = 1.0,
    rate: int = 0,
    sound: str | PathLike[str] | None = None,
    seconds: float = 0.0,
    quiet: bool = False,
    color: str = _GOLD,
    wait: bool = True,
) -> bool:
    """Say a line in the name of `who`, who need not be in the world: aloud and as a subtitle.

    `voice`: True takes a voice of Windows that reads the language of the text, a name ("Mark")
    prefers that one, False shows the text alone. A voice of an added program that is not ready
    or fails gives way to one of Windows. `volume` 0 to 1, `rate` -10 to 10. `sound` plays
    a wav file of yours instead (at its own volume). The line stays while it is said, at least
    `seconds`. Under a menu it becomes a plate. A new line ends the one before.
    `quiet`: NPCs are silent meanwhile. With `wait` it returns when the line is over.
    Returns False when nobody said it aloud: no fitting voice, or `voice=False`.
    """
    global _line, _line_quiet
    text = " ".join(str(text).split())[:_LONGEST]
    backend = get_backend()
    if not text or not hasattr(backend, "speech_speak"):  # nothing to say, or an older core
        return False
    _line += 1
    mine = _line
    _hush()
    length, spoken = 0.0, 0
    made: Path | None = None
    if sound is None and isinstance(voice, str) and voice and volume > 0:
        made = await _by_program(text, voice, volume)
        if mine != _line:  # another line, or stop_narration, came meanwhile
            if made is not None:
                made.unlink(missing_ok=True)
            return False
        sound = made
    if sound is not None:
        length = _play(str(sound))
    elif voice is not False and volume > 0:
        chosen = _pick(text, voice if isinstance(voice, str) else "")
        if chosen is not None:
            loud = round(min(max(float(volume), 0.0), 1.0) * 100)
            spoken = int(backend.speech_speak(text, chosen.id, loud, int(rate)))
    aloud = bool(length or spoken)
    least = max(float(seconds), length + _AFTER) if aloud else (seconds or time_to_read(text))
    most = max(least, 20.0 + len(text) / 5.0) if spoken else least
    screen = _Screen(str(who), text, color, min(most + 2.0, 300.0))
    screen.show()
    if quiet:
        _line_quiet = True
        _silence(max(most + 1.0, _asked_until - time.monotonic()))
    else:
        _end_line_quiet()  # of the line before

    async def stay() -> bool:
        nonlocal aloud, least
        passed, over = 0.0, not spoken
        try:
            while mine == _line and passed < most and not (over and passed >= least):
                await sleep(0.1, pause_in_menus=False)
                passed += 0.1
                if round(passed * 10) % 5 == 0 and mine == _line:
                    screen.show()
                if not over and (stage := backend.speech_stage(spoken)) != _SPEAKING:
                    over = True
                    aloud = stage != _FAILED
                    least = max(least, passed + _AFTER if aloud else time_to_read(text))
        finally:
            newest = mine == _line
            screen.leave(newest)
            if newest:
                _hush()
                _end_line_quiet()
            if made is not None:
                with contextlib.suppress(OSError):
                    made.unlink(missing_ok=True)
        return aloud

    if wait:
        return await stay()
    spawn_task(stay(), name="narration", session_bound=False)
    return aloud


def _silence(seconds: float) -> bool:
    quiet = getattr(get_backend(), "quiet_npcs", None)
    if quiet is None:
        return False
    if seconds > 0:
        _undo.remember(("quiet npcs",), lambda: quiet_npcs(0))
    else:
        _undo.forget(("quiet npcs",))
    return bool(quiet(max(float(seconds), 0.0)))


def _end_line_quiet() -> None:
    """The line is over: NPCs speak again, unless a script wants them silent for longer."""
    global _line_quiet
    if _line_quiet:
        _line_quiet = False
        _silence(_asked_until - time.monotonic())


def quiet_npcs(seconds: float = 60.0) -> bool:
    """Take the voices and the subtitles of all NPCs away for a while; 0 gives them back.

    Ten minutes at most. The settings of the player come back by themselves: when the time is over,
    with your module, with another save, and while the menu with the settings is open.
    """
    global _asked_until
    _asked_until = time.monotonic() + min(float(seconds), 600.0)
    return _silence(seconds)
