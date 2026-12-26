"""Holding the view, rays and marks."""

from __future__ import annotations

import asyncio

import pytest

import spf
from spf import player
from spf._backend import get_backend
from spf.types import Vec3


@pytest.fixture
def mock_backend():
    return get_backend()


def test_focus_returns_to_what_was_held(mock_backend):
    assert player.keep_looking(0x501)
    with player.focus(0x502) as held:
        assert held
        assert player.looking_at() == 0x502
    assert player.looking_at() == 0x501
    player.stop_looking()
    with player.focus(0x502):
        pass
    assert player.looking_at() == 0


def test_keep_looking_at_nobody(mock_backend):
    assert not player.keep_looking("nobody here")
    assert not player.keep_looking(0)


def test_rays(mock_backend):
    free = spf.cast_ray((0, 0, 0), Vec3(100, 0, 0))
    assert free is not None and not free
    assert free.pos.x == 100
    mock_backend.ray_hit = {"hit": True, "distance": 40.0, "ref_id": 0x700, "layer": 1}
    hits = spf.cast_rays([((0, 0, 0), (1, 0, 0)), ((0, 0, 0), (0, 1, 0))], "body")
    assert hits is not None and len(hits) == 2 and all(hits)
    assert hits[0].ref_id == 0x700
    with pytest.raises(KeyError):
        spf.cast_ray((0, 0, 0), (1, 0, 0), "nonsense")


def test_marks_only_seen_and_numbered(mock_backend, monkeypatch):
    from spf import _player_view

    def ref(form_id, name):
        return type(
            "R",
            (),
            dict(form_id=form_id, name=name, is_disabled=False, is_actor=True, base_form_type=43),
        )()

    people = [ref(0x501, "A"), ref(0x502, "B"), ref(0x503, "C"), ref(0x14, "me")]
    monkeypatch.setattr(
        _player_view,
        "get_references_in_range",
        lambda *a, actors_only=False, **k: people if actors_only else [],
    )
    base = {"x": 0.5, "y": 0.5, "on_screen": True, "visible": True, "behind": 0, "pos": {}}
    mock_backend.marks = [
        {**base, "ref_id": 0x501, "distance": 300.0},
        {**base, "ref_id": 0x502, "distance": 100.0},
        {**base, "ref_id": 0x503, "distance": 50.0, "visible": False, "behind": 0x700},
    ]
    assert [(m.number, m.name) for m in player.marks()] == [(1, "B"), (2, "A")]
    assert [m.name for m in player.marks(hidden=True)] == ["C", "B", "A"]
    assert "hidden" in str(player.marks(hidden=True)[0])


def test_until(monkeypatch):
    from spf import _player_view

    async def wait(seconds):
        return None

    monkeypatch.setattr(_player_view, "_wait", wait)
    values = iter([0, 0, 7])
    assert asyncio.run(player.until(lambda: next(values))) == 7
    assert asyncio.run(player.until(lambda: 0, timeout=0.0)) == 0


def test_free_spots_have_room(mock_backend):
    mock_backend.navmesh = [0, 0, 0, 30, 0, 0, 0, 30, 0, 300, 0, 0, 330, 0, 0, 300, 30, 0]
    near = Vec3(0, 0, 0)
    spots = player.free_spots(near, 5)
    assert [round(p.x) for p in spots] == [10, 310]
    assert [round(p.x) for p in player.free_spots(near, 5, apart=500)] == [10]
    mock_backend.ray_hit = {"hit": True, "distance": 40.0, "ref_id": 0x700, "layer": 1}
    assert player.free_spots(near) == []
    mock_backend.ray_hit = {}
    mock_backend.nav_path = {"reachable": False, "note": "", "points": []}
    assert player.free_spots(near) == []
