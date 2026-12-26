"""What the assistant and spf.player notice: film, alarms, sounds, touch."""

from __future__ import annotations

import time
from types import SimpleNamespace

import pytest
from test_agent import caller, link, run  # noqa: F401 - fixtures

import spf
from spf import _agent_senses, _agent_tools, _player_senses, _player_watch, player
from spf._backend import get_backend
from spf.events import bus
from spf.observe import RayHit
from spf.types import EventContext, Vec3

WOLF, HULDA = 0x501, 0x502


def happen(name: str, /, **payload) -> None:
    bus.dispatch(EventContext.from_dict({"name": name, "source": "native", "payload": payload}))


@pytest.fixture
def world():
    mock = get_backend()
    mock.player = {"form_id": 0x14, "name": "P", "pos": {"x": 0, "y": 0, "z": 0}}
    for ref, name in ((WOLF, "Wolf"), (HULDA, "Hulda")):
        mock.ref_details[ref] = {"valid": True, "form_id": ref, "name": name, "is_actor": True}
    return mock


# -- Film ------------------------------------------------------------------------------------


def film_requests(mock) -> list[tuple]:
    return [args for name, args in mock.mutations if name == "request_film"]


def answer_film(mock, ok: bool = True) -> None:
    name = film_requests(mock)[-1][0]
    happen("screenshot_saved", name=name, ok=ok, path="C:/f.jpg", times=[-1.0, 0.0])


def test_film_looks_back_and_ahead(isolated_spf_runtime) -> None:
    back = spf.spawn_task(spf.take_film("one", 4))
    ahead = spf.spawn_task(spf.take_film("two", 3, 9, ahead=True, zoom=2))
    asked = film_requests(isolated_spf_runtime)
    assert asked == [("one", 4.0, 6, False, 1.0), ("two", 3.0, 9, True, 2.0)]
    happen("screenshot_saved", name="two", ok=True, path="C:/two.jpg")
    happen("screenshot_saved", name="one", ok=False, path="")
    assert back.result is None and str(ahead.result).endswith("two.jpg")


def test_film_for_the_assistant(link, caller, world):  # noqa: F811
    call = caller.send("spf_film")
    run(until=lambda: film_requests(world))
    assert ("keep_film", (180.0,)) in world.mutations  # it runs from the first call on
    answer_film(world)
    seen = caller.answer(call)
    assert seen["image"].endswith("f.jpg") and "before the call: -1.0, 0.0" in seen["text"]

    call = caller.send("spf_film", ahead=True, seconds=99, frames=50, zoom=3)
    run(until=lambda: len(film_requests(world)) == 2)
    assert film_requests(world)[-1][1:] == (30.0, 12, True, 3.0)
    answer_film(world, ok=False)
    assert not caller.answer(call)["ok"]
    _agent_tools.forget()
    assert world.mutations[-1] != ("keep_film", (180.0,))
    assert ("keep_film", (0.0,)) in world.mutations


# -- Alarms ----------------------------------------------------------------------------------


@pytest.mark.parametrize("tool", ["spf_go", "spf_wait"])
def test_an_attack_ends_a_walk(link, caller, world, monkeypatch, tool):  # noqa: F811
    async def walk(link, args):
        await spf.sleep(60.0, pause_in_menus=False)

    monkeypatch.setitem(_agent_tools.ACTIONS, "spf_go", walk)
    caller("spf_wait", seconds=0)
    call = caller.send(tool, target="a", seconds=30)
    run(until=lambda: link.jobs)
    happen("actor_hit", cause_id=HULDA, target_id=WOLF)  # not our quarrel
    run(0.1)
    assert link.jobs
    happen("actor_hit", cause_id=WOLF, target_id=0x14)
    told = caller.answer(call)
    assert not told["ok"] and "Wolf hit you" in told["text"] and "heedless" in told["text"]
    after = caller("spf_wait", seconds=0)["text"]
    assert after.startswith("ATTENTION: Wolf hit you")
    assert "ATTENTION" not in caller("spf_wait", seconds=0)["text"]  # told once


def test_heedless_goes_on(link, caller, world):  # noqa: F811
    caller("spf_wait", seconds=0)
    caller.send("spf_wait", seconds=30, heedless=True)
    run(until=lambda: link.jobs)
    happen("actor_hit", cause_id=WOLF, target_id=0x14)
    run(0.1)
    assert link.jobs


def test_a_blow_counts_when_it_is_meant_for_the_player(world, monkeypatch):
    aims = {WOLF: 0x14, HULDA: WOLF}
    asked: list[int] = []

    def mind(actor):
        asked.append(actor)
        return SimpleNamespace(combat_target_id=aims[actor])

    monkeypatch.setattr(_player_watch, "get_npc_ai_state", mind)
    began = time.monotonic()
    with player.watch() as news:
        for who in (WOLF, HULDA, WOLF):
            at = {"actor_id": who, "action_name": "weapon_swing", "actor_is_player": False}
            happen("actor_action", **at)
        happen("actor_action", actor_id=WOLF, action_name="begin_draw", actor_is_player=False)
        assert [(n.text, n.urgent) for n in news.read()] == [("Wolf strikes at you", True)]
        assert asked == [WOLF, HULDA]  # not once for every blow
        alarm = news.alarm(began)
        assert alarm is not None and alarm.form_id == WOLF
        assert news.alarm(time.monotonic()) is None


def test_things_that_go_and_come(world, monkeypatch):
    def thing(ref, name, x):
        return SimpleNamespace(form_id=ref, name=name, is_disabled=False, pos=Vec3(x, 0, 0))

    near = [thing(1, "Ale", 50), thing(2, "Bread", 60), thing(3, "Far cheese", 590)]
    monkeypatch.setattr(_player_watch, "get_references_in_range", lambda *a, **k: near)
    with player.watch() as news:
        news._look_at_things()
        near = [thing(1, "Ale", 50), thing(4, "Ring", 70)]
        news._look_at_things()
        assert [n.text for n in news.read()] == ["Bread is gone here", "Ring is new here"]
        world.player["pos"]["x"] = 5000.0  # another place: everything is new there, no news
        near = [thing(9, "Helmet", 5000)]
        news._look_at_things()
        assert news.read() == []


# -- Sounds and touch ------------------------------------------------------------------------


def test_listen_tells_who_and_where(world, monkeypatch):
    people = [
        SimpleNamespace(form_id=WOLF, name="Wolf", pos=Vec3(500, 0, 0)),
        SimpleNamespace(form_id=HULDA, name="Hulda", pos=Vec3(0, -300, 0)),
    ]
    monkeypatch.setattr(_player_senses, "get_references_in_range", lambda *a, **k: people)
    world.ui_state["subtitles"] = [(HULDA, "Welcome.")]

    def sound(x, y, category="", playing=False, z=0.0):
        at = {"x": x, "y": y, "z": z}
        far = max(abs(x), abs(y), abs(z))
        whole = {"name": "", "category": category, "descriptor_id": 7 if category else 0}
        whole |= {"pos": at, "distance": far, "volume": 1.0, "duration": 1.0}
        return {**whole, "age": 1.0, "is_playing": playing}

    world.recent_sounds = [
        sound(490, 5, "$AOS_FootstepsNPC"),
        sound(500, 5, "$AOS_FootstepsNPC"),
        sound(0, -300, playing=True),
        sound(5, 5, "$AOS_FootstepsPlayer"),  # own steps
        sound(300, 300, "$Effects", z=900.0),
    ]
    told = [str(h) for h in player.listen() or []]
    assert told == [
        "voice, Hulda, 300 behind: Welcome.",
        "steps x2, Wolf, 500 right",
        "Effects, somewhere, 900 ahead right, above",
    ]


def test_touching(world, monkeypatch):
    world.ref_details[7] = {"valid": True, "form_id": 7, "name": "Table"}
    free = RayHit(False, Vec3(0, 0, 0), Vec3(0, 0, 0), 45.0, 0, -1)

    def rays(ways, what):
        hits = [free] * len(ways)
        hits[0] = RayHit(True, Vec3(0, 0, 0), Vec3(0, 0, 1), 50.0, 0, 1)
        hits[1] = RayHit(True, Vec3(0, 20, 32), Vec3(0, -1, 0), 20.0, 7, 1)
        for i in range(10, 19):  # all of the right side
            hits[i] = RayHit(True, Vec3(20, 0, 32 if i < 13 else 110), Vec3(-1, 0, 0), 20.0, 0, 1)
        return hits

    monkeypatch.setattr(_player_senses, "cast_rays", rays)
    felt = player.touching()
    assert str(felt) == (
        "stands on the ground; ahead: Table, low: may be jumped over; "
        "right: a wall or a thing without a name"
    )
    assert _agent_senses.touch().startswith("The body stands on")
