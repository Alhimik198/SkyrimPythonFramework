"""Where a thing can stand: tops of tables, walls and floors felt with rays, and what is wrong with
a place. Knows nothing of Krypton and changes nothing.

Local axes of a thing: +Y is ahead. Where its front is, `PlaceableObject.front` tells; where that is
not known, the back is taken to be ahead, as cupboards and counters of the game have it.
"""

from __future__ import annotations

import math
import time
from collections import Counter
from collections.abc import Callable, Sequence
from dataclasses import dataclass, field, replace

from spf.actor_ai import get_ref_details
from spf.api import get_player, get_references_in_range
from spf.catalog import _WORD, PlaceableObject, get_object
from spf.observe import RayHit, find_path, get_navmesh
from spf.overlaps import Overlap, _ask
from spf.space import _cast, _Frame
from spf.types import PLAYER_FORM_ID, Vec3

BODY = 45.0  # a person gets through a gap of this width
SLOPE = 16.0  # outdoors a thing may sink so deep into the ground, or hang so high at one end
_CLOSE = 3.0  # the usual gap between things on a table
_TRIES = 6  # places that are looked at closely
_DOOR, _FURNITURE = 29, 40


class NoRoom(ValueError):
    """There is no such place, in words for the assistant."""


@dataclass(frozen=True, slots=True)
class Pose:
    """A thing in its place. `pos` is the origin of the model, `yaw` in radians."""

    thing: PlaceableObject
    pos: Vec3
    yaw: float
    scale: float = 1.0

    @property
    def half(self) -> tuple[float, float]:
        """Half of the depth and of the width."""
        size = self.thing.size
        return size.y * self.scale / 2, size.x * self.scale / 2

    @property
    def height(self) -> float:
        return self.thing.size.z * self.scale

    @property
    def foot(self) -> Vec3:
        """The middle of the bottom."""
        low, high, s = self.thing.low, self.thing.high, self.scale
        middle = (low.y + high.y) / 2 * s, (low.x + high.x) / 2 * s
        return _Frame(self.pos, self.yaw).at(*middle, low.z * s)

    def spots(self, step: float = 1e9, grown: float = 0.0) -> list[Vec3]:
        """Points all over the bottom, at least three by three."""
        frame, (ahead, right) = _Frame(self.foot, self.yaw), self.half
        rows, columns = (max(2, min(math.ceil(2 * side / step), 12)) for side in (ahead, right))
        a, r = ahead + grown, right + grown
        return [
            frame.at(a * (2 * i / rows - 1), r * (2 * k / columns - 1), 0.0)
            for i in range(rows + 1)
            for k in range(columns + 1)
        ]


def stand(thing: PlaceableObject, foot: Vec3, yaw: float, scale: float = 1.0) -> Pose:
    """The pose in which the middle of the bottom is at `foot`."""
    there = Pose(thing, Vec3(0, 0, 0), yaw, scale).foot
    return Pose(thing, Vec3(foot.x - there.x, foot.y - there.y, foot.z - there.z), yaw, scale)


def front_of(thing: PlaceableObject) -> float:
    """Where the front looks in the own axes of a thing."""
    return math.pi if thing.front is None else thing.front


def facing(thing: PlaceableObject, way: float) -> float:
    """The yaw at which the front of a thing looks that way."""
    return way - front_of(thing)


def gap_between(one: Pose, other: Pose) -> float:
    """How far apart two bottoms are, seen from above; below 0 they meet."""
    a, b = one.foot, other.foot
    best = -1e9
    for yaw in (one.yaw, one.yaw + math.pi / 2, other.yaw, other.yaw + math.pi / 2):
        x, y = math.sin(yaw), math.cos(yaw)
        reach = 0.0
        for pose in (one, other):
            ahead, right = pose.half
            turn = pose.yaw - yaw
            reach += ahead * abs(math.cos(turn)) + right * abs(math.sin(turn))
        best = max(best, abs((b.x - a.x) * x + (b.y - a.y) * y) - reach)
    return best


def heading(a: Vec3, b: Vec3) -> float:
    return math.atan2(b.x - a.x, b.y - a.y)


def flat(a: Vec3, b: Vec3) -> float:
    return math.hypot(a.x - b.x, a.y - b.y)


_seen: dict[int, Pose | None] = {}
"""Things met by rays in this call: every question costs a frame, and rays are thousands."""


def pose_of(ref_id: int) -> Pose | None:
    """How a thing of the world stands; asked once in a call (see `forget`)."""
    if ref_id not in _seen:
        _seen[ref_id] = _ask_pose(ref_id)
    return _seen[ref_id]


def forget() -> None:
    """A new call: things may stand elsewhere now."""
    _seen.clear()


def _ask_pose(ref_id: int) -> Pose | None:
    ref = get_ref_details(ref_id)
    thing = get_object(ref.base_form_id) if ref is not None else None
    if ref is None or thing is None:
        return None
    return Pose(thing, ref.pos, ref.angle.z, ref.scale or 1.0)


# -- Level places ------------------------------------------------------------------------------


@dataclass(slots=True)
class Level:
    """A level place as cells: which of them are free, and how high they are."""

    frame: _Frame
    step: float
    level: float
    cells: dict[tuple[int, int], float]
    ground: frozenset[int] = frozenset()  # what it is made of
    rough: bool = False  # ground outdoors: a slope is no fault
    near: tuple[Vec3, float] | None = None  # only here are places

    def part(self, at: Vec3, reach: float) -> Level:
        """Only the cells near a point as places; the rest is still felt under a thing."""
        return replace(self, near=(at, reach))

    def height(self, at: Vec3) -> float | None:
        ahead, right, _ = self.frame.of(at)
        return self.cells.get((round(ahead / self.step), round(right / self.step)))

    def centers(self) -> list[Vec3]:
        return [
            Vec3((p := self.frame.at(i * self.step, k * self.step, 0)).x, p.y, z)
            for (i, k), z in self.cells.items()
            if self.near is None
            or flat(self.frame.at(i * self.step, k * self.step, 0), self.near[0]) < self.near[1]
        ]

    def under(self, pose: Pose, grown: float = 0.0) -> float | None:
        """The height a thing would stand at, or None when a part of it has no free place."""
        heights = [self.height(at) for at in pose.spots(self.step, grown)]
        known = [h for h in heights if h is not None]
        if len(known) < len(heights):
            return None
        spread = max(known) - min(known)
        if self.rough and spread >= 4.0:  # sunk at the upper end rather than hanging at the lower
            low = min(0.35 * spread, 8.0)
            return min(known) + low if spread - low <= sinks(pose) else None
        if spread > max(4.0, 0.3 * max(pose.half)):
            return None
        return max(known) if spread < 4.0 else sum(known) / len(known)


def cm(*sides: float) -> str:
    """Sides in units as centimetres, the longest first."""
    return "x".join(f"{side / 0.7:.0f}" for side in sorted(sides, reverse=True)) + " cm"


def free_place(level: Level, taken: Sequence[Pose] = ()) -> tuple[float, float]:
    """The sides of the largest rectangle that is free on a level."""
    free = set(level.cells)
    for pose in taken:
        if abs(pose.foot.z - level.level) < 60:
            frame, (ahead, right) = _Frame(pose.foot, pose.yaw), pose.half
            for i, k in list(free):
                a, r, _ = frame.of(level.frame.at(i * level.step, k * level.step, 0))
                if abs(a) < ahead and abs(r) < right:
                    free.discard((i, k))
    if not free:
        return 0.0, 0.0
    columns = sorted({k for _, k in free})
    best = (0, 0)
    tall = dict.fromkeys(columns, 0)
    for i in range(min(i for i, _ in free), max(i for i, _ in free) + 1):
        for k in columns:
            tall[k] = tall[k] + 1 if (i, k) in free else 0
        for n, k in enumerate(columns):
            low = tall[k]
            for far, other in enumerate(columns[n:]):
                if other != k + far or not tall[other]:
                    break
                low = min(low, tall[other])
                if low * (far + 1) > best[0] * best[1]:
                    best = low, far + 1
    return best[0] * level.step, best[1] * level.step


def room_words(level: Level, wish: Wish, taken: Sequence[Pose] = ()) -> str:
    """How much room there is and how much was asked, for the next try."""
    size, room = wish.thing.size, sorted(free_place(level, taken))
    asked = sorted((size.x * wish.scale, size.y * wish.scale))
    words = f"largest free place {cm(*room)}, asked {cm(*asked)}"
    if room[0] >= asked[0] and room[1] >= asked[1]:
        turned = wish.yaw is not None or wish.face is not None
        if turned and asked[1] > 1.2 * asked[0]:
            words += ", so it may fit when turned (leave out `yaw` and `face`)"
        else:
            words += ", which is too tight between the things there"
    return words


def _feel(
    frame: _Frame,
    ahead: float,
    right: float,
    step: float,
    top: float,
    bottom: float,
    good: Callable[[RayHit], bool],
    expected: float | None = None,
    tolerance: float = 2.5,
) -> Level | None:
    """Rays from `top` to `bottom` over a rectangle around the frame."""
    rows, columns = int(ahead // step), int(right // step)
    keys = [(i, k) for i in range(-rows, rows + 1) for k in range(-columns, columns + 1)]
    rays = []
    for i, k in keys:
        at = frame.at(i * step, k * step, 0)
        rays.append((Vec3(at.x, at.y, top), Vec3(at.x, at.y, bottom)))
    hits = _cast(rays, "item")
    if hits is None:
        return None
    fits = {
        key: hit.pos.z
        for key, hit in zip(keys, hits, strict=True)
        if hit and hit.normal.z > 0.85 and good(hit)
    }
    if expected is not None:
        fits = {key: z for key, z in fits.items() if abs(z - expected) < 60}
    if not fits:
        return None
    bins = Counter(round(z / 2) for z in fits.values())
    most = max(bins, key=lambda b: bins[b] + bins[b - 1] + bins[b + 1]) * 2.0
    cells = {key: z for key, z in fits.items() if abs(z - most) <= tolerance}
    met = {key: hit.ref_id for key, hit in zip(keys, hits, strict=True) if key in cells}
    return Level(frame, step, most, cells, frozenset(met.values()))


def sinks(pose: Pose) -> float:
    """How deep the upper end of a thing may be in sloping ground."""
    return max(SLOPE, 0.4 * pose.height)


def is_table(thing: PlaceableObject) -> bool:
    """Something people sit at."""
    words = set(_WORD.findall(f"{thing.editor_id} {thing.model}".replace("\\", " ")))
    return bool({w.casefold() for w in words} & {"table", "counter", "desk", "bar"})


def under(pose: Pose) -> set[int]:
    """What a thing stands on."""
    rays = [
        (Vec3(at.x, at.y, at.z + 40), Vec3(at.x, at.y, at.z - 60))
        for at in pose.spots(max(pose.half) / 2, 6.0)
    ]
    return {hit.ref_id for hit in _cast(rays, "item") or [] if hit and hit.normal.z > 0.6}


def top_of(ref_id: int) -> tuple[Level, Pose]:
    """The top of a table, a counter, a shelf. What stands on it takes its cells."""
    target = pose_of(ref_id)
    if target is None:
        raise NoRoom("nothing can be put on that: it is not loaded or has no known size")
    ahead, right = target.half
    step = min(max(max(ahead, right) / 25, 3.0), 10.0)
    foot, top = target.foot, target.foot.z + target.height
    ours: dict[int, bool] = {ref_id: True}

    def good(hit: RayHit) -> bool:
        if hit.ref_id not in ours:  # a counter is made of several pieces
            next_to = pose_of(hit.ref_id) if hit.ref_id else None
            ours[hit.ref_id] = (
                next_to is not None
                and next_to.thing.kind == "static"
                and abs(next_to.foot.z + next_to.height - top) < 3
                and next_to.height > 15
            )
        return ours[hit.ref_id]

    frame = _Frame(foot, target.yaw)
    found = _feel(frame, ahead + 45, right + 45, step, top + 35, foot.z + 4, good)
    if found is None:
        size = cm(2 * ahead, 2 * right)
        raise NoRoom(f"{target.thing.title} ({size}) has no level top with a free place on it")
    return found, target


def top_of_plan(target: Pose) -> Level:
    """The top of a table that is not in the world yet: taken to be flat all over."""
    ahead, right = target.half
    step = min(max(max(ahead, right) / 25, 3.0), 10.0)
    foot, z = target.foot, target.foot.z + target.height
    rows, columns = int((ahead - 2) // step), int((right - 2) // step)
    cells = {(i, k): z for i in range(-rows, rows + 1) for k in range(-columns, columns + 1)}
    return Level(_Frame(foot, target.yaw), step, z, cells)


def seats_at(target: Pose, seats: Sequence[Pose]) -> list[Vec3]:
    """The points of the rim of a table before those who sit at it."""
    out: list[Vec3] = []
    frame = _Frame(target.foot, target.yaw)
    for chair in seats:
        if abs(chair.foot.z - target.foot.z) > 40 or gap_between(chair, target) > 45:
            continue
        for at, look in chair.thing.seats or ((Vec3(0, 0, 0), front_of(chair.thing)),):
            sitter = _Frame(chair.pos, chair.yaw).at(at.y * chair.scale, at.x * chair.scale, 0)
            to_table = heading(sitter, target.foot)
            if len(chair.thing.seats) > 1 and math.cos(chair.yaw + look - to_table) < 0:
                continue  # a bench: this one looks away
            ahead, right, _ = frame.of(sitter)
            a, r = (max(side - 4.0, 1.0) for side in target.half)
            point = frame.at(min(max(ahead, -a), a), min(max(right, -r), r), 0)
            if all(flat(point, other) > 15 for other in out):
                out.append(point)
    return out


def seats_around(target: Pose, count: int, width: float, away: float) -> list[tuple[Vec3, float]]:
    """Where seats stand around a table, and the way to it: long sides first, both the same."""
    ahead, right = target.half
    sides = [(right, ahead, 0.0), (right, ahead, math.pi)]
    sides += [(ahead, right, math.pi / 2), (ahead, right, -math.pi / 2)]
    sides.sort(key=lambda side: -side[0])
    room = [max(int(2 * half // width), 1) for half, _, _ in sides]
    share = [0, 0, 0, 0]
    for _ in range(count):  # opposite sides in turn; the short ones when a long one gets crowded
        side = min(range(4), key=lambda k: (share[k] >= room[k], k // 2, share[k]))
        share[side] += 1
    out = []
    for (half, off, turn), number in zip(sides, share, strict=True):
        frame = _Frame(target.foot, target.yaw + turn)
        for k in range(number):
            at = frame.at(off + away, half * ((2 * k + 1) / number - 1), 0)
            out.append((at, target.yaw + turn + math.pi))
    return out


def seats_beside(target: Pose, away: float, here: Vec3) -> list[tuple[Vec3, float]]:
    """Every place at a table, for when the even ones are taken or at a wall: all of the long sides
    before the short ones, from the middle outwards, on the side of the player first."""
    ahead, right = target.half
    out: list[tuple[float, float, float, tuple[Vec3, float]]] = []
    for half, off, turn in (
        (right, ahead, 0.0),
        (right, ahead, math.pi),
        (ahead, right, math.pi / 2),
        (ahead, right, -math.pi / 2),
    ):
        frame = _Frame(target.foot, target.yaw + turn)
        many = int(max(half - 15, 0) // 12)
        for k in range(-many, many + 1):
            at = frame.at(off + away, 12.0 * k, 0)
            out.append((-round(half), abs(k), flat(at, here), (at, target.yaw + turn + math.pi)))
    return [slot for *_, slot in sorted(out, key=lambda row: row[:3])]


def rim_of(target: Pose, count: int, known: Sequence[Vec3]) -> list[Vec3]:
    """Points before the seats, and more on the rim, far from each other, until there are enough."""
    out = list(known)
    frame, (ahead, right) = _Frame(target.foot, target.yaw), target.half
    ring = []
    for i in range(16):
        way = i * math.pi / 8
        ring.append(frame.at((ahead - 4) * math.cos(way), (right - 4) * math.sin(way), 0))
    while len(out) < count:
        out.append(max(ring, key=lambda p: min((flat(p, q) for q in out), default=0.0)))
    return out


def floor_near(center: Vec3, reach: float, *, outdoors: bool = False) -> Level:
    """The free floor around a point: what stands there takes its cells."""
    step = max(reach / 28, 5.0)
    found = _feel(
        _Frame(center, 0.0), reach, reach, step, center.z + 100, center.z - 120,
        lambda hit: hit.ref_id == 0 or not _is_loose(hit.ref_id), center.z,
        45.0 if outdoors else 8.0,
    )  # fmt: skip
    if found is None:
        raise NoRoom("there is no level floor there")
    found.rough = outdoors
    return found


def _is_loose(ref_id: int) -> bool:
    pose = pose_of(ref_id)
    return pose is not None and pose.thing.kind != "static"


# -- Walls -------------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Wall:
    """`foot` is on the wall at the floor, `yaw` looks into it."""

    foot: Vec3
    yaw: float
    distance: float


def walls_near(center: Vec3, reach: float = 500.0) -> list[Wall]:
    """Upright flat places around a point, the nearest first. `center` is on the floor."""
    ways = [i * math.pi / 48 for i in range(96)]
    rays = []
    for up in (50.0, 95.0, 135.0):  # taller than barrels and counters
        start = Vec3(center.x, center.y, center.z + up)
        rays += [(start, _Frame(start, yaw).at(reach, 0, 0)) for yaw in ways]
    hits = _cast(rays, "item") or []
    out: list[Wall] = []
    n = len(ways)
    for low, high, top in zip(hits[:n], hits[n : 2 * n], hits[2 * n :], strict=True):
        # What hangs on a wall or stands at it may be met at one of the heights
        low = max((low, high, top), key=lambda hit: hit.distance)
        if not (high and top) or abs(low.normal.z) > 0.3 or abs(high.distance - top.distance) > 45:
            continue
        thing = pose_of(low.ref_id) if low.ref_id else None
        if thing is not None and thing.thing.kind != "static":
            continue
        yaw = math.atan2(-low.normal.x, -low.normal.y)
        away = _Frame(center, yaw).of(low.pos)[0]  # straight to the wall, not along the ray
        foot = _Frame(center, yaw).at(away, 0, 0)
        same = (
            abs(math.remainder(w.yaw - yaw, math.tau)) < 0.2 and flat(w.foot, foot) < 40
            for w in out
        )
        if away > 5 and not any(same):
            out.append(Wall(foot, yaw, away))
    return sorted(out, key=lambda w: w.distance)


_SIDE = 6.0  # between the rays along a wall


def _wall_profile(wall: Wall, width: float, depth: float, height: float) -> list[float | None]:
    """How far the wall and what hangs on it stand out, along the wall; None: there is no wall."""
    frame = _Frame(wall.foot, wall.yaw)
    ups = [u for u in (10.0, 30.0, 60.0, 100.0, 150.0) if u < max(height, 40.0)]
    count = int(width // _SIDE)
    offs = [k * _SIDE for k in range(-count, count + 1)]
    start = -(depth + 30.0)
    rays = [(frame.at(start, k, u), frame.at(45.0, k, u)) for k in offs for u in ups]
    hits = _cast(rays, "item") or []
    out: list[float | None] = []
    for n in range(len(offs)):
        part = hits[n * len(ups) : (n + 1) * len(ups)]
        found = [-(start + hit.distance) for hit in part if hit]
        out.append(max(found) if len(found) * 2 > len(ups) else None)
    return out


# -- What is wrong with a place ----------------------------------------------------------------


@dataclass(slots=True)
class Around:
    """People, doors and seats near the work, read once for a call."""

    people: list[Vec3] = field(default_factory=list)
    doors: list[tuple[str, Pose]] = field(default_factory=list)
    seats: list[tuple[str, Pose]] = field(default_factory=list)


def look_around(center: int = PLAYER_FORM_ID, radius: float = 1500.0) -> Around:
    out = Around()
    people = get_references_in_range(center, radius, 64, actors_only=True) or []
    out.people = [p.pos for p in people]
    if (me := get_player()) is not None:
        out.people.append(me.pos)
    kinds = [_DOOR, _FURNITURE]
    for ref in get_references_in_range(center, radius, 256, base_form_types=kinds) or []:
        pose = pose_of(ref.form_id) if ref.name or ref.base_form_type == _DOOR else None
        if pose is not None:
            names = out.doors if ref.base_form_type == _DOOR else out.seats
            names.append((ref.name or "a door", pose))
    return out


def troubles(pose: Pose, around: Around, *, by_wall: bool = False) -> list[tuple[float, str]]:
    """Why a thing on the floor would be in the way: how bad (100: do not), and in words."""
    out: list[tuple[float, str]] = []
    foot = pose.foot
    for at in around.people:
        if abs(at.z - foot.z) < 100 and gap_between(pose, Pose(_dot(), at, 0.0)) < 20:
            out.append((100, "somebody stands there"))
    for name, door in around.doors:
        if abs(door.foot.z - foot.z) < 90 and gap_between(pose, door) < 65:
            out.append((100, f"it blocks the door ({name})"))
    for name, seat in around.seats:
        if abs(seat.foot.z - foot.z) > 60:
            continue
        look = front_of(seat.thing)
        ahead, right = seat.half
        reach = ahead * abs(math.cos(look)) + right * abs(math.sin(look))
        at = _Frame(seat.foot, seat.yaw + look).at(reach + 18, 0, 0)
        room = Pose(_dot(), at, seat.yaw)
        if gap_between(pose, room) < 12:
            out.append((60, f"nobody can get to {name}"))
    out += _narrows(pose, by_wall)
    return out


def _dot() -> PlaceableObject:
    side = Vec3(-8, -8, 0), Vec3(8, 8, 1)
    return PlaceableObject(0, "static", "", "", "", "", False, False, False, *side)


def _narrows(pose: Pose, by_wall: bool) -> list[tuple[float, str]]:
    """A thing in a passage: too little room on two opposite sides, and free ways along it."""
    if pose.height < 14:
        return []  # one steps over it
    up = min(pose.height * 0.6, 45.0)
    frame, (ahead, right) = _Frame(pose.foot, pose.yaw), pose.half
    ways = [(ahead, 0, 1, 0), (-ahead, 0, -1, 0), (0, right, 0, 1), (0, -right, 0, -1)]
    rays = [
        (frame.at(a + da, r + dr, up), frame.at(a + da * 121, r + dr * 121, up))
        for a, r, da, dr in ways
    ]
    hits = _cast(rays, "item")
    if hits is None:
        return []
    free = [hit.distance if hit else 120.0 for hit in hits]
    for one, two, k, m in ((0, 1, 2, 3), (2, 3, 0, 1)):
        if max(free[one], free[two]) < BODY and min(free[k], free[m]) >= BODY:
            return [(80, f"it leaves only {max(free[one], free[two]):.0f} units to pass by")]
    if not by_wall and any(14 < gap < BODY for gap in free):
        return [(8, "")]  # not pretty: a gap nobody gets through
    return []


def capsules_of(pose: Pose) -> list[list[float]]:
    """A box as capsules, a little smaller than it is."""
    ahead, right = pose.half
    height = pose.height
    long, short, along = (ahead, right, True) if ahead >= right else (right, ahead, False)
    radius = max(min(short, height / 2) * 0.88, 0.5)
    rows = 1 if radius > short * 0.7 else min(math.ceil(short / radius), 4)
    layers = max(1, min(math.ceil(height / (2.4 * radius)), 6))
    frame = _Frame(pose.foot, pose.yaw)
    out = []
    for layer in range(layers):
        room = height - 2.2 * radius
        up = 1.1 * radius + (room * layer / (layers - 1) if layers > 1 else max(room, 0) / 2)
        for row in range(rows):
            side = (short - radius) * (2 * row / (rows - 1) - 1) if rows > 1 else 0.0
            end = max(long - radius, 0.0)
            points = [(end, side), (-end, side)] if along else [(side, end), (side, -end)]
            a, b = (frame.at(*p, up) for p in points)
            out.append([a.x, a.y, a.z, b.x, b.y, b.z, radius])
    return out


def in_the_way(pose: Pose, ignore: Sequence[int] = ()) -> list[Overlap]:
    """What a thing would be in if it stood there."""
    capsules = capsules_of(pose)
    found = _ask(0, [0, 0, 0], 0.0, capsules, list(ignore), 2.5, [""] * len(capsules))
    return found or []


def hangs(pose: Pose) -> float | None:
    """How far the bottom is above what is under it; None: nothing is under it."""
    foot = pose.foot
    rays = []
    ahead, right = pose.half
    frame = _Frame(foot, pose.yaw)
    for a, r in ((0, 0), (0.6, 0.6), (0.6, -0.6), (-0.6, 0.6), (-0.6, -0.6)):
        at = frame.at(a * ahead, r * right, 0)
        rays.append((Vec3(at.x, at.y, foot.z + 3), Vec3(at.x, at.y, foot.z - 150)))
    hits = _cast(rays, "item")
    gaps = [hit.distance - 3 for hit in hits or [] if hit]
    return max(min(gaps), 0.0) if gaps else None


# -- Choosing ----------------------------------------------------------------------------------


@dataclass(slots=True)
class Wish:
    """One line of what the assistant asks for, with everything already looked up."""

    thing: PlaceableObject
    count: int = 1
    scale: float = 1.0
    gap: float = 3.0
    yaw: float | None = None  # radians
    face: Callable[[Vec3], float] | None = None  # the yaw for a place


@dataclass(slots=True)
class Spot:
    pose: Pose
    notes: list[str]


Rate = Callable[[Pose], float]


def _turn(wish: Wish, at: Vec3, usual: float) -> float:
    if wish.yaw is not None:
        return wish.yaw
    return wish.face(at) if wish.face is not None else usual


def _is_free(pose: Pose, taken: Sequence[Pose], gap: float) -> bool:
    foot = pose.foot
    return all(
        abs(foot.z - other.foot.z) > max(pose.height, other.height)
        or gap_between(pose, other) >= gap
        for other in taken
    )


def choose(
    wish: Wish,
    level: Level,
    usual_yaw: float,
    rate: Rate,
    taken: Sequence[Pose],
    around: Around | None,
    ignore: Sequence[int] = (),
    reachable_from: Vec3 | None = None,
    *,
    grown: float = 3.0,
) -> Spot:
    """The best free place on a level; `around` only for things on the floor."""
    rated: list[tuple[float, Pose]] = []
    for at in level.centers():
        pose = stand(wish.thing, at, _turn(wish, at, usual_yaw), wish.scale)
        rated.append((rate(pose), pose))
    rated.sort(key=lambda pair: pair[0])
    closer: list[tuple[float, Spot]] = []
    why: Counter[str] = Counter()
    for score, pose in rated:
        z = level.under(pose, min(wish.gap, grown))
        if z is None or not _is_free(pose, taken, wish.gap):
            continue
        at = pose.foot
        pose = stand(wish.thing, Vec3(at.x, at.y, z), pose.yaw, wish.scale)
        bad = troubles(pose, around) if around is not None else []
        met = in_the_way(pose, ignore)
        if level.rough:
            deep = sinks(pose) + 4
            met = [o for o in met if o.two not in level.ground or o.depth > deep]
        worst = sum(weight for weight, _ in bad) + sum(100 for _ in met)
        if reachable_from is not None and worst < 100:
            path = find_path(reachable_from, at)
            if path is not None and not path.reachable:
                worst += 90
                bad.append((90, "one cannot walk there"))
        words = [text for _, text in bad if text]
        words += [f"it is in {o.name or o.kind} 0x{o.two:X}, {o.depth:.0f} deep" for o in met[:2]]
        spot = Spot(pose, words)
        if not worst:
            return spot
        why.update(words)
        closer.append((score + worst * 3, spot))
        if len(closer) >= _TRIES * 4:
            break
    if not closer and grown:
        return choose(
            wish, level, usual_yaw, rate, taken, around, ignore, reachable_from, grown=0.0
        )
    if not closer and 0.5 < wish.gap <= _CLOSE:  # rather close together than not at all
        close = replace(wish, gap=0.5)
        return choose(
            close, level, usual_yaw, rate, taken, around, ignore, reachable_from, grown=0.0
        )
    if not closer:
        reason = why_not(level, rated[0][1], taken, wish.gap) if rated else ""
        why_words = "; ".join(filter(None, (reason, room_words(level, wish, taken))))
        raise NoRoom(
            f"no free level place of that size there ({why_words}); try another point, a smaller "
            "or fewer things"
        )
    best, spot = min(closer, key=lambda pair: pair[0])
    if best >= 180 and spot.notes:
        raise NoRoom("no good place there: " + "; ".join(word for word, _ in why.most_common(2)))
    return spot


def why_not(level: Level, pose: Pose, taken: Sequence[Pose], gap: float) -> str:
    """What keeps a thing from standing exactly there, in words; "" when it is not clear."""
    if not _is_free(pose, taken, gap):
        return "another thing of this call is there"
    points = pose.spots(level.step)
    z = pose.foot.z
    rays = [(Vec3(p.x, p.y, z + 100), Vec3(p.x, p.y, z - 120)) for p in points]
    hits = [hit for hit in _cast(rays, "item") or [] if hit]
    if len(hits) < 0.7 * len(points):
        return "there is no ground under a part of it"
    things: Counter[int] = Counter(
        hit.ref_id for hit in hits if hit.ref_id and hit.ref_id not in level.ground
    )
    if things:
        ref = things.most_common(1)[0][0]
        other = pose_of(ref)
        return f"{other.thing.title if other else 'something'} 0x{ref:X} is there"
    heights = [hit.pos.z for hit in hits]
    spread = max(heights) - min(heights)
    if spread > (sinks(pose) + 8 if level.rough else 4):
        return f"too steep: {spread / 0.7:.0f} cm higher at one end than at the other"
    met = [o for o in in_the_way(pose) if o.two not in level.ground]
    if met:
        return f"{met[0].name or met[0].kind} 0x{met[0].two:X} is there"
    return ""


def along_wall(
    wishes: Sequence[Wish], center: Vec3, taken: Sequence[Pose], around: Around, reach: float
) -> list[Spot]:
    """All of them side by side at the nearest wall that has room for the whole row: first the
    walls seen from there, then those of the rest of the room."""
    until = time.monotonic() + 7.0  # nothing else of the scripts runs meanwhile
    walls: list[Wall] = []
    for start in [center, *_other_places(center, reach)]:
        new = [w for w in walls_near(start, reach) if not any(_is_same(w, o) for o in walls)]
        for wall in new[:16]:
            if spots := _row_at(wishes, wall, taken, around):
                return spots
            if time.monotonic() > until:
                break
        walls += new
        if time.monotonic() > until:
            break
    if not walls:
        raise NoRoom("no wall within reach of that place; go nearer or give another point")
    walls.sort(key=lambda wall: flat(wall.foot, center))
    runs: list[float] = []
    until = time.monotonic() + 2.0
    sides = [_sides(w) for w in wishes]
    asked = sum(width + w.gap for (width, _, _), w in zip(sides, wishes, strict=True))
    for number in range(len(wishes) - 1, 0, -1):
        for wall in walls[:16]:
            if spots := _row_at(wishes[:number], wall, taken, around):
                at = spots[0].pose.foot
                raise NoRoom(
                    f"no wall of this room has place for {len(wishes)} in a row ({cm(asked)}); "
                    f"{number} would fit at {at.x:.0f}, {at.y:.0f}, {at.z:.0f}. Give fewer, "
                    "smaller ones, or put them at two walls"
                )
            if time.monotonic() > until:
                break
    for wall in walls[:6]:
        runs.append(_longest(_wall_profile(wall, 340, max(d for _, d, _ in sides), 60)))
    raise NoRoom(
        f"no wall near has a free place ({_stretch(max(runs), asked)}); try a smaller thing or a "
        "point elsewhere"
    )


def _longest(profile: Sequence[float | None]) -> float:
    """The longest stretch along a wall without a doorway or a thing standing there."""
    best = first = 0
    for n, out in enumerate(profile):
        if out is None or abs(out) > 32:
            first = n + 1
        best = max(best, n - first + 1)
    return max(best - 1, 0) * _SIDE


def _stretch(free: float, asked: float) -> str:
    words = f"the longest free stretch is {cm(free)}, asked {cm(asked)}"
    if free >= asked:
        words += ", but the floor before it, a door or a passage is in the way"
    return words


def _back_of(thing: PlaceableObject) -> tuple[float, bool]:
    """Where the front of a flat thing looks in its own axes, and whether that is known. What hangs
    on walls has its origin at the back."""
    if thing.front is not None:
        return thing.front, True
    low, high = (thing.low.x, thing.low.y), (thing.high.x, thing.high.y)
    aside = [abs(h + b) / max(h - b, 1.0) for b, h in zip(low, high, strict=True)]
    known = max(aside) > 0.3
    # A torch is deeper than it is wide, so the origin tells more than the shape
    sides = aside if known else [low[0] - high[0], low[1] - high[1]]
    thin = sides.index(max(sides))
    ahead = high[thin] + low[thin]  # above 0: most of it is on the plus side
    if thin:
        return (0.0 if ahead > 0 else math.pi), known
    return (math.pi / 2 if ahead > 0 else -math.pi / 2), known


FAR = 300.0  # a wall farther from a thing is not "its" wall


def on_wall(
    wishes: Sequence[Wish],
    center: Vec3,
    taken: Sequence[Pose],
    up: float | None,
    reach: float,
    target: Pose | None = None,
    origin: int = PLAYER_FORM_ID,
) -> list[Spot]:
    """Side by side on a wall, their middle `up` above the floor, where the wall is plain. Near to
    `target`, and over what hangs there already only when there is no other place."""
    until = time.monotonic() + 6.0
    runs = [0.0]
    decor = Decor(origin)
    over: list[Spot] = []
    far: list[tuple[float, Vec3]] = []
    for start in [center, *_other_places(center, reach)]:
        for wall in walls_near(start, reach)[:16]:
            found, covers = _hung_at(wishes, wall, taken, up, runs, decor)
            if found:
                away = min(
                    gap_between(s.pose, target) if target else flat(s.pose.foot, center) - 100
                    for s in found
                )
                if away > FAR:
                    far.append((away, found[0].pose.foot))
                elif not covers:
                    return found
                else:
                    over = over or found
            if time.monotonic() > until:
                break
    if over:
        return over
    if far:
        away, at = min(far, key=lambda one: one[0])
        raise NoRoom(
            f"no wall within {FAR / 70:.0f} m has a free place; the nearest one is "
            f"{away / 70:.1f} m away: give `wall` '{at.x:.0f}, {at.y:.0f}, {center.z:.0f}' to use "
            "it, or another `height` or a smaller thing"
        )
    asked = sum(_hung_size(w)[0] + w.gap for w in wishes)
    tall = max(w.thing.size.z * w.scale for w in wishes)
    raise NoRoom(
        "no plain piece of wall near is free at that height (the longest is "
        f"{cm(max(runs))}, asked {asked / 0.7:.0f} cm wide, {tall / 0.7:.0f} cm high); "
        "give another `height` (cm above the floor), a smaller thing or a point at another wall"
    )


class Decor:
    """What hangs on the walls already, also what no ray meets."""

    def __init__(self, origin: int) -> None:
        refs = get_references_in_range(origin, 1000.0, 256) or []
        self.refs = [(ref.form_id, ref.pos) for ref in refs if not ref.is_actor]

    def under(self, pose: Pose, yaw: float) -> list[str]:
        """What a thing would cover on a wall into which `yaw` looks."""
        frame, foot = _Frame(pose.foot, yaw), pose.foot
        wide = _along(pose, yaw)
        out = []
        for ref, at in self.refs:
            ahead, right, up = frame.of(at)
            if abs(ahead) > 45 or abs(right) > wide + 60 or not -80 < up < pose.height + 80:
                continue
            other = pose_of(ref)
            if other is None or other.thing.marker:
                continue
            size = other.thing.size
            ahead, right, up = frame.of(other.foot)
            if (
                2 < max(size.x, size.y, size.z) * other.scale < 200
                and abs(ahead) < 35
                and abs(right) < wide + _along(other, yaw) - 2
                and other.foot.z + other.height > foot.z + 2
                and other.foot.z < foot.z + pose.height - 2
            ):
                out.append(f"{other.thing.title} 0x{ref:X}")
        return out


def _along(pose: Pose, yaw: float) -> float:
    """Half of the width of a thing along a wall into which `yaw` looks."""
    ahead, right = pose.half
    turn = pose.yaw - yaw
    return ahead * abs(math.sin(turn)) + right * abs(math.cos(turn))


def _hung_size(wish: Wish) -> tuple[float, float, float]:
    """Width along the wall, how far it stands out, and height."""
    size, s = wish.thing.size, wish.scale
    side = abs(math.sin(_back_of(wish.thing)[0])) > 0.7
    return (size.y * s, size.x * s, size.z * s) if side else (size.x * s, size.y * s, size.z * s)


def _hung_at(
    wishes: Sequence[Wish],
    wall: Wall,
    taken: Sequence[Pose],
    up: float | None,
    runs: list[float],
    decor: Decor,
) -> tuple[list[Spot], bool]:
    """Places on this wall, and whether they cover something that hangs there."""
    over: list[Spot] = []
    fronts = [_back_of(w.thing) for w in wishes]
    sizes = [_hung_size(wish) for wish in wishes]
    frame = _Frame(wall.foot, wall.yaw)
    tall, deep = max(s[2] for s in sizes), max(s[1] for s in sizes)
    middle = up if up is not None else max(115.0, tall / 2 + 25)
    length = sum(s[0] + w.gap for s, w in zip(sizes, wishes, strict=True))
    count = int((length / 2 + 200) // _SIDE)
    rows = max(3, min(math.ceil(tall / 10), 9))
    ups = [middle + tall * (i / (rows - 1) - 0.5) for i in range(rows)]
    start = -(deep + 30.0)
    keys = range(-count, count + 1)
    rays = [
        (frame.at(start, k * _SIDE, u), frame.at(45.0, k * _SIDE, u)) for k in keys for u in ups
    ]
    hits = _cast(rays, "item") or []
    plain: dict[int, tuple[float, float]] = {}
    for n, k in enumerate(keys):
        part = hits[n * rows : (n + 1) * rows]
        if len(part) == rows and all(h and not (h.ref_id and _is_loose(h.ref_id)) for h in part):
            outs = [-(start + h.distance) for h in part]
            plain[k] = min(outs), max(outs)
    even = {k for k, (low, high) in plain.items() if high - low <= 7}
    runs.append(_longest([0.0 if k in even else None for k in keys]))
    for shift in sorted(range(-28, 29), key=abs):
        along, out = shift * _SIDE - length / 2, []
        for wish, (width, thick, _), (front, known) in zip(wishes, sizes, fronts, strict=True):
            side = along + (width + wish.gap) / 2
            along += width + wish.gap
            edge = range(
                math.floor((side - width / 2) / _SIDE), math.ceil((side + width / 2) / _SIDE) + 1
            )
            behind = [plain.get(k) for k in edge]
            lows = [b[0] for b in behind if b]
            highs = [b[1] for b in behind if b]
            if len(lows) < len(behind) or max(highs) - min(lows) > 7:
                break
            foot = frame.at(
                -(max(highs) + 0.3 + thick / 2), side, middle - wish.thing.size.z * wish.scale / 2
            )
            pose = stand(wish.thing, foot, wall.yaw + math.pi - front, wish.scale)
            if not _is_free(pose, taken, wish.gap) or any(o.depth > 4 for o in in_the_way(pose)):
                break
            words = "which side is its front is not known: look at the picture, else turn it"
            out.append(Spot(pose, [] if known else [words]))
        if len(out) < len(wishes):
            continue
        covered = [decor.under(spot.pose, wall.yaw) for spot in out]
        if not any(covered):
            return out, False
        if not over:
            over = out
            for spot, names in zip(out, covered, strict=True):
                if names:
                    spot.notes.append(
                        f"it covers what hangs there: {', '.join(names[:4])} (move it, or hide "
                        "them: spf_build_change clear with `refs`)"
                    )
    return over, bool(over)


def _is_same(one: Wall, other: Wall) -> bool:
    """The same part of a wall, seen from elsewhere."""
    if math.cos(one.yaw - other.yaw) < 0.95 or flat(one.foot, other.foot) > 120:
        return False
    return abs(_Frame(one.foot, one.yaw).of(other.foot)[0]) < 12


def _other_places(center: Vec3, reach: float) -> list[Vec3]:
    """Some points of the floor around, far from each other, to see the other walls from."""
    found: list[Vec3] = []
    points = []
    for triangle in get_navmesh(center, reach) or []:
        a, b, c = triangle
        points.append(Vec3((a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3))
    points = [p for p in points if abs(p.z - center.z) < 60 and flat(p, center) < reach]
    while points and len(found) < 4:
        best = max(points, key=lambda p: min(flat(p, q) for q in [center, *found]))
        if min(flat(best, q) for q in [center, *found]) < 200:
            break
        found.append(best)
    found.sort(key=lambda p: flat(p, center))
    return found


def _sides(wish: Wish) -> tuple[float, float, float]:
    """Width along a wall, depth, and the turn: its back goes to the wall, or a long side."""
    size, s = wish.thing.size, wish.scale
    if wish.thing.front is not None:
        turn = facing(wish.thing, math.pi)
        side = abs(math.sin(turn)) > 0.7
        return (size.y * s, size.x * s, turn) if side else (size.x * s, size.y * s, turn)
    if size.y > 1.6 * size.x and wish.thing.kind not in ("furniture", "container"):
        return size.y * s, size.x * s, math.pi / 2
    return size.x * s, size.y * s, 0.0


def _outs(
    profile: Sequence[float | None], sides: Sequence[tuple[float, float]], start: float
) -> list[tuple[float, float]] | None:
    """For things of these widths and gaps side by side: where along the wall, and how far it
    stands out there. None: a doorway, or something stands there."""
    middle = len(profile) // 2
    out = []
    for width, gap in sides:
        side = start + (width + gap) / 2
        start += width + gap
        first = middle + math.floor((side - width / 2) / _SIDE)
        last = middle + math.ceil((side + width / 2) / _SIDE)
        if first < 0 or last >= len(profile):
            return None
        known = [stand_out for stand_out in profile[first : last + 1] if stand_out is not None]
        if len(known) < 0.8 * (last + 1 - first) or max(map(abs, known)) > 32:
            return None
        if max(known) - min(known) > 34:
            return None
        out.append((side, max(known)))
    return out


def _row_at(
    wishes: Sequence[Wish], wall: Wall, taken: Sequence[Pose], around: Around
) -> list[Spot]:
    sides = [_sides(w) for w in wishes]
    widths = [(width, wish.gap) for (width, _, _), wish in zip(sides, wishes, strict=True)]
    length = sum(width + gap for width, gap in widths)
    depth = max(d for _, d, _ in sides)
    span = min(length / 2 + 340, 700)
    profile = _wall_profile(wall, span, depth, max(w.thing.size.z * w.scale for w in wishes))
    shifts = sorted((k * _SIDE * 2 for k in range(-28, 29)), key=abs)
    fits = [(k, outs) for k in shifts if (outs := _outs(profile, widths, k - length / 2))]
    if not fits:
        return []
    frame = _Frame(wall.foot, wall.yaw)
    wide = max(abs(k) for k, _ in fits) + length / 2 + 10
    floor = _feel(
        frame, depth + 40, wide, 8.0, wall.foot.z + 100, wall.foot.z - 60,
        lambda hit: hit.ref_id == 0 or not _is_loose(hit.ref_id), wall.foot.z, 8.0,
    )  # fmt: skip
    looked = 0
    for _, outs in fits if floor is not None else ():
        poses: list[Pose] = []
        for (side, stands_out), (_, deep, turn), wish in zip(outs, sides, wishes, strict=True):
            foot = frame.at(-(stands_out + 1.5 + deep / 2), side, 0)
            pose = stand(wish.thing, foot, _turn(wish, foot, wall.yaw + turn), wish.scale)
            z = floor.under(pose) if floor is not None else None
            if z is None or not _is_free(pose, taken, wish.gap):
                break
            poses.append(stand(wish.thing, Vec3(foot.x, foot.y, z), pose.yaw, wish.scale))
        if len(poses) < len(wishes):
            continue
        looked += 1
        bad = (
            in_the_way(p) or any(t[0] >= 50 for t in troubles(p, around, by_wall=True))
            for p in poses
        )
        if not any(bad):
            return [Spot(pose, []) for pose in poses]
        if looked >= _TRIES:
            break
    return []
