"""Whether there is room on a chair, a bench, a bed or at a workbench."""

from __future__ import annotations

from spf.actor_ai import get_ref_details
from spf.api import get_actor_extended, get_references_in_range
from spf.batch import read_many
from spf.papyrus import bind
from spf.reservations import places_of, reserved_for

__all__ = ["find_seats", "is_seat_free", "users_of"]

_FURNITURE = 40
_TABLE_NEAR = 130.0  # from the middle of a chair to the middle of its table


def users_of(furniture_id: int) -> list[int]:
    """Who sits, lies or works on a piece of furniture now, without those on their way to it."""
    out = []
    near = get_references_in_range(int(furniture_id), 200.0, 32, actors_only=True) or []
    for ref in near:
        actor = get_actor_extended(ref.form_id)
        if actor is not None and actor.occupied_furniture_ref_id == int(furniture_id):
            out.append(ref.form_id)
    return out


async def is_seat_free(furniture_id: int, for_npc: int = 0) -> bool | None:
    """Whether somebody else can still use a piece of furniture. None when the game did not answer.

    Those who are on their way to it count as well. A bench is free while it has a place left.
    Places promised by `reserve_place` are taken for everybody but the NPC `for_npc`.
    """
    used = await bind(int(furniture_id), "ObjectReference").IsFurnitureInUse(False)
    if used is None or used:
        return None if used is None else False
    promised = set(reserved_for(furniture_id)) - {int(for_npc)}
    if not promised:
        return True
    room = places_of(furniture_id)
    if room == 1:
        return False
    return len(promised | set(users_of(furniture_id)) - {int(for_npc)}) < room


async def find_seats(
    near: int, radius: float = 1500.0, *, limit: int = 4, at_table: bool = False
) -> list[int]:
    """Free chairs, benches and stools around a person or a thing, the nearest first.

    With `at_table` those that stand at a table come first. Beds, counters, cooking pots, walls to
    lean on and invisible markers do not count. Another floor counts as far away. Places promised
    to others by `reserve_place` do not count either.
    """
    here = get_ref_details(int(near))
    found = get_references_in_range(int(near), radius, 128, base_form_types=[_FURNITURE]) or []
    named = [ref for ref in found if ref.name and ref.form_id != int(near)]
    if here is None or not named:
        return []
    named.sort(key=lambda ref: ref.distance + 3.0 * abs(ref.pos.z - here.pos.z))
    bases = list(dict.fromkeys(ref.base_form_id for ref in named))
    looks = read_many([("get_form_details", base) for base in bases])
    seats = {
        base
        for base, form in zip(bases, looks, strict=True)
        if form is not None
        and form.furniture_use == "sit"
        and "marker" not in form.model.lower()
        and "FurnitureSpecial" not in form.keywords
    }
    fits = [ref for ref in named if ref.base_form_id in seats]
    if at_table:
        fits.sort(key=lambda ref: not _has_table(ref.form_id))
    free: list[int] = []
    for ref in fits:
        if len(free) >= limit:
            break
        if await is_seat_free(ref.form_id, int(near)):
            free.append(ref.form_id)
    return free


def _has_table(seat: int) -> bool:
    things = get_references_in_range(seat, _TABLE_NEAR, 32) or []
    bases = list(dict.fromkeys(ref.base_form_id for ref in things if not ref.is_actor))
    forms = read_many([("get_form_details", base) for base in bases])
    return any(form is not None and "table" in form.model.lower() for form in forms)
