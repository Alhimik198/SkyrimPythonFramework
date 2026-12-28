"""Part of spf.player. Come up to a thing and strike it: where to stand and aim is found here."""

from __future__ import annotations

import math
from dataclasses import dataclass

from spf._player_fight import attack
from spf._player_sight import _flat, find, look_at, set_first_person
from spf._player_ui import _wait
from spf._player_walk import go
from spf.actor_ai import get_ref_details
from spf.api import equip_item, get_camera, get_inventory, get_player, set_position
from spf.events import bus
from spf.observe import cast_rays
from spf.space import body_fits
from spf.types import PLAYER_FORM_ID, EventContext, Vec3

__all__ = ["Strike", "strike"]

_EYES = 115.0  # above the feet
_ARM = 55.0  # from the surface of the thing to the middle of the body
_REACH = 95.0  # from the eyes to the surface, on the level: a one-handed sword gets there
_SIDES = 16
_OUT = (130.0, 260.0, 450.0)  # from where the thing is looked at: past its own size
_UP = (15.0, 45.0, 75.0, 5.0, -20.0)  # its place may be its foot or its middle


@dataclass(frozen=True, slots=True)
class Strike:
    """How a blow at a thing ended. True when it got there.

    `reason`: "struck"; "no blow seen", it swung, but the game told of no hit and the thing is as
    it was; "no swing"; "no weapon"; "gone"; "no place", nowhere to stand with a clear way; or why
    the walk ended, as in `Walk`.
    """

    reason: str
    hits: int = 0
    broken: bool = False  # disabled or deleted by the blow
    at: Vec3 | None = None  # where the blow was aimed

    def __bool__(self) -> bool:
        return self.reason == "struck"


@dataclass(frozen=True, slots=True)
class _Spot:
    feet: Vec3
    aim: Vec3


def _surfaces(ref: int, middle: Vec3) -> list[Vec3]:
    """Points of the thing that are open to somebody around it, one for a side at most."""
    for out in _OUT:
        ways = []
        for n in range(_SIDES):
            a = n * math.tau / _SIDES
            for up in _UP:
                z = middle.z + up
                far = (middle.x + math.sin(a) * out, middle.y + math.cos(a) * out, z)
                ways.append((far, (middle.x, middle.y, z)))
        hits = cast_rays(ways, "item") or []
        found = []
        for n in range(_SIDES):
            side = hits[n * len(_UP) : (n + 1) * len(_UP)]
            found += [hit.pos for hit in side if hit and hit.ref_id == ref][:1]
        if found:
            return found
    return []


def _spots(ref: int, middle: Vec3, near: Vec3) -> list[_Spot]:
    """Where one can stand and reach the thing, the nearest to `near` first."""
    aims = _surfaces(ref, middle)
    stands = []
    for aim in aims:
        dx, dy = aim.x - middle.x, aim.y - middle.y
        far = math.hypot(dx, dy) or 1.0
        stands.append((aim.x + dx / far * _ARM, aim.y + dy / far * _ARM))
    if not stands:
        return []
    top = middle.z + 60.0
    floors = cast_rays([((x, y, top), (x, y, top - 400.0)) for x, y in stands], "body") or []
    spots = [
        _Spot(Vec3(x, y, floor.pos.z), aim)
        for (x, y), floor, aim in zip(stands, floors, aims, strict=False)
        if floor
    ]
    if not spots:
        return []
    ways = [((s.feet.x, s.feet.y, s.feet.z + _EYES), _past(s)) for s in spots]
    clear = cast_rays(ways, "item") or []
    spots = [s for s, hit in zip(spots, clear, strict=False) if hit and hit.ref_id == ref]
    return sorted(spots, key=lambda s: _flat(s.feet, near) + 2.0 * abs(s.feet.z - near.z))


def _past(spot: _Spot) -> Vec3:
    """A little inside of the thing: a ray that ends on the surface may stop just before it."""
    dx, dy = spot.aim.x - spot.feet.x, spot.aim.y - spot.feet.y
    far = math.hypot(dx, dy) or 1.0
    return Vec3(spot.aim.x + dx / far * 5.0, spot.aim.y + dy / far * 5.0, spot.aim.z)


def _fits(spot: _Spot, ref: int) -> bool:
    yaw = math.atan2(spot.aim.x - spot.feet.x, spot.aim.y - spot.feet.y)
    faults = body_fits(spot.feet, yaw, ignore=(ref, PLAYER_FORM_ID))
    return faults is not None and not any(f.why == "blocked" for f in faults)


def _is_broken(ref: int) -> bool:
    now = get_ref_details(ref)
    return now is None or not now.valid or now.is_disabled


async def strike(
    target: int | str,
    *,
    times: int = 1,
    power: bool = False,
    weapon: int = 0,
    teleport: bool = False,
    first_person: bool = True,
    timeout: float = 60.0,
) -> Strike:
    """Come up to a thing, or to a person who stands still, and strike it with the right hand.

    Finds a side from which nothing covers it and where there is room for the body, walks there
    (`teleport`: is there at once), aims at its surface and swings `times`. Stops when it breaks.
    `weapon` is the FormID of something the player has. In the first person by default: a blade of
    the third person catches on what is around; the view is put back afterwards.
    """
    ref = find(target) if isinstance(target, str) else int(target)
    thing, me = get_ref_details(ref) if ref else None, get_player()
    if thing is None or not thing.valid or thing.is_disabled or me is None:
        return Strike("gone")
    if weapon:
        if not any(i.form_id == weapon for i in get_inventory(PLAYER_FORM_ID) or []):
            return Strike("no weapon")
        equip_item(PLAYER_FORM_ID, weapon)
        await _wait(0.5)
    reason, spot = "no place", None
    for one in _spots(ref, thing.pos, me.pos)[:6]:
        if not _fits(one, ref):
            continue
        if teleport:
            set_position(PLAYER_FORM_ID, one.feet.x, one.feet.y, one.feet.z + 2.0)
            await _wait(0.6)
        else:
            walk = await go(one.feet, reach=25.0, timeout=timeout)
            if not walk and walk.reason not in ("stuck", "no way", "timeout"):
                return Strike(walk.reason)
        here = get_player()
        if here is not None and _flat(here.pos, one.aim) <= _REACH:
            spot = one
            break
        reason = "no way"
    if spot is None:
        return Strike(reason)
    camera = get_camera()
    turn_back = first_person and camera is not None and not camera.first_person
    if turn_back:
        set_first_person(True)
        await _wait(0.8)
    hits = [0]

    def count(event: EventContext) -> None:
        at = event.payload
        hits[0] += at.get("cause_id") == PLAYER_FORM_ID and at.get("target_id") == ref

    listening = bus.subscribe("actor_hit", count)
    swung = broken = False
    try:
        for _ in range(max(1, times)):
            await look_at(spot.aim)
            swung = await attack(spot.aim, power=power)
            await _wait(0.6)
            broken = _is_broken(ref)
            if broken or not swung:
                break
    finally:
        bus.unsubscribe(listening)
        if turn_back:
            set_first_person(False)
    if hits[0] or broken:
        return Strike("struck", hits[0], broken, spot.aim)
    return Strike("no blow seen" if swung else "no swing", at=spot.aim)
