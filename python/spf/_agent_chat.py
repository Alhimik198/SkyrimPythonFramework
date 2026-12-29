"""What the player writes to the AI in the game. Part of the AI assistant, see `_agent_link`.

The window is in the core (`src/UI/AgentChat.cpp`), and only it can bring a line here: no event, no
script and no text of the game becomes words of the player. A line goes to each program once, at the
beginning of whatever answer it gets next. Nothing is kept in saves.
"""

from __future__ import annotations

import json
import time
from collections import deque
from dataclasses import dataclass, field
from typing import Any

from spf._backend import get_backend

EVENT = "player_wrote"
_LONGEST = 500


@dataclass(slots=True)
class Line:
    number: int
    who: str  # "player", "ai", "stop"
    text: str
    name: str = ""  # the program: who said it, or who has read it
    aloud: bool = False  # said into the microphone
    at: float = field(default_factory=time.monotonic)
    time: str = field(default_factory=lambda: time.strftime("%H:%M"))


class Chat:
    def __init__(self) -> None:
        self.lines: deque[Line] = deque(maxlen=60)
        self._number = 0
        self._told: dict[str, int] = {}  # program -> the last line it knows

    def _add(self, who: str, text: str, name: str = "") -> Line:
        self._number += 1
        line = Line(self._number, who, text, name)
        self.lines.append(line)
        return line

    def collect(self, enabled: bool) -> None:
        """Take what was written in the window."""
        for raw in get_backend().take_player_lines():
            words, aloud = raw
            text = " ".join(str(words).split())[:_LONGEST]
            if not text or not enabled:
                continue
            line = self._add("player", text)
            line.aloud = bool(aloud)
            what = {"number": line.number, "text": text, "time": line.time, "aloud": line.aloud}
            get_backend().emit_synthetic_event(EVENT, "ui", json.dumps(what, ensure_ascii=False))

    def stopped(self) -> None:
        self._add("stop", "")

    def say(self, client: dict[str, Any], text: str) -> None:
        self._add("ai", text, client["title"])

    def _new(self, client: dict[str, Any]) -> list[Line]:
        known = self._told.get(client["id"])
        mine = [line for line in self.lines if line.who != "ai"]
        if known is None:  # it came just now: only what nobody has read
            return [line for line in mine if line.who == "player" and not line.name]
        return [line for line in mine if line.number > known]

    def waits_for(self, client: dict[str, Any]) -> float:
        """How long the player has been waiting for this program, in seconds; 0: no new line."""
        new = [line for line in self._new(client) if line.who == "player"]
        return max(time.monotonic() - new[0].at, 0.001) if new else 0.0

    def take(self, client: dict[str, Any]) -> str:
        """The new lines as the beginning of an answer; each program gets them once."""
        new = self._new(client)
        self._told[client["id"]] = self._number
        if not new:
            return ""
        out = []
        for line in new:
            if line.who == "stop":
                out.append(f"[{line.time}] (pressed Stop: all your actions in the game were ended)")
            else:
                line.name = line.name or client["title"]
                said = (
                    " (spoken, may be misheard: ask if it is odd or would do harm)"
                    if line.aloud
                    else ""
                )
                out.append(f"[{line.time}]{said} {line.text}")
        aloud = any(line.aloud for line in new)
        how = 'spf_say, way "voice"' if aloud else "spf_say"
        return (
            "=== THE PLAYER WRITES TO YOU ===\n"
            + "\n".join(out)
            + f"\n=== end; answer with {how}, in the language of these lines ===\n"
        )

    def state(self) -> list[dict[str, str]]:
        return [
            {"who": line.who, "name": line.name, "time": line.time, "text": line.text}
            for line in list(self.lines)[-30:]
        ]
