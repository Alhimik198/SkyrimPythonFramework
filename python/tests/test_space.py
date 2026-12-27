"""The map made of rays and the body in it, in a small world of boxes."""

from __future__ import annotations

import math

import pytest

import spf
from spf import space
from spf.observe import RayHit
from spf.types import Vec3

FLOOR = (-900, -900, -40, 900, 900, 0, 0)


def _meet(a: Vec3, b: Vec3, boxes):
    """The first box on the way from `a` to `b`, by slabs."""
    best = None
    for *box, ref in boxes:
        enter, leave = 0.0, 1.0
        for i, axis in enumerate("xyz"):
            p, d = getattr(a, axis), getattr(b, axis) - getattr(a, axis)
            low, high = box[i], box[i + 3]
            if abs(d) < 1e-9:
                if not low <= p <= high:
                    break
                continue
            t0, t1 = sorted(((low - p) / d, (high - p) / d))
            enter, leave = max(enter, t0), min(leave, t1)
            if enter > leave:
                break
        else:
            if enter > 0 and (best is None or enter < best[0]):
                best = (enter, ref)
    return best


@pytest.fixture
def world(monkeypatch):
    boxes = [FLOOR]

    def cast(rays, what):
        out = []
        for a, b in rays:
            met = _meet(a, b, boxes)
            t = met[0] if met else 1.0
            pos = Vec3(*(getattr(a, k) + (getattr(b, k) - getattr(a, k)) * t for k in "xyz"))
            far = math.dist((a.x, a.y, a.z), (pos.x, pos.y, pos.z))
            out.append(RayHit(bool(met), pos, Vec3(0, 0, 1), far, met[1] if met else 0, 1))
        return out

    monkeypatch.setattr(space, "cast_rays", cast)
    return boxes


def _parts(faults):
    return {fault.part for fault in faults}


def test_map_shows_a_chest_a_wall_and_a_drop(world):
    world[:] = [(-900, -900, -40, 60, 900, 0, 0)]  # the floor ends on the right
    world.append((-24, 20, 0, 24, 60, 34, 0x10))  # ahead
    world.append((-100, -100, 0, -40, 100, 200, 0x20))  # on the left
    found = spf.survey((0, 0, 0), 64, step=16)
    rows = found.text().splitlines()[:9]
    assert rows[4].split() == ["::", "##", ".", ".", "@", ".", ".", ".", "vv"]
    assert "34" in rows[2] and "34" not in rows[6]
    chest = next(t for t in found.things if t.ref_id == 0x10)
    assert chest.top == pytest.approx(34) and chest.ahead > 20 and abs(chest.right) < 1


def test_map_shows_a_thin_wall_between_two_places(world):
    world.append((20, -200, 0, 22, 30, 200, 0x10))
    rows = [row.split() for row in spf.survey((0, 0, 0), 64).text().splitlines()[:9]]
    assert rows[4] == [".", ".", ".", ".", "@", "##", ".", ".", "."]
    assert rows[0] == ["."] * 9  # and the way around it


def test_map_turns_with_the_yaw(world):
    world.append((40, -10, 0, 60, 10, 30, 0x10))  # to the east
    ahead = spf.survey((0, 0, 0), 64, yaw=math.pi / 2)
    assert next(t for t in ahead.things if t.ref_id == 0x10).ahead > 30
    north = spf.survey((0, 0, 0), 64)
    assert next(t for t in north.things if t.ref_id == 0x10).right > 30


def test_no_answer_and_nonsense(world, monkeypatch):
    with pytest.raises(ValueError, match="radius"):
        spf.survey((0, 0, 0), 10_000)
    monkeypatch.setattr(space, "cast_rays", lambda rays, what: None)
    assert spf.survey((0, 0, 0)) is None and spf.body_fits((0, 0, 0)) is None
    with pytest.raises(KeyError):
        spf.body_fits((0, 0, 0), pose="fly")


def test_standing(world):
    assert spf.body_fits((0, 0, 0)) == []
    world.append((-30, -5, 60, 30, 5, 80, 0x10))  # a beam at the chest
    (fault,) = spf.body_fits((0, 0, 0))
    assert fault.part == "chest" and fault.ref_id == 0x10 and "blocked" in str(fault)
    assert spf.body_fits((0, 0, 0), ignore=[0x10]) == []


def test_sitting_on_a_chest(world):
    world.append((-24, -20, 0, 24, 12, 34, 0x10))
    assert spf.body_fits((0, 0, 34), 0, "sit") == []
    world.append((-10, -20, 34, 10, 5, 200, 0x20))  # a post on it, as on the plinths in Solitude
    assert {"chest", "head"} <= _parts(spf.body_fits((0, 0, 34), 0, "sit"))


def test_sitting_over_a_drop(world):
    """The side of a steep stair in The Bannered Mare: nothing under the right foot."""
    world[:] = [(-900, -900, -40, 10, 900, 0, 0), (-24, -20, 0, 10, 12, 34, 0x10)]
    assert _parts(spf.body_fits((0, 0, 34), 0, "sit")) == {"feet", "seat"}


def test_leaning(world):
    world.append((-100, -60, 0, 100, -20, 200, 0x10))
    assert spf.body_fits((0, 0, 0), 0, "lean_back") == []
    assert _parts(spf.body_fits((0, 0, 0), math.pi, "lean_back")) >= {"back"}
    world.append((-100, 30, 50, 100, 36, 56, 0x20))  # a thin rail
    assert spf.body_fits((0, 0, 0), 0, "lean_on") == []
    world.pop()
    assert _parts(spf.body_fits((0, 0, 0), 0, "lean_on")) == {"hands"}
