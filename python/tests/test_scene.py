"""`take_scene` and `post_sentry`: differences in words, and alarms about what looks broken."""

from __future__ import annotations

from types import SimpleNamespace

import pytest

import spf
from spf import scene, sentry
from spf.scene import Scene, SceneThing
from spf.types import Vec3

O = Vec3(0.0, 0.0, 0.0)  # noqa: E741


def thing(form_id, name="Barrel", pos=O, **more):
    data = {"base_form_id": 1, "angle": O, "is_actor": False, **more}
    return SceneThing(form_id=form_id, name=name, pos=pos, **data)


def place(*things, radius=1000.0, center=O):
    reach = dict.fromkeys(scene._GROUPS, radius)
    return Scene(0x14, center, radius, reach, {t.form_id: t for t in things})


@pytest.fixture
def fates(monkeypatch):
    told: dict = {}
    monkeypatch.setattr(scene, "read_many", lambda asked: [told.get(i) for _op, i in asked])
    return told


def test_nothing_changed(fates):
    now = place(thing(1))
    assert not now.changes(now) and str(now.changes(now)) == "nothing changed"


def test_a_broken_barrel(fates):
    fates[2] = SimpleNamespace(valid=True, is_disabled=True, pos=O)
    planks = [thing(10 + n, "Plank") for n in range(6)]
    found = place(thing(1), thing(2)).changes(place(*planks))
    assert "gone: Barrel 0x1 at (0, 0, 0), deleted" in str(found)
    assert "gone: Barrel 0x2 at (0, 0, 0), disabled" in str(found)
    assert "new: 6 x Plank 0xA" in str(found) and len(found.of("new")[0].form_ids) == 6


def test_the_edge_of_the_scene_is_no_news(fates):
    far = thing(1, pos=Vec3(980.0, 0.0, 0.0))
    assert not place(far).changes(place()) and not place().changes(place(far))
    # Many things: the later scene reaches less far, and says nothing of what is beyond
    assert not place(thing(2, pos=Vec3(500.0, 0.0, 0.0))).changes(place(radius=300.0))


def test_moved_turned_and_people(fates):
    was = place(
        thing(1),
        thing(2, "Door"),
        thing(3, "Hulda", is_actor=True, health=50.0),
        thing(4, "Bandit", is_actor=True, health=50.0),
    )
    now = place(
        thing(1, pos=Vec3(30.0, 0.0, -40.0)),
        thing(2, "Door", angle=Vec3(0.0, 0.0, 1.57)),
        thing(3, "Hulda", is_actor=True, health=50.0, pose=3),
        thing(4, "Bandit", is_actor=True, health=0.0, is_dead=True),
    )
    assert str(was.changes(now)).splitlines() == [
        "Barrel 0x1 moved 50, 40 down to (30, 0, -40)",
        "Door 0x2 turned by 90 degrees",
        "Hulda 0x3 stands -> sits",
        "Bandit 0x4 died",
    ]


def test_takes_a_scene_from_the_game(isolated_spf_runtime):
    game = isolated_spf_runtime
    base = {"distance": 50.0, "pos": {"x": 1.0, "y": 2.0, "z": 3.0}}
    game.nearby_refs = [
        {**base, "form_id": 1, "name": "Barrel", "base_form_type": 28},
        {**base, "form_id": 2, "name": "XMarker", "base_form_type": 34},
        {**base, "form_id": 3, "name": "Hulda", "is_actor": True, "base_form_type": 43},
    ]
    game.actors[3] = {"form_id": 3, "name": "Hulda", "health": 30.0, "max_health": 50.0}
    game.ref_details[0x14] = {"valid": True, "form_id": 0x14, "pos": {"x": 0, "y": 0, "z": 0}}
    before = spf.take_scene(0x14, 700)
    assert before is not None and before.reach["walls"] == 700.0
    assert {i: t.group for i, t in before.things.items()} == {1: "things", 3: "people"}
    assert before.things[3].health == 30.0
    game.nearby_refs.pop(0)
    assert "gone: Barrel" in str(before.changes())


def test_the_thing_in_the_middle_belongs_to_the_scene(isolated_spf_runtime):
    game = isolated_spf_runtime
    at = {"valid": True, "form_id": 9, "name": "Barrel", "pos": {"x": 0, "y": 0, "z": 0}}
    game.ref_details[9] = dict(at)
    game.ref_details[0x14] = {**at, "form_id": 0x14, "name": "You"}
    game.nearby_refs = [{"form_id": 0x14, "name": "You", "is_actor": True, "distance": 60.0}]
    before = spf.take_scene(9, 300)
    assert before is not None and set(before.things) == {9}
    game.ref_details[9]["is_disabled"] = True
    assert str(before.changes()) == "gone: Barrel 0x9 at (0, 0, 0), disabled"
    del game.ref_details[9]
    assert str(before.changes()) == "gone: Barrel 0x9 at (0, 0, 0), deleted"


# -- Sentries --------------------------------------------------------------------------------


@pytest.fixture
def post(isolated_spf_runtime, monkeypatch):
    own = SimpleNamespace(now=100.0, clips=[], floor=True, watch=None)
    monkeypatch.setattr(sentry.time, "monotonic", lambda: own.now)
    monkeypatch.setattr(sentry, "get_active_clips", lambda _i: own.clips)
    monkeypatch.setattr(sentry, "cast_ray", lambda *_a: own.ray())
    own.ray = lambda: [1] if own.floor else []
    isolated_spf_runtime.actors[7] = {"form_id": 7, "name": "Hulda", "health": 9.0}
    own.watch = spf.post_sentry()
    yield own
    own.watch.stop()


def look(own, z=0.0, x=0.0, step=0.5):
    own.now += step
    ref = SimpleNamespace(form_id=7, name="Hulda", pos=Vec3(x, 0.0, z))
    own.watch._look([ref])
    return [a.kind for a in own.watch.read()]


def clip(name, time):
    return SimpleNamespace(animation=name, time=time, finished=False)


def test_a_fall_is_told_once_and_a_teleport_never(post):
    post.clips = [clip("fall.hkx", 0.0)]
    look(post)
    assert look(post, z=-800.0) == ["falls"]
    assert look(post, z=-1600.0) == []
    post.now += 40.0
    look(post, x=0.0, z=0.0)
    assert look(post, x=5000.0, z=-900.0) == []


def test_frozen_and_walking_on_the_spot(post):
    kinds = [k for _ in range(16) for k in look(post)]
    assert kinds == ["frozen"]
    kinds = []
    for n in range(16):
        post.clips = [clip("MT_WalkForward.hkx", n * 0.1)]
        kinds += look(post)
    assert kinds == ["walks on the spot"]
    for n in range(16):
        post.clips = [clip("MT_WalkForward.hkx", n * 0.1)]
        assert look(post, x=n * 30.0) == []


def test_no_floor(post):
    post.floor = False
    assert look(post) == [] and look(post) == ["no floor"]
