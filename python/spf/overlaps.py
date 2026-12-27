"""Things that are in each other: a cup in a table, a shelf in a wall, a wall in somebody's back."""

from __future__ import annotations

from collections.abc import Iterable, Sequence
from dataclasses import dataclass

from spf._backend import get_backend
from spf.observe import _point
from spf.space import _Frame, _label
from spf.types import Vec3

__all__ = [
    "Overlap",
    "body_overlaps",
    "find_overlaps",
    "highlight",
    "highlight_off",
    "overlaps_near",
    "show_overlaps",
]

COLORS: dict[str, tuple[float, float, float]] = {
    "red": (1.0, 0.1, 0.1),
    "orange": (1.0, 0.5, 0.1),
    "yellow": (1.0, 0.9, 0.2),
    "green": (0.2, 1.0, 0.3),
    "cyan": (0.2, 0.9, 1.0),
    "blue": (0.2, 0.4, 1.0),
    "purple": (0.7, 0.35, 1.0),
    "white": (1.0, 1.0, 1.0),
}


@dataclass(frozen=True, slots=True)
class Overlap:
    """Two things in each other, by the shapes they collide with."""

    one: int  # what was asked about; 0 for a body that is not there
    part: str  # of that body: "legs", "chest", "head", else ""
    two: int
    name: str  # of `two`, "" for walls and most of what cannot be taken
    kind: str
    depth: float  # the shortest way to pull them apart, in units (70 = 1 m)
    share: float  # of the thinnest side of the smaller one, 0-1
    pos: Vec3  # where it is deepest
    low: Vec3  # the box around all places where they meet
    high: Vec3
    twins: bool  # two of the same kind in the same place

    def __str__(self) -> str:
        what = f"{self.name or self.kind} 0x{self.two:X}"
        who = self.part or f"0x{self.one:X}"
        twins = ", the same thing twice" if self.twins else ""
        return f"{who}: {self.depth:.0f} deep in {what} ({self.share:.0%}){twins}"


def _ask(
    ref: int,
    center: Sequence[float],
    radius: float,
    capsules: list[list[float]],
    ignore: list[int],
    min_depth: float,
    parts: Sequence[str] = (),
) -> list[Overlap] | None:
    raw = get_backend().find_overlaps(
        ref, list(center), float(radius), capsules, ignore, float(min_depth)
    )
    if raw is None:
        return None
    out: list[Overlap] = []
    seen: dict[tuple[str, int], int] = {}
    labels: dict[int, tuple[str, str, int]] = {}
    for f in raw["found"]:  # the deepest first
        part = parts[f["part"]] if f["part"] >= 0 else ""
        if part and seen.setdefault((part, f["two"]), len(out)) != len(out):
            continue  # the other leg in the same thing
        if f["two"] not in labels:
            labels[f["two"]] = _label(f["two"])
        name, kind, _ = labels[f["two"]]
        pos, low, high = (Vec3.from_dict(f[key]) for key in ("pos", "low", "high"))
        out.append(
            Overlap(
                f["one"], part, f["two"], name, kind, f["depth"], f["share"], pos, low, high,
                f["twins"],
            )
        )  # fmt: skip
    return out


def find_overlaps(ref_id: int, min_depth: float = 2.0) -> list[Overlap] | None:
    """What a thing is in, the deepest first. Exact shapes, not rays, so nothing thin slips through.

    A thing that stands on another touches it by a unit or so: `min_depth` leaves that out. Not
    seen: the ground outdoors, water, people, what has no collision (cloth, leaves, glow), and a
    thing that is wholly inside a hollow one without touching it. None when it is not loaded, has
    no shape, or the game did not answer.
    """
    return _ask(int(ref_id), (0, 0, 0), 0.0, [], [], min_depth)


def overlaps_near(
    place: int | Sequence[float] | Vec3,
    radius: float = 300.0,
    *,
    min_depth: float = 7.0,
    min_share: float = 0.34,
) -> list[Overlap] | None:
    """Which things around a place are in each other so much that somebody put them there wrongly.

    `min_share` is how much of the thinnest side of the smaller one is inside. Walls go into floors
    everywhere, so of two parts of a building only twins are told: the same one twice in one place.
    A bottle on a table may be 5 or 6 deep, because shapes are rounded: hence `min_depth`.
    """
    center = _point(place)
    if center is None:
        return None
    found = _ask(0, center, radius, [], [], min_depth)
    if found is None:
        return None
    return [f for f in found if f.twins or f.share >= min_share]


# A grown human as capsules: part, from (ahead, right, up), to, radius. Units: 70 is 1 m. A little
# slimmer than a person, because clothes and flesh give way.
_Limb = tuple[str, tuple[float, float, float], tuple[float, float, float], float]


def _upright(ahead: float, back: float) -> tuple[_Limb, ...]:
    return (
        ("legs", (ahead, -9, 22), (ahead, -9, 58), 8),
        ("legs", (ahead, 9, 22), (ahead, 9, 58), 8),
        ("chest", (back, -5, 74), (back, -5, 96), 12),
        ("chest", (back, 5, 74), (back, 5, 96), 12),
        ("head", (back, 0, 112), (back, 0, 118), 8),
    )


_BODIES: dict[str, tuple[_Limb, ...]] = {
    "stand": _upright(0, 0),
    "lean_back": _upright(6, 9),
    "lean_on": _upright(-6, 0),
    "sit": (
        ("legs", (10, -9, 10), (30, -9, 10), 6),
        ("legs", (10, 9, 10), (30, 9, 10), 6),
        ("legs", (34, -9, 4), (34, -9, -14), 5),
        ("legs", (34, 9, 4), (34, 9, -14), 5),
        ("chest", (4, -5, 20), (4, -5, 42), 11),
        ("chest", (4, 5, 20), (4, 5, 42), 11),
        ("head", (6, 0, 58), (6, 0, 64), 8),
    ),
}


def body_overlaps(
    place: int | Sequence[float] | Vec3,
    yaw: float = 0.0,
    pose: str = "stand",
    *,
    min_depth: float = 2.0,
    ignore: Iterable[int] = (),
) -> list[Overlap] | None:
    """What would be in the body of a person at a place, and how deep; poses as in `body_fits`.

    `body_fits` also tells whether there is something under the feet and the seat, but feels with
    single rays; this one meets every thin thing and tells how deep it goes, but not the ground
    outdoors and not support. An empty list: nothing is in the way.
    """
    limbs = _BODIES[pose]
    found = _point(place)
    if found is None:
        return None
    frame = _Frame(Vec3(*found), yaw)
    capsules = []
    for _, start, end, radius in limbs:
        a, b = frame.at(*start), frame.at(*end)
        capsules.append([a.x, a.y, a.z, b.x, b.y, b.z, float(radius)])
    ignored = [int(ref) for ref in ignore]
    return _ask(0, found, 0.0, capsules, ignored, min_depth, [limb[0] for limb in limbs])


def _color(color: str | Sequence[float]) -> list[float]:
    return list(COLORS[color] if isinstance(color, str) else map(float, color))


def highlight(
    refs: int | Iterable[int], color: str | Sequence[float] = "yellow", seconds: float = 10.0
) -> bool:
    """Paint things in a colour for some time (ten minutes at most); it goes out by itself.

    `color` is a name of `spf.overlaps.COLORS` or three numbers 0-1. Things behind a wall stay
    hidden. What the game makes glow already keeps its own glow. False when none is loaded.
    """
    ids = [refs] if isinstance(refs, int) else list(refs)
    return bool(get_backend().highlight([int(i) for i in ids if i], _color(color), float(seconds)))


def highlight_off() -> None:
    """Put out all colours and frames now, also those of other scripts."""
    get_backend().highlight_clear()


def show_overlaps(found: Iterable[Overlap], seconds: float = 15.0) -> None:
    """Show overlaps on the screen: the things in yellow and blue, and where they meet a red frame
    with the depth. The frames are seen through walls and are on pictures and films too."""
    found = list(found)
    highlight({f.two for f in found}, "blue", seconds)
    highlight({f.one for f in found if f.one}, "yellow", seconds)
    for f in found:
        low, high = f.low, f.high
        if f.depth <= 0:  # twins without a shape in common
            continue
        # A single contact is a point: make it large enough to be seen.
        frame = [
            [min(a, p - 3), max(b, p + 3)]
            for a, b, p in zip(
                (low.x, low.y, low.z), (high.x, high.y, high.z), (f.pos.x, f.pos.y, f.pos.z),
                strict=True,
            )
        ]  # fmt: skip
        get_backend().highlight_frame(
            [side[0] for side in frame],
            [side[1] for side in frame],
            f"{f.part + ' ' if f.part else ''}{f.depth:.0f}",
            _color("red"),
            float(seconds),
        )
