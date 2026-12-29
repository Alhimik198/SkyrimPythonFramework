"""Part of spf.player. Walking: over roads, through doors, up to things to use."""

from __future__ import annotations

import math
import time
from collections.abc import Sequence
from dataclasses import dataclass

from spf._backend import get_backend
from spf._player_body import _first_open, _get_past, _open_ahead
from spf._player_escape import Escape
from spf._player_keys import _grab, _Grip, _let_up, holding, key_of, press
from spf._player_sight import Place, _flat, _spot, find, look, look_at
from spf._player_ui import _BUSY_MENUS, _LOADING, _wait, get_ui
from spf.actor_ai import TRAVEL_JOG, TRAVEL_RUN, activate_ref, get_ref_details
from spf.api import get_actor, get_player
from spf.events import bus
from spf.npc_control import release_npc, travel_to
from spf.observe import find_path
from spf.types import PLAYER_FORM_ID, SIT_SLEEP_SITTING, EventContext, RefDetailsSnapshot, Vec3

_STEP = 0.1
_IDLE = 1.6  # seconds the AI may stand before the keys take over
_WALL = 1.2  # seconds without progress before stepping aside
_SPRINT_FROM = 700.0
_LONG_WAY, _TRIES = 4000.0, 12
_WIDE = 400.0  # a free way this long is worth a sprint
_SHARP = 0.9  # radians
_NEAREST = 50.0  # a body is this wide: a smaller `reach` may be out of it
_FLOOR = 130.0  # more than this above or below is another floor


# -- Walking ---------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Walk:
    """How a walk ended. True when the player arrived.

    `reason`: "arrived", "timeout", "stuck", "no way", "gone" (the target or the player), "seated",
    "no door", "player" (the person at the keyboard took over), or "menu" when a window opened: see
    `get_ui`.
    """

    reason: str
    distance: float = -1.0

    def __bool__(self) -> bool:
        return self.reason == "arrived"


def _place_of(ref: RefDetailsSnapshot) -> int:
    """The interior cell, or the worldspace outdoors."""
    return ref.worldspace_form_id or ref.cell_form_id


async def _step_aside(yaw: float, side: float, seconds: float) -> None:
    look(yaw + side, glide=0.06)
    with holding("forward"):
        await _wait(seconds)
        await press("jump")
        await _wait(0.3)


def _on_way(at: Vec3, points: Sequence[Vec3], step: int) -> tuple[int, Vec3, float]:
    """Where on the way somebody is: the next point, the nearest place on the line, how far off.

    Looks ahead from `step` only, and not far: a way may pass the same place twice.
    """
    best = (step, points[step], math.inf)
    ahead = 0.0
    for i in range(step, len(points)):
        a, b = points[max(i - 1, 0)], points[i]
        dx, dy = b.x - a.x, b.y - a.y
        long = dx * dx + dy * dy
        part = ((at.x - a.x) * dx + (at.y - a.y) * dy) / long if long > 1.0 else 1.0
        part = min(max(part, 0.0), 1.0)
        near = Vec3(a.x + dx * part, a.y + dy * part, a.z + (b.z - a.z) * part)
        off = math.hypot(at.x - near.x, at.y - near.y, 2.0 * (at.z - near.z))
        if off < best[2] - 1.0:
            best = (i, near, off)
        ahead += math.sqrt(long) * (1.0 - part)
        if ahead > max(400.0, 2.0 * best[2]):
            break
    return best


def _length(at: Vec3, points: Sequence[Vec3], step: int) -> float:
    whole = 0.0
    for point in points[step:]:
        whole += _flat(at, point)
        at = point
    return whole


def _xyz(point: Vec3) -> tuple[float, float, float]:
    return point.x, point.y, point.z


def _further(at: Vec3, points: Sequence[Vec3], step: int, reach: float) -> Vec3:
    """The point `reach` ahead along the way: people look there, not at their feet."""
    here = at
    for point in points[step:]:
        far = _flat(here, point)
        if far >= reach:
            part = reach / far
            return Vec3(*(p + (q - p) * part for p, q in zip(_xyz(here), _xyz(point), strict=True)))
        reach -= far
        here = point
    return points[-1]


def _climbs(a: Vec3, b: Vec3) -> bool:
    return abs(b.z - a.z) > max(20.0, 0.35 * _flat(a, b))


def _foot(at: Vec3, place: Vec3, points: Sequence[Vec3], step: int) -> Vec3:
    """Where stairs begin for somebody beside them: from the side they only look open."""
    if abs(place.z - at.z) > 25.0:
        for point in reversed(points[:step]):
            if abs(point.z - at.z) < 25.0:
                return point if _flat(at, point) > 40.0 else place
    return place


async def _led(
    target: Place, reach: float, sprint: bool, end: float, escape: Escape
) -> Walk | None:
    """Let the game's own AI walk the player, as it walks an NPC; None when it does not get on.

    It keeps to the roads, turns like a person and opens doors on its way.
    """
    heading: Vec3 | None = None  # where the order leads
    stop: Vec3 | None = None  # a stop on the way when the goal is not loaded yet
    rested, since = None, time.monotonic()
    ended: list[str] = []

    def over(ev: EventContext) -> None:
        if ev.payload.get("actor_id") == PLAYER_FORM_ID:
            ended.append(str(ev.payload.get("result", "")))

    listener = bus.subscribe("npc_travel_end", over)
    try:
        while True:
            me, goal, ui = get_player(), _spot(target), get_ui()
            if me is None or ui is None:
                if time.monotonic() > end:
                    return Walk("timeout")
                await _wait(0.2)
                continue
            if goal is None:
                return Walk("gone")
            left = _flat(me.pos, goal)
            if left <= reach and abs(me.pos.z - goal.z) < _FLOOR:
                return Walk("arrived", left)
            if time.monotonic() > end:
                return Walk("timeout", left)
            if ui.is_paused or _BUSY_MENUS.intersection(ui.menus):
                return Walk("menu", left)
            if "player" in ended:
                return Walk("player", left)
            escape.look()
            now = time.monotonic()
            if rested is None or _flat(rested, me.pos) > 60.0:
                rested, since = me.pos, now
            elif now - since > _IDLE:
                return None
            there = stop is not None and _flat(me.pos, stop) < 300.0
            if heading is None or there or _flat(heading, goal) > max(100.0, left * 0.2):
                heading, stop = goal, None
                if not isinstance(target, int):
                    path = find_path(PLAYER_FORM_ID, goal)
                    if path is not None and path.points and not path.reachable:
                        stop = path.points[-1]
                        if _flat(me.pos, stop) < 300.0:
                            return None
                place = target if isinstance(target, int) else stop or goal
                speed = TRAVEL_RUN if sprint else TRAVEL_JOG
                near = max(reach * 0.7, 40.0)
                ended.clear()
                if not travel_to(
                    PLAYER_FORM_ID, place, near, speed, stay=True, stop_on_combat=False
                ):
                    return None
            await _wait(_STEP)
            # "cancelled" is the order before this one.
            if not {"player", "arrived", "cancelled"}.issuperset(ended):
                return None
    finally:
        bus.unsubscribe(listener)
        release_npc(PLAYER_FORM_ID, "package")


async def _walk(
    target: Place, reach: float, sprint: bool, end: float, escape: Escape, hands: _Hands
) -> Walk:
    """Walk to a target in the same place, following it when it moves."""
    points: list[Vec3] = []
    planned: Vec3 | None = None
    caught: Vec3 | None = None
    was: Vec3 | None = None
    began = drawn = looked = tried = 0.0
    step = stuck = 0
    best, since = math.inf, time.monotonic()
    while True:
        me, goal, ui = get_player(), _spot(target), get_ui()
        if me is None or ui is None:
            if time.monotonic() > end:
                return Walk("timeout")
            await _wait(0.2)
            continue
        if goal is None:
            return Walk("gone")
        left = _flat(me.pos, goal)
        if left <= reach and abs(me.pos.z - goal.z) < _FLOOR:
            return Walk("arrived", left)
        if time.monotonic() > end:
            return Walk("timeout", left)
        if ui.is_paused or _BUSY_MENUS.intersection(ui.menus):
            return Walk("menu", left)
        escape.look()
        if planned is None or _flat(planned, goal) > max(100.0, left * 0.2):
            path = find_path(PLAYER_FORM_ID, goal)
            if path is None or not path.points:
                return Walk("no way", left)
            points, planned, step = [*path.points, *([goal] if path.reachable else [])], goal, 0
            best, since, began = math.inf, time.monotonic(), left
            drawn = since
        step, place, off = _on_way(me.pos, points, step)
        rest = _length(place, points, step)
        if rest < 45.0 and off < 90.0:
            # It hangs or lies high above the end of the way; or no foot can stand any nearer.
            if left <= max(reach, _NEAREST) and (left <= reach or abs(me.pos.z - goal.z) < _FLOOR):
                return Walk("arrived", left)
            if left > began - 300.0:
                return Walk("no way", left)
            planned = None  # more of the world is loaded now: look for the next part of the way
            continue
        now = time.monotonic()
        if off > 500.0 and now - drawn > 1.0:  # thrown off the way
            planned = None
            continue
        # Fast legs look further ahead, or they run past every bend and turn back.
        pace = _flat(me.pos, was) / max(now - looked, 0.01) if was is not None else 0.0
        was, looked = me.pos, now
        see = 60.0 if stuck else min(max(150.0, pace * 0.35), 600.0)
        # Around a bend one looks only as far as the body gets straight.
        shorter = [see * part for part in (1.0, 0.6, 0.35) if see * part > 45.0] + [40.0]
        climbs = _climbs(place, _further(place, points, step, 100.0))
        wide = sprint and not climbs and left > _SPRINT_FROM
        if climbs and _flat(me.pos, place) > 25.0:
            aim = _foot(me.pos, place, points, step)
        else:
            if wide:
                shorter.insert(0, max(_WIDE, see + 1.0))
            goals = [_further(place, points, step, far) for far in shorter]
            aim = _first_open(me.pos, goals)
            wide = wide and aim is goals[0]
            if wide:
                aim = goals[1]
        yaw = math.atan2(aim.x - me.pos.x, aim.y - me.pos.y)
        if _flat(me.pos, aim) < 70.0 and now - tried > 1.5:
            tried = now
            if await _open_ahead(yaw, hands.release):
                best, since = math.inf, time.monotonic()
                continue
        if rest + off < best - 5.0:
            best, since = rest + off, now
        elif now - since > _WALL:
            if caught is None or _flat(me.pos, caught) > 400.0:
                caught, stuck = me.pos, 0  # another obstacle, not the same one again
            stuck += 1
            if stuck > 8:
                return Walk("stuck", left)
            hands.release()
            if await _get_past(yaw, stuck) == "nothing":
                side = (2.3, -2.3, 1.4, -1.4)[(stuck - 1) % 4]  # back and aside, along the wall
                await _step_aside(yaw, side, 0.4 + 0.15 * stuck)
            planned = None
            continue
        if stuck and caught is not None and _flat(me.pos, caught) > 400.0:
            stuck = 0
        turn = abs(math.remainder(yaw - me.angle.z, 2.0 * math.pi))
        look(yaw, glide=0.09 if turn > _SHARP or climbs else 0.2)
        if turn > _SHARP:  # at a run one flies past the bend
            hands.release()
            await _wait(_STEP)
            continue
        hands.hold("forward")
        if wide:
            hands.hold("sprint")
        else:
            hands.release("sprint")
        await _wait(_STEP)


class _Hands:
    """Keys a walk holds, so that each is pressed and released once."""

    def __init__(self) -> None:
        self._held: dict[str, _Grip] = {}

    def hold(self, control: str) -> None:
        if control not in self._held and (key := key_of(control)):
            self._held[control] = _grab(key)

    def release(self, *controls: str) -> None:
        for control in controls or tuple(self._held):
            if (grip := self._held.pop(control, None)) is not None:
                _let_up(grip)


def _route(target: int) -> list[int] | None:
    """Doors between the player and a reference; empty in one place, None when there is no way."""
    find_route = getattr(get_backend(), "find_door_route", None)
    route = find_route(PLAYER_FORM_ID, target) if find_route else None
    return None if route is None else [int(door) for door in route]


async def go(
    target: Place,
    *,
    reach: float = 120.0,
    sprint: bool = True,
    timeout: float = 90.0,
    keys: bool = False,
    shake_off: bool = False,
) -> Walk:
    """Walk to a reference or a point over the navmesh, following a target that moves.

    The game's AI leads the player as it leads NPCs. Where it does not get on, and always with
    `keys=True`, the walk holds the movement keys itself; only then does `sprint` really sprint.

    With `shake_off` enemies on the way give up the chase: in a fight the AI only crawls.

    A reference in another place is reached through as many doors as it takes, except locked ones.
    The keys are released however it ends. Not for a player on a horse.
    """
    escape = Escape(shake_off)
    if isinstance(target, str):
        target = find(target)
    end = time.monotonic() + timeout
    me = get_actor(PLAYER_FORM_ID)
    if me is not None and me.sit_sleep_state >= SIT_SLEEP_SITTING:
        await press("forward", 0.3)
        await _wait(2.0)
        me = get_actor(PLAYER_FORM_ID)
        if me is not None and me.sit_sleep_state >= SIT_SLEEP_SITTING:
            return Walk("seated")
    if isinstance(target, int):
        if get_ref_details(target) is None:
            return Walk("gone")
        route = _route(target)
        if route is None:
            return Walk("no door")
        for door in route:
            left = end - time.monotonic()
            passed = await go_through(
                door, sprint=sprint, timeout=left, keys=keys, shake_off=shake_off
            )
            if not passed:
                return passed
    for attempt in range(_TRIES):
        if not keys and (led := await _led(target, reach, sprint, end, escape)) is not None:
            return led
        hands = _Hands()
        try:
            walk = await _walk(target, reach, sprint, end, escape, hands)
        finally:
            hands.release()
        # The keys see only the loaded land. On a long way they help the AI over a hitch, and it
        # leads on; only what is near is given up.
        if keys or walk or walk.reason not in ("no way", "stuck") or walk.distance < _LONG_WAY:
            return walk
        here = get_actor(PLAYER_FORM_ID)
        if here is not None:
            await _step_aside(here.angle.z, 1.3 if attempt % 2 else -1.3, 0.6)
    return walk


async def go_through(
    door: int | str,
    *,
    sprint: bool = True,
    timeout: float = 60.0,
    keys: bool = False,
    shake_off: bool = False,
) -> Walk:
    """Walk to a door, open it and wait until the player stands on the other side."""
    if isinstance(door, str):
        door = find(door)
    end = time.monotonic() + timeout
    came = await go(
        door, reach=130.0, sprint=sprint, timeout=timeout, keys=keys, shake_off=shake_off
    )
    here = get_ref_details(PLAYER_FORM_ID)
    ref = get_ref_details(door)
    if not came or here is None or ref is None:
        return came if not came else Walk("gone")
    activate_ref(door)
    if not ref.leads_to_form_id:  # a door inside one place
        await _wait(1.0)
        return came
    while time.monotonic() < end:
        await _wait(0.3)
        ui, now = get_ui(), get_ref_details(PLAYER_FORM_ID)
        if ui is None or now is None or ui.is_open(_LOADING):
            continue
        if ui.message is not None:
            return Walk("menu")
        # Some doors lead to another spot of the same land.
        if _place_of(now) != _place_of(here) or _flat(now.pos, here.pos) > 600.0:
            await _wait(0.5)
            return Walk("arrived", 0.0)
    return Walk("timeout")


async def use(ref: int | str, *, timeout: float = 60.0) -> Walk:
    """Walk to a thing and activate it: a lever, a chair, a book, an item lying around."""
    if isinstance(ref, str):
        ref = find(ref)
    came = await go(ref, timeout=timeout)
    if came:
        await look_at(ref)
        activate_ref(ref)
        await _wait(0.4)
    return came
