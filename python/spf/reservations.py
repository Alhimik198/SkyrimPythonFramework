"""Who is promised a place, before the NPC is there: a chair, an anvil, a spot at the bar.

The game knows who uses a piece of furniture and who walks to it by its own packages. It does not
know what a script has only decided. A promise is seen by all scripts; `is_seat_free`,
`find_seats` and `sit_on` respect it, the everyday life of other NPCs does not.
"""

from __future__ import annotations

import time
from dataclasses import dataclass

from spf._backend import get_current_owner
from spf.actor_ai import get_ref_details
from spf.api import get_form_details

__all__ = ["places_of", "reserve_place", "reserved_for", "unreserve_place"]


@dataclass(slots=True)
class _Promise:
    owner: str
    until: float


_promises: dict[int, dict[int, _Promise]] = {}  # place -> NPC -> promise
_room: dict[int, int] = {}  # place -> how many can use it at once


def forget_all() -> None:
    """Another save."""
    _promises.clear()
    _room.clear()


def forget_owner(owner: str) -> None:
    """A module is gone, and its promises with it."""
    for place, given in list(_promises.items()):
        for npc in [n for n, promise in given.items() if promise.owner == owner]:
            del given[npc]
        if not given:
            del _promises[place]


def places_of(place_id: int) -> int:
    """How many NPCs can use a thing at once: 1 for a chair, 2 or more for a bench."""
    place = int(place_id)
    if place not in _room:
        ref = get_ref_details(place)
        form = get_form_details(ref.base_form_id) if ref is not None else None
        if form is None:
            return 1  # the game did not answer: ask again next time
        _room[place] = max(1, form.furniture_places or 1)
    return _room[place]


def reserved_for(place_id: int) -> tuple[int, ...]:
    """The NPCs that are promised this place now."""
    given = _promises.get(int(place_id))
    if not given:
        return ()
    now = time.monotonic()
    for npc in [n for n, promise in given.items() if promise.until <= now]:
        del given[npc]
    if not given:
        del _promises[int(place_id)]
    return tuple(given)


def reserve_place(
    place_id: int, npc_id: int, seconds: float | None = 60.0, *, places: int | None = None
) -> bool:
    """Promise a place to an NPC. False when it is promised to others already.

    `place_id` is any reference. The promise ends after `seconds` (None: never), by
    `unreserve_place`, when the module is unloaded and when a save is loaded; a new call prolongs
    it. `places` is for how many there is room, by default as many as the furniture has.
    """
    place, npc = int(place_id), int(npc_id)
    if not place or not npc:
        raise ValueError("reserve_place needs a place and an NPC")
    owner = get_current_owner() or ""
    given = _promises.get(place, {}) if reserved_for(place) else {}
    mine = given.get(npc)
    if mine is not None and mine.owner != owner:
        return False
    if mine is None and len(given) >= (places if places is not None else places_of(place)):
        return False
    until = float("inf") if seconds is None else time.monotonic() + float(seconds)
    _promises.setdefault(place, {})[npc] = _Promise(owner, until)
    return True


def unreserve_place(place_id: int, npc_id: int = 0) -> None:
    """Take back the promise to an NPC, or to all when none is named. Only those of this module."""
    owner = get_current_owner() or ""
    given = _promises.get(int(place_id), {})
    for npc, promise in list(given.items()):
        if promise.owner == owner and npc_id in (0, npc):
            del given[npc]
    if not given:
        _promises.pop(int(place_id), None)
