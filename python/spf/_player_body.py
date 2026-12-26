"""Part of spf.player. Whether a body fits through, and what to do when it does not."""

from __future__ import annotations

import math
import time
from collections.abc import Callable, Sequence

from spf._player_keys import holding, press
from spf._player_sight import Place, _flat, _spot, look
from spf._player_ui import _wait
from spf.actor_ai import activate_ref, get_ref_details
from spf.api import get_actor, get_form_details, get_player
from spf.observe import RayHit, cast_rays
from spf.papyrus import bind
from spf.types import Vec3

_HEIGHTS = (32.0, 65.0, 110.0)  # above a step, at the hips, at the head
_HALF = 24.0  # half the width of a person
_DOOR = 29
_ROOM = 200.0
_Way = tuple[Vec3, Vec3]


def _body(a: Vec3, b: Vec3) -> list[_Way]:
    """Rays of a body that goes straight from one place on the ground to another."""
    far = _flat(a, b) or 1.0
    dx, dy = (b.x - a.x) / far, (b.y - a.y) / far
    return [
        (
            Vec3(a.x - dy * side, a.y + dx * side, a.z + up),
            Vec3(b.x - dy * side, b.y + dx * side, b.z + up),
        )
        for up in _HEIGHTS
        for side in (-_HALF, 0.0, _HALF)
    ]


def _first_open(a: Vec3, goals: Sequence[Vec3]) -> Vec3:
    """The first of the goals a body gets to straight from `a`, else the last one."""
    rays = [ray for goal in goals[:-1] for ray in _body(a, goal)]
    hits = cast_rays(rays, "body") if rays else None
    if hits is None:
        return goals[0] if rays else goals[-1]
    size = len(rays) // (len(goals) - 1)
    for i, goal in enumerate(goals[:-1]):
        if not any(hits[i * size : (i + 1) * size]):
            return goal
    return goals[-1]


def blocked(target: Place) -> RayHit | None:
    """What stops the player on the straight way to a target on the same ground, or None.

    Checks the width and the height of a body, not a line. The target itself does not count. Holes
    in the ground are not seen: `spf.find_path` knows where one can walk.
    """
    me, goal = get_player(), _spot(target)
    if me is None or goal is None:
        return None
    hits = cast_rays(_body(me.pos, goal), "body") or []
    met = [hit for hit in hits if hit and hit.ref_id != target]
    return min(met, key=lambda hit: hit.distance, default=None)


def _towards(at: Vec3, yaw: float, far: float) -> Vec3:
    return Vec3(at.x + math.sin(yaw) * far, at.y + math.cos(yaw) * far, at.z)


async def _run(yaw: float, seconds: float, *, jump: bool = False) -> None:
    look(yaw, glide=0.06)
    with holding("forward"):
        await _wait(seconds)
        if jump:
            await press("jump")
            await _wait(0.35)


async def _wait_for_people(at: Vec3, yaw: float, seconds: float) -> bool:
    """People walk on by themselves more often than not."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        await _wait(0.2)
        if not any(cast_rays(_body(at, _towards(at, yaw, 110.0)), "body") or []):
            return True
    return False


def _is_door_to_open(ref: int) -> bool:
    thing = get_ref_details(ref)
    if thing is None or thing.is_locked or thing.leads_to_form_id:
        return False
    form = get_form_details(thing.base_form_id)
    return form is not None and form.form_type == _DOOR


async def _is_shut(door: int) -> bool:
    """Not known counts as shut. Without the question an open door would be closed."""
    try:
        state = await bind(door, "ObjectReference").GetOpenState()
    except RuntimeError:
        return True
    return state not in (1, 2)  # open, opening


async def _open_door(refs: Sequence[int], stand: Callable[[], None] | None = None) -> bool:
    for ref in dict.fromkeys(refs):  # the frame of a door is met before the door itself
        if ref and _is_door_to_open(ref):
            if stand is not None:
                stand()
            if await _is_shut(ref):
                activate_ref(ref)
                await _wait(0.8)
                return True
    return False


async def _open_ahead(yaw: float, stand: Callable[[], None] | None = None) -> bool:
    """Open a closed door right before the player. `stand` is called before it asks and waits."""
    me = get_player()
    hits = cast_rays(_body(me.pos, _towards(me.pos, yaw, 90.0)), "body") if me else None
    return await _open_door([hit.ref_id for hit in hits or [] if hit], stand)


async def _get_past(yaw: float, tries: int) -> str:
    """One attempt to get out of a stuck place on the way to `yaw`; tells what it did.

    First what a person would do: let somebody pass, open the door, jump over what is low. Then
    aside, to where there is most room.
    """
    me = get_player()
    if me is None:
        return "nothing"
    at = me.pos
    ahead = _towards(at, yaw, 110.0)
    hits = cast_rays(_body(at, ahead), "body")
    if hits is None:
        return "nothing"
    met = sorted((hit for hit in hits if hit), key=lambda hit: hit.distance)
    refs = list(dict.fromkeys(hit.ref_id for hit in met if hit.ref_id))
    if tries <= 2:
        if await _open_door(refs):
            return "opened"
        people = any(get_actor(ref) is not None for ref in refs)
        if people and await _wait_for_people(at, yaw, 1.5):
            return "waited"
    sides = len(hits) // len(_HEIGHTS)
    low, high = any(hits[:-sides]), any(hits[-sides:])
    if low and not high and tries % 2:
        await _run(yaw, 0.15, jump=True)
        return "jumped"
    turns = [i * math.pi / 4 for i in (1, -1, 2, -2, 3, -3, 4)]
    ways = [_body(at, _towards(at, yaw + turn, _ROOM)) for turn in turns]
    found = cast_rays([ray for way in ways for ray in way], "body")
    if found is None:
        return "nothing"
    size = len(ways[0])
    rooms = [
        min((hit.distance for hit in found[i * size : (i + 1) * size] if hit), default=_ROOM)
        for i in range(len(turns))
    ]
    # Rather a little aside than back, but every time another way.
    order = sorted(range(len(turns)), key=lambda i: abs(turns[i]) * 25.0 - rooms[i])
    best = order[(tries - 1) % 4]
    await _run(yaw + turns[best], min(0.15 + rooms[best] / 500.0, 0.55), jump=tries > 4)
    return "aside"
