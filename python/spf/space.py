"""A sense of space without a picture: a map of a place as text, and whether a body fits there."""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass

from spf.actor_ai import get_ref_details
from spf.api import get_form_details
from spf.observe import RayHit, _point, cast_rays
from spf.types import Vec3

_CHUNK = 1500  # rays in one frame of the game
_BREAST = 60.0  # a wall is what stops a body here
_FLAT = 6.0  # a step nobody notices
_KINDS = {
    24: "activator", 27: "book", 28: "container", 29: "door", 31: "light", 32: "thing",
    34: "static", 36: "movable static", 38: "tree", 39: "plant", 40: "furniture", 43: "person",
    46: "food or potion", 61: "thing", 62: "person",
}  # fmt: skip


@dataclass(frozen=True, slots=True)
class SpaceThing:
    """What the rays of a survey met: `ref_id` 0 is the ground or a thing without a reference."""

    ref_id: int
    name: str  # "" for walls, floors and most of what cannot be taken
    kind: str
    form_id: int  # the base form
    top: float  # of the part that was met, above the middle of the map
    pos: Vec3  # the middle of that part, not the origin of the thing
    ahead: float  # from the middle of the map
    right: float
    share: float  # how much of the map it covers, 0-1


@dataclass(frozen=True, slots=True)
class Survey:
    """A map seen from above. `heights[row][column]`: first row is the farthest ahead, first
    column the leftmost; above the middle; None is a hole deeper than the map looks."""

    center: Vec3
    yaw: float
    step: float
    heights: list[list[float | None]]
    marks: list[list[str]]  # "##" a wall, "::" behind it, or ""
    things: list[SpaceThing]

    def text(self) -> str:
        """The map to read: `.` level, a number the height, `##` a wall, `::` what is
        inside or behind it, `vv` a drop, `@` the middle."""
        middle = len(self.heights) // 2
        lines = []
        for r, (row, marks) in enumerate(zip(self.heights, self.marks, strict=True)):
            cells = [mark or _cell(h) for h, mark in zip(row, marks, strict=True)]
            if r == middle:
                cells[middle] = "@"
            lines.append("".join(cell.rjust(3) for cell in cells))
        for thing in self.things:
            across = f"{abs(thing.right):.0f} {'right' if thing.right >= 0 else 'left'}"
            along = f"{abs(thing.ahead):.0f} {'ahead' if thing.ahead >= 0 else 'behind'}"
            lines.append(
                f"{thing.name or thing.kind} 0x{thing.ref_id:X}: top {thing.top:.0f}, "
                f"{along}, {across}, {thing.share:.0%}"
            )
        return "\n".join(lines)


def _cell(height: float | None) -> str:
    if height is None or height < -99:
        return "vv"
    return "." if abs(height) < _FLAT else f"{height:.0f}"


def _cast(rays: list[tuple[Vec3, Vec3]], what: str) -> list[RayHit] | None:
    out: list[RayHit] = []
    for i in range(0, len(rays), _CHUNK):
        part = cast_rays(rays[i : i + _CHUNK], what)
        if part is None:
            return None
        out += part
    return out


class _Frame:
    """Ahead, right and up of a point that looks along `yaw`."""

    def __init__(self, origin: Vec3, yaw: float) -> None:
        self.origin, self.sin, self.cos = origin, math.sin(yaw), math.cos(yaw)

    def at(self, ahead: float, right: float, up: float) -> Vec3:
        o = self.origin
        return Vec3(
            o.x + ahead * self.sin + right * self.cos,
            o.y + ahead * self.cos - right * self.sin,
            o.z + up,
        )

    def of(self, p: Vec3) -> tuple[float, float, float]:
        dx, dy = p.x - self.origin.x, p.y - self.origin.y
        return (
            dx * self.sin + dy * self.cos,
            dx * self.cos - dy * self.sin,
            p.z - self.origin.z,
        )


def _label(ref_id: int) -> tuple[str, str, int]:
    """Name, kind and base form of a reference."""
    details = get_ref_details(ref_id) if ref_id else None
    if details is None:
        return "", "ground" if not ref_id else "thing", 0
    base = get_form_details(details.base_form_id)
    kind = base.form_type if base is not None else details.form_type
    return details.name, _KINDS.get(kind, "thing"), details.base_form_id


def _walls(
    n: int,
    width: int,
    edges: list[tuple[int, int]],
    sides: list[RayHit],
    heights: list[float | None],
    step: float,
) -> list[str]:
    """Marks of the places that nobody gets to from the middle, and of thin walls."""
    ways: list[list[int]] = [[] for _ in range(n)]
    shut = []
    for k, (a, b) in enumerate(edges):
        there, back = sides[k], sides[k + len(edges)]
        if there or back:
            near_a = there.distance < step / 2 if there else back.distance >= step / 2
            shut.append((a, b, a if near_a else b))
        else:
            ways[a].append(b)
            ways[b].append(a)
    seen = {n // 2}
    todo = [n // 2]
    while todo:
        for other in ways[todo.pop()]:
            if other not in seen:
                seen.add(other)
                todo.append(other)
    marks = [""] * n
    if len(seen) > 1:  # else the middle itself is in something
        for i, height in enumerate(heights):
            # The top of a table is not reached at the breast either, but it is told by its height.
            if i not in seen and (height is None or height < _BREAST - 5):
                marks[i] = "::"
    for a, b, holds in shut:
        inside = [i for i in (a, b) if marks[i]]
        if len(inside) == 1:
            marks[inside[0]] = "##"
        elif not inside and a in seen and b in seen:
            marks[holds] = "##"
    return marks


def survey(
    center: int | Sequence[float] | Vec3,
    radius: float = 160.0,
    *,
    step: float = 16.0,
    yaw: float = 0.0,
    up: float = 110.0,
    down: float = 200.0,
    limit: int = 12,
) -> Survey | None:
    """Feel a place with rays: heights, walls, drops and what stands there.

    `yaw` in radians is the way up on the map, 0 is north; give the one of a marker or a person
    to have their front on top. `up` is where the rays begin above the middle, so it must be below
    the ceiling, and what hangs higher is not seen. `limit` names the largest things. The shape is
    the one bodies collide with, which may be rougher than the one on the screen. None when the
    game did not answer.
    """
    place = _point(center)
    count = int(radius // step)
    if step <= 0 or not 1 <= count <= 40:
        raise ValueError("radius must be 1 to 40 steps")
    if place is None:
        return None
    frame = _Frame(Vec3(*place), yaw)
    spots = [
        (row * step, column * step)
        for row in range(count, -count - 1, -1)
        for column in range(-count, count + 1)
    ]
    n, width = len(spots), 2 * count + 1
    edges = [(i, i + 1) for i in range(n) if (i + 1) % width]
    edges += [(i, i + width) for i in range(n - width)]
    rays = [(frame.at(a, r, up), frame.at(a, r, -down)) for a, r in spots]
    breast = [frame.at(a, r, _BREAST) for a, r in spots]
    # Both ways: a ray that begins inside a thing does not feel it.
    rays += [(breast[a], breast[b]) for a, b in edges]
    rays += [(breast[b], breast[a]) for a, b in edges]
    hits = _cast(rays, "item")
    if hits is None:
        return None
    heights = [hit.pos.z - frame.origin.z if hit else None for hit in hits[:n]]
    marks = _walls(n, width, edges, hits[n:], heights, step)
    met: dict[int, list[Vec3]] = {}
    for hit in hits[:n]:
        if hit:
            met.setdefault(hit.ref_id, []).append(hit.pos)
    things = []
    for ref_id, points in sorted(met.items(), key=lambda item: -len(item[1]))[:limit]:
        spot = Vec3(
            sum(p.x for p in points) / len(points),
            sum(p.y for p in points) / len(points),
            max(p.z for p in points),
        )
        ahead, right, top = frame.of(spot)
        name, kind, form = _label(ref_id)
        things.append(
            SpaceThing(ref_id, name, kind, form, top, spot, ahead, right, len(points) / n)
        )
    return Survey(
        frame.origin,
        yaw,
        step,
        [heights[i : i + width] for i in range(0, n, width)],
        [marks[i : i + width] for i in range(0, n, width)],
        things,
    )


@dataclass(frozen=True, slots=True)
class Fault:
    """Why a body does not fit: which part of it, what is wrong, and what is in the way."""

    part: str  # "feet", "seat", "legs", "back", "chest", "head", "hands"
    why: str  # "blocked", "no support", "too low", "too high"
    amount: float  # blocked: how deep in; support: how far off the height is
    ref_id: int = 0
    name: str = ""

    def __str__(self) -> str:
        what = f" by {self.name or 'a thing'} 0x{self.ref_id:X}" if self.ref_id else ""
        return f"{self.part}: {self.why}{what} ({self.amount:.0f})"


@dataclass(frozen=True, slots=True)
class _Volume:
    """A part of the body: rays go through it from the front to the back."""

    part: str
    front: float
    back: float
    half: float
    ups: tuple[float, ...]


@dataclass(frozen=True, slots=True)
class _Support:
    """Where the body needs something under it, or behind it when `level` has no meaning."""

    part: str
    spots: tuple[tuple[float, float], ...]  # ahead, right
    low: float
    high: float


# Units of the game from the given point: 1 m is 70. A person is 128 high and about 40 wide.
_STAND = (
    (_Support("feet", ((0, -10), (0, 10)), -12, 12),),
    (
        _Volume("legs", 14, -14, 12, (20, 40)),
        _Volume("chest", 16, -16, 18, (65, 90)),
        _Volume("head", 12, -12, 8, (118,)),
    ),
)
_SIT = (  # from the middle of the seat
    (
        _Support("seat", ((6, -12), (6, 0), (6, 12), (-4, 0)), -8, 8),
        _Support("feet", ((36, -20), (36, 20)), -58, -8),
    ),
    (
        _Volume("legs", 40, 16, 16, (8,)),
        _Volume("chest", 24, -8, 10, (16, 38)),
        _Volume("head", 22, -8, 8, (62,)),
    ),
)
_LEAN_BACK = (  # on the floor, the wall is behind
    (_Support("feet", ((4, -10), (4, 10)), -12, 12),),
    (
        _Volume("legs", 24, -4, 12, (20, 40)),
        _Volume("chest", 26, -4, 16, (65, 90)),
        _Volume("head", 22, -4, 8, (112,)),
    ),
)
_LEAN_ON = (  # on the floor, the rail is ahead
    (_Support("feet", ((0, -10), (0, 10)), -12, 12),),
    (
        _Volume("legs", 8, -14, 12, (20,)),
        _Volume("chest", 14, -16, 16, (88,)),
        _Volume("head", 24, -12, 8, (112,)),
    ),
)
_POSES = {"stand": _STAND, "sit": _SIT, "lean_back": _LEAN_BACK, "lean_on": _LEAN_ON}


def body_fits(
    place: int | Sequence[float] | Vec3,
    yaw: float = 0.0,
    pose: str = "stand",
    *,
    ignore: Sequence[int] = (),
) -> list[Fault] | None:
    """What keeps a person from being in a place; an empty list: they fit.

    `yaw` in radians is where the person looks. Poses: "stand", "lean_back" (a wall behind) and
    "lean_on" (a rail or a counter ahead) from the floor under the person, "sit" from the middle
    of the surface of the seat. `ignore` are references that do not count, such as the person who
    is there now. The body is the one of a grown human; the player never counts. None when the
    game did not answer.
    """
    supports, volumes = _POSES[pose]
    found = _point(place)
    if found is None:
        return None
    frame = _Frame(Vec3(*found), yaw)
    under = [(s, a, r) for s in supports for a, r in s.spots]
    rays = [(frame.at(a, r, max(s.high, 0) + 14), frame.at(a, r, s.low - 200)) for s, a, r in under]
    through = [(v, up, r) for v in volumes for up in v.ups for r in (-v.half, 0.0, v.half)]
    rays += [(frame.at(v.front, r, up), frame.at(v.back, r, up)) for v, up, r in through]
    hold: list[tuple[str, tuple[int, ...]]] = []
    if pose == "lean_back":
        for up in (50.0, 80.0):
            for r in (-10.0, 10.0):
                hold.append(("back", (len(rays),)))
                rays.append((frame.at(10, r, up), frame.at(-34, r, up)))
    if pose == "lean_on":  # a rail is thin: one of the rays down must find it
        for r in (-14.0, 14.0):
            hold.append(("hands", tuple(range(len(rays), len(rays) + 7))))
            rays += [(frame.at(a, r, 84), frame.at(a, r, 32)) for a in range(12, 48, 5)]
    hits = _cast(rays, "item")
    if hits is None:
        return None
    worst: dict[tuple[str, str], tuple[float, int]] = {}

    def note(part: str, why: str, amount: float, ref_id: int = 0) -> None:
        if (part, why) not in worst or abs(amount) > abs(worst[part, why][0]):
            worst[part, why] = (amount, ref_id)

    for (support, _, _), hit in zip(under, hits, strict=False):
        level = hit.pos.z - frame.origin.z
        if not hit:
            note(support.part, "no support", support.low - 200)
        elif level < support.low:
            note(support.part, "too low", level - support.low)
        elif level > support.high:
            note(support.part, "too high", level - support.high, hit.ref_id)
    for (volume, _, _), hit in zip(through, hits[len(under) :], strict=False):
        if hit and hit.ref_id not in ignore:
            note(volume.part, "blocked", volume.front - volume.back - hit.distance, hit.ref_id)
    for part, numbers in hold:
        if not any(hits[i] for i in numbers):
            note(part, "no support", 0.0)
    return [
        Fault(part, why, amount, ref_id, _label(ref_id)[0] if ref_id else "")
        for (part, why), (amount, ref_id) in worst.items()
    ]
