"""Part of spf.player. Places with room to stand, and getting to them at once."""

from __future__ import annotations

import math

from spf._player_sight import Place, _spot
from spf._player_ui import _LOADING, _wait, get_ui
from spf._player_view import until
from spf.api import get_player, get_references_in_range, move_to, set_position
from spf.observe import cast_rays, find_path, get_navmesh
from spf.types import PLAYER_FORM_ID, Vec3

_AROUND = [(math.sin(i * math.pi / 4), math.cos(i * math.pi / 4)) for i in range(8)]


def free_spots(
    near: Place, count: int = 1, *, reach: float = 600.0, room: float = 90.0, apart: float = 150.0
) -> list[Vec3]:
    """Places on the ground with nothing within `room` on all sides, nearest to `near` first.

    Only places one can walk to from there, `apart` from each other and from people. May give fewer
    than `count`. For the loaded area only.
    """
    middle = _spot(near)
    if middle is None:
        return []
    corners = get_navmesh(middle, reach) or []
    centers = [
        Vec3(sum(p.x for p in t) / 3, sum(p.y for p in t) / 3, sum(p.z for p in t) / 3)
        for t in corners
    ]
    centers.sort(key=lambda p: math.dist((p.x, p.y, p.z), (middle.x, middle.y, middle.z)))
    people = get_references_in_range(PLAYER_FORM_ID, reach * 2, 64, actors_only=True) or []
    taken = [r.pos for r in people if r.form_id != PLAYER_FORM_ID]
    out: list[Vec3] = []
    for at in centers[:120]:
        if any(math.hypot(at.x - p.x, at.y - p.y) < apart for p in (*taken, *out)):
            continue
        ways = [
            ((at.x, at.y, at.z + up), (at.x + dx * room, at.y + dy * room, at.z + up))
            for up in (50.0, 100.0)
            for dx, dy in _AROUND
        ]
        if any(cast_rays(ways, "body") or [True]):
            continue
        path = find_path(middle, at)
        if path is None or not path.reachable:
            continue
        out.append(at)
        if len(out) >= count:
            break
    return out


def _arrived() -> bool:
    ui = get_ui()
    busy = (_LOADING, "Fader Menu")
    return get_player() is not None and ui is not None and not any(m in ui.menus for m in busy)


async def appear(place: Place, *, room: float = 90.0, timeout: float = 30.0) -> bool:
    """Teleport the player next to a reference or a point, onto a free place with room around.

    Waits for the loading. Where it is narrow it looks further away, then takes less room. False:
    it did not load, or there is nowhere to stand within 3000 units.
    """
    if isinstance(place, int):
        moved = move_to(PLAYER_FORM_ID, place)
    else:
        goal = _spot(place)
        moved = goal is not None and set_position(PLAYER_FORM_ID, goal.x, goal.y, goal.z)
    if not moved:
        return False
    await _wait(0.5)
    if not await until(_arrived, timeout, every=0.2):
        return False
    await _wait(1.0)  # collisions of a new place come a little after its picture
    for reach, space in ((600.0, room), (1500.0, room), (1500.0, room / 2), (3000.0, 40.0)):
        for at in free_spots(place, reach=reach, room=space):
            return bool(set_position(PLAYER_FORM_ID, at.x, at.y, at.z + 5.0))
    return False
