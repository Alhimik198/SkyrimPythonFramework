"""`player.strike`: where to stand, what to aim at and how the end is told."""

from __future__ import annotations

import asyncio
import math
from types import SimpleNamespace

import pytest

from spf import _player_strike as mod
from spf import player
from spf.types import Vec3

BARREL, WALL = 0x700, 0x701


@pytest.fixture
def room(isolated_spf_runtime, monkeypatch):
    """A barrel of 30 units around (0, 0), on a floor at 0. A wall covers it from the south."""
    own = SimpleNamespace(
        log=[], broken=False, swings=True, walk=player.Walk("arrived"), pos=Vec3(300.0, 0.0, 0.0)
    )
    own.first = False
    own.thing = SimpleNamespace(valid=True, is_disabled=False, pos=Vec3(0.0, 0.0, 40.0))

    def rays(ways, what):
        out = []
        for a, b in ways:
            a, b = (tuple(p) if not isinstance(p, Vec3) else (p.x, p.y, p.z) for p in (a, b))
            if what == "body":
                out.append(SimpleNamespace(pos=Vec3(a[0], a[1], 0.0), ref_id=0))
                continue
            far = math.hypot(a[0], a[1])
            ref = WALL if a[1] < -40.0 else BARREL
            pos = Vec3(a[0] / far * 30.0, a[1] / far * 30.0, b[2])
            out.append(SimpleNamespace(pos=pos, ref_id=ref))
        return out

    async def go(place, **_):
        own.log.append("go")
        if own.walk:
            own.pos = place
        return own.walk

    async def attack(aim, *, power):
        own.log.append(("swing", power))
        own.thing.is_disabled = own.broken
        return own.swings

    async def nothing(*_):
        return True

    monkeypatch.setattr(mod, "cast_rays", rays)
    monkeypatch.setattr(mod, "body_fits", lambda *_a, **_k: [])
    monkeypatch.setattr(mod, "get_ref_details", lambda _i: own.thing)
    monkeypatch.setattr(mod, "get_player", lambda: SimpleNamespace(pos=own.pos))
    monkeypatch.setattr(mod, "get_camera", lambda: SimpleNamespace(first_person=False))
    monkeypatch.setattr(mod, "set_first_person", lambda on: own.log.append(("first", on)))
    for name, does in (("go", go), ("attack", attack), ("look_at", nothing), ("_wait", nothing)):
        monkeypatch.setattr(mod, name, does)
    return own


def do(**more):
    return asyncio.run(player.strike(BARREL, **more))


def test_comes_from_the_nearest_open_side_and_breaks_it(room):
    room.broken = True
    blow = do(times=3)
    assert blow and blow.broken and blow.at is not None and blow.at.x == pytest.approx(30.0)
    assert room.pos.x == pytest.approx(85.0) and room.pos.z == 0.0
    # broken by the first swing: no second one; the view is put back
    assert room.log == ["go", ("first", True), ("swing", False), ("first", False)]


def test_never_strikes_through_what_covers_the_thing(room):
    room.pos = Vec3(0.0, -300.0, 0.0)
    do()
    assert room.pos.y > -41.0


def test_a_swing_without_a_blow_is_not_a_success(room):
    blow = do(times=2)
    assert not blow and blow.reason == "no blow seen"
    assert room.log.count(("swing", False)) == 2
    room.swings = False
    assert do().reason == "no swing"


def test_reasons(room, monkeypatch):
    assert do(weapon=0x12EB7).reason == "no weapon"
    room.walk = player.Walk("player")
    assert do().reason == "player"
    room.walk = player.Walk("stuck")
    assert do().reason == "no way" and room.log.count("go") == 7  # it tried six sides
    monkeypatch.setattr(mod, "body_fits", lambda *_a, **_k: [SimpleNamespace(why="blocked")])
    assert do().reason == "no place"
    room.thing.is_disabled = True
    assert do().reason == "gone"
