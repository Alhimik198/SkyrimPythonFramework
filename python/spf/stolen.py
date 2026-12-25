"""Things in a bag that belong to somebody else, and their way back."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend
from spf.types import PLAYER_FORM_ID

_missing: set[str] = set()


@dataclass(frozen=True, slots=True)
class StolenItem:
    """`owner_form_id` is an NPC (its base form) or a faction; `value` is the price of one."""

    form_id: int
    name: str
    count: int
    worn: bool
    value: int
    owner_form_id: int


def _items(raw: list[dict[str, Any]] | None) -> list[StolenItem] | None:
    return None if raw is None else [StolenItem(**item) for item in raw]


def _ask(what: str, *args: int) -> list[StolenItem] | None:
    call = getattr(get_backend(), what, None)
    if call is not None:
        return _items(call(*args))
    if what not in _missing:
        _missing.add(what)
        get_backend().log_error(f"{what}() needs a newer core of the framework")
    return None


def get_stolen_items(holder_id: int = PLAYER_FORM_ID) -> list[StolenItem] | None:
    """What somebody carries that is not theirs, worn or in the bag.

    The game itself remembers the owner, whether the thing came from a table, a chest or a pocket.
    Quest items are left out. `None` when the game did not answer.
    """
    return _ask("get_stolen_items", int(holder_id))


def give_back_stolen(
    owner_form_id: int, to_id: int, holder_id: int = PLAYER_FORM_ID
) -> list[StolenItem] | None:
    """Move everything of one owner to `to_id`; what is worn is taken off. Returns what went.

    Only the stolen things go: the same kind bought honestly stays.
    """
    return _ask("give_back_stolen", int(holder_id), int(owner_form_id), int(to_id))
