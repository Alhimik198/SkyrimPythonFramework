"""Which programs outside the game may play. Part of the AI assistant, see `_agent_link`.

A program shows a key it has made up for itself. The player allows it once, in the game or in the
Control Center, and it is let in from then on. The answer is kept next to the requests, not in the
mod: it survives saves, mod updates and other mod managers.
"""

from __future__ import annotations

import contextlib
import hashlib
import json
import os
import time
from pathlib import Path
from typing import Any

from spf._backend import get_backend

OPTIONS = ("enabled", "hud", "interrupt", "chat", "voice", "talk")
_TITLES = {
    "claude-code": "Claude Code",
    "claude-ai": "Claude Desktop",
    "claude-desktop": "Claude Desktop",
    "codex-mcp-client": "Codex",
    "cursor-vscode": "Cursor",
    "cursor": "Cursor",
}


def client_title(name: str) -> str:
    """A name fit to show: programs may write anything here."""
    clean = "".join(c for c in name if c.isprintable()).strip()[:40]
    return _TITLES.get(clean.casefold(), clean) or "AI"


class Access:
    def __init__(self, folder: Path) -> None:
        self._file = folder / "clients.json"
        self.options = dict.fromkeys(OPTIONS, True)
        self.voice_name = ""  # empty: by the language of the text
        self.voice_volume = 100
        self.clients: dict[str, dict[str, Any]] = {}
        # Whatever is wrong with the file: then the player is asked again.
        with contextlib.suppress(OSError, ValueError, AttributeError, KeyError, TypeError):
            data = json.loads(self._file.read_text(encoding="utf-8"))
            self.options |= {k: bool(v) for k, v in data["options"].items() if k in OPTIONS}
            self.voice_name = str(data.get("voice_name", ""))
            self.voice_volume = min(max(int(data.get("voice_volume", 100)), 0), 100)
            for client_id, saved in data["clients"].items():
                if saved["access"] in ("allowed", "denied"):
                    self.clients[str(client_id)] = dict(saved)

    def save(self) -> None:
        part = self._file.with_suffix(".part")
        decided = {i: c for i, c in self.clients.items() if c["access"] in ("allowed", "denied")}
        data = {
            "options": self.options,
            "voice_name": self.voice_name,
            "voice_volume": self.voice_volume,
            "clients": decided,
        }
        try:
            part.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")
            os.replace(part, self._file)
        except OSError as exc:
            get_backend().log_error(f"[ai] access is not saved: {exc}")

    @staticmethod
    def id_of(key: str) -> str:
        """The key itself is written nowhere: the journal and the file show this instead."""
        return hashlib.sha256(key.encode()).hexdigest()[:16]

    def come(self, key: str, name: str) -> dict[str, Any]:
        """A program sent a request. Returns what is known of it; a new one is "pending"."""
        client_id = self.id_of(key)
        client = self.clients.get(client_id)
        if client is None:
            client = {"id": client_id, "access": "pending", "calls": 0}
            self.clients[client_id] = client
        client["title"] = client_title(name)
        client["last"] = time.strftime("%d.%m %H:%M")
        client["calls"] = int(client.get("calls", 0)) + 1
        return client

    def later(self, client: dict[str, Any]) -> None:
        """ "Not now": no until the game is started again."""
        client["access"] = "later"

    def decide(self, client_id: str, allow: bool) -> bool:
        client = self.clients.get(client_id)
        if client is None:
            return False
        client["access"] = "allowed" if allow else "denied"
        self.save()
        return True

    def forget(self, client_id: str) -> None:
        if self.clients.pop(client_id, None) is not None:
            self.save()

    def set_option(self, name: str, value: bool) -> None:
        if name in OPTIONS:
            self.options[name] = bool(value)
            self.save()

    def waiting(self) -> list[dict[str, Any]]:
        return [c for c in self.clients.values() if c["access"] == "pending"]
