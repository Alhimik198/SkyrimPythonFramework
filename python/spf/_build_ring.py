"""Things in a circle: logs around a fire, candles around an altar."""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import replace

from spf import _build_spots as spots
from spf._build_spots import Around, NoRoom, Pose, Spot, Wish
from spf.space import _Frame
from spf.types import Vec3


def _facing(wish: Wish) -> tuple[float, float, float]:
    """Width along the circle, depth, and the yaw when the centre is north of it. A log or another
    thing without a known front lies with its long side to the centre."""
    size, s, front = wish.thing.size, wish.scale, wish.thing.front
    if front is None and size.y > 1.2 * size.x and wish.thing.kind != "furniture":
        return size.y * s, size.x * s, math.pi / 2
    turn = spots.facing(wish.thing, 0.0)
    if abs(math.sin(turn)) > 0.7:
        return size.y * s, size.x * s, turn
    return size.x * s, size.y * s, turn


def least_radius(wishes: Sequence[Wish]) -> float:
    """The smallest circle on which they do not touch each other."""
    count = len(wishes)
    width = max(_facing(w)[0] + w.gap for w in wishes)
    deep = max(_facing(w)[1] for w in wishes)
    if count < 3:
        return deep / 2 if count == 2 else 0.0
    return width / (2 * math.tan(math.pi / count)) + deep / 2


def ring(
    wishes: Sequence[Wish],
    center: Vec3,
    target: Pose | None,
    radius: float | None,
    taken: Sequence[Pose],
    around: Around,
    way: float,
    *,
    outdoors: bool,
) -> list[Spot]:
    """All of them evenly around a point, their middles `radius` from it. The circle is turned a
    little when something is in the way of one of them. `way`: the first gap is there."""
    least = least_radius(wishes)
    deep = max(_facing(w)[1] for w in wishes)
    if radius is None:
        radius = max((max(target.half) if target else 0.0) + 45 + deep / 2, least)
    elif radius < least - 0.5:
        raise NoRoom(
            f"{len(wishes)} of them need a circle with a `radius` of at least {least:.0f}, "
            f"not {radius:.0f}"
        )
    step = math.tau / len(wishes)
    best: list[Spot] = []
    least_off, failed = 1e9, None
    for turn in (0.5, 0.75, 0.25, 0.0):
        try:
            found, off = _try(wishes, center, radius, way + turn * step, taken, around, outdoors)
        except NoRoom as exc:
            failed = failed or exc
            continue
        if off < least_off:
            best, least_off = found, off
        if off < 20 and not any(spot.notes for spot in found):
            break
    if not best:
        raise NoRoom(f"no circle of {len(wishes)} with a radius of {radius:.0f}: {failed}")
    return best


def _try(
    wishes: Sequence[Wish], center: Vec3, radius: float, start: float,
    taken: Sequence[Pose], around: Around, outdoors: bool,
) -> tuple[list[Spot], float]:  # fmt: skip
    out: list[Spot] = []
    worst = 0.0
    for number, wish in enumerate(wishes):
        way = start + number * math.tau / len(wishes)
        goal = _Frame(center, way).at(radius, 0, 0)
        if wish.yaw is None and wish.face is None:
            wish = replace(wish, yaw=way + math.pi + _facing(wish)[2])
        size = max(wish.thing.size.x, wish.thing.size.y) * wish.scale
        level = spots.floor_near(goal, size / 2 + 30, outdoors=outdoors)

        def rate(pose: Pose, there: Vec3 = goal) -> float:
            return spots.flat(pose.foot, there)

        try:
            before = [*taken, *(spot.pose for spot in out)]
            spot = spots.choose(wish, level, way, rate, before, around)
        except NoRoom as exc:
            raise NoRoom(f"number {number + 1} at {goal.x:.0f}, {goal.y:.0f}: {exc}") from exc
        off = spots.flat(spot.pose.foot, goal)
        worst = max(worst, off)
        if off > 20:
            spot.notes.append(
                out_of_place(spot, wish, goal, level, before, around, "off its place in the circle")
            )
        out.append(spot)
    return out, worst


def out_of_place(
    spot: Spot, wish: Wish, goal: Vec3, level: spots.Level, taken: Sequence[Pose],
    around: Around | None, words: str,
) -> str:  # fmt: skip
    """How far a thing is from where it belongs, and what was in its way there."""
    there = spots.stand(wish.thing, goal, spot.pose.yaw, wish.scale)
    z = level.under(there)
    if z is not None:
        there = spots.stand(wish.thing, replace(goal, z=z), there.yaw, wish.scale)
    bad = spots.troubles(there, around) if around is not None else []
    reason = spots.why_not(level, there, taken, 0.0)
    reason = reason or (bad[0][1] if bad and bad[0][1] else "something was in its way")
    return f"{spots.flat(spot.pose.foot, goal) / 0.7:.0f} cm {words}: {reason}"
