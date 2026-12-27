"""Whether there is room on a chair, a bench, a bed or at a workbench."""

from __future__ import annotations

from spf.api import get_actor_extended, get_references_in_range
from spf.papyrus import bind

__all__ = ["is_seat_free", "users_of"]


def users_of(furniture_id: int) -> list[int]:
    """Who sits, lies or works on a piece of furniture now, without those on their way to it."""
    out = []
    near = get_references_in_range(int(furniture_id), 200.0, 32, actors_only=True) or []
    for ref in near:
        actor = get_actor_extended(ref.form_id)
        if actor is not None and actor.occupied_furniture_ref_id == int(furniture_id):
            out.append(ref.form_id)
    return out


async def is_seat_free(furniture_id: int) -> bool | None:
    """Whether somebody else can still use a piece of furniture. None when the game did not answer.

    Those who are on their way to it count as well. A bench is free while it has a place left.
    """
    used = await bind(int(furniture_id), "ObjectReference").IsFurnitureInUse(False)
    return None if used is None else not used
