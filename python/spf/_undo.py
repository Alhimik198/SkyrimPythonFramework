"""Changes that must not outlive the script that made them: how to take them back.

For settings of the whole game and for states nobody else would end. What an NPC keeps by itself
(orders, values, its home) is undone by the core, see `spf.npc_control`.
"""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

from spf._backend import get_current_owner, safe_call

_Key = tuple[Any, ...]
_undo: dict[_Key, tuple[str, bool, Callable[[], Any]]] = {}


def remember(key: _Key, back: Callable[[], Any], *, session: bool = True) -> None:
    """`back` runs when the module of the caller is unloaded. The first one for a key counts: it
    knows how things were. `session`: the change is over with the loaded save."""
    known = _undo.get(key)
    owner = get_current_owner() or ""
    _undo[key] = (owner, session, known[2] if known else back)


def forget(key: _Key) -> None:
    """The script has taken the change back itself."""
    _undo.pop(key, None)


def undo_for(owner: str) -> None:
    for key in [k for k, (who, _, _) in _undo.items() if who == owner]:
        safe_call(_undo.pop(key)[2], f"Undo of {key[0]}", owner)


def end_session() -> None:
    """Another save is loaded: what belongs to the player and the time ends, NPCs are others now."""
    for key in [k for k, (_, session, _) in _undo.items() if session]:
        owner, _, back = _undo.pop(key)
        if len(key) == 1:
            safe_call(back, f"Undo of {key[0]}", owner)
