"""Orders to Krypton, the editor of the world, if the player has it."""

from __future__ import annotations

from typing import Any

from spf.plugins import invoke_plugin_command, list_native_plugins

ID = "Krypton"
_WORDS = {
    "players": "that belongs to the player: leave it, or ask them to change it in Krypton",
    "not_ours": "that was not placed from here, so it stays",
    "unsaved": "the player has unsaved changes in the Krypton panel: ask them to save or drop them",
    "timeout": "the game did not get to it (loading or paused?); nothing was done, try again",
    "no_answer": "it began but did not end in time: look at the place before trying again",
    "not_in_game": "no save is loaded",
    "cannot_place": "Krypton cannot place this here; take another object",
    "bad_name": "take another project name: Latin letters, digits and _",
}


class KryptonError(RuntimeError):
    def __init__(self, code: str, text: str) -> None:
        said = f"{text.rstrip('.')}. {_WORDS[code].capitalize()}" if code in _WORDS else text
        super().__init__(f"Krypton: {said}")
        self.code = code


def order(command: str, **args: Any) -> dict[str, Any]:
    """Give one order; None among the arguments is left out. Raises KryptonError."""
    try:
        return invoke_plugin_command(ID, command, {k: v for k, v in args.items() if v is not None})
    except RuntimeError as exc:
        text = str(exc).split("failed: ", 1)[-1]
        code, _, rest = text.partition(": ")
        known = rest and code.replace("_", "").isalpha() and code.islower()
        raise KryptonError(code if known else "", rest if known else text) from None


def version() -> tuple[int, ...]:
    """Which Krypton it is; (0,) when it does not say."""
    try:
        return tuple(int(part) for part in str(order("state").get("version")).split("."))
    except (KryptonError, ValueError):
        return (0,)


def missing() -> str:
    """Why nothing can be built, or ""."""
    commands = next((p.commands for p in list_native_plugins() if p.id == ID), None)
    if commands is None:
        return "Building needs the mod Krypton (1.16 or later), and it is not in this game."
    if not {"build", "project", "export"} <= {c.name for c in commands}:
        return "Building needs a newer Krypton: 1.16 or later."
    return ""
