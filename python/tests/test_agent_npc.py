"""`spf_npc`: the AI assistant directs an NPC by a list of steps; and `find_seats`."""

from __future__ import annotations

import asyncio
from types import SimpleNamespace

import pytest

import spf
from spf import _agent_tools, seats
from spf._agent_link import Job
from spf.acting import BorrowedNpc
from spf.types import Vec3

_agent_npc = _agent_tools._npc
NPC, SEAT, SECOND = 0x501, 0x900, 0x901


@pytest.fixture
def stage(isolated_spf_runtime, monkeypatch):
    """The game without its time: orders end at once, in the way `ends` tells."""
    game = isolated_spf_runtime
    game.session["in_game"] = True
    game.actors[NPC] = {"form_id": NPC, "name": "Sigurd", "health": 10.0, "max_health": 10.0}
    game.npc_ai_states[NPC] = {"form_id": NPC}
    own = SimpleNamespace(log=[], ends={}, seats=[SEAT, SECOND], plays=True, clips=set())
    monkeypatch.setattr(
        spf, "get_actor_extended", lambda _i: SimpleNamespace(occupied_furniture_ref_id=0)
    )

    async def sit_on(self, seat, *, timeout=45.0):
        own.log.append(("sit", seat))
        return own.ends.get(seat, "arrived")

    async def go_to(self, place, **_):
        own.log.append(("go", place))
        return own.ends.get("go", "arrived")

    async def nothing(self, *_):
        return None

    async def wait(self, seconds):
        own.log.append(("wait", seconds))

    async def find(_npc, *, limit, at_table):
        own.log.append(("find", at_table))
        return own.seats

    def play(_npc, *names):
        own.log.append(("play", names[0]))
        own.clips = {names[0]} if own.plays else set()
        return names[0]

    for name, does in (("sit_on", sit_on), ("go_to", go_to), ("face", nothing), ("wait", wait)):
        monkeypatch.setattr(BorrowedNpc, name, does)
    monkeypatch.setattr(BorrowedNpc, "is_seated", property(lambda _s: True))

    def clips(_self):
        now, own.clips = own.clips, set()
        return now

    monkeypatch.setattr(BorrowedNpc, "_clips", clips)
    monkeypatch.setattr(spf, "find_seats", find)
    monkeypatch.setattr(spf, "play_any_animation", play)
    monkeypatch.setattr(spf, "stop_animation", lambda _i: True)
    monkeypatch.setattr(
        _agent_tools, "_done", lambda text, ok=True: SimpleNamespace(text=text, ok=ok)
    )
    return own


def order(*steps, jobs=None, **more):
    args = {"npc": hex(NPC), "steps": list(steps), **more}
    link = SimpleNamespace(jobs=jobs or {}, stop=lambda job, why: job.task.append(why))
    return asyncio.run(_agent_npc.npc(link, args))


def did(stage, what):
    return [value for name, value in stage.log if name == what]


def test_sits_at_a_table_eats_and_goes_back(stage):
    reply = order({"do": "sit"}, {"do": "eat", "seconds": 20})
    assert reply.ok, reply.text
    assert did(stage, "find") == [True] and did(stage, "sit") == [SEAT]
    assert did(stage, "play") == ["ChairEatingStart"]
    assert did(stage, "go") == [(0.0, 0.0, 0.0)] and "went back" in reply.text
    assert spf.borrow_npcs.holder(NPC) is None


def test_takes_the_next_seat_when_there_is_no_way(stage):
    stage.ends[SEAT] = "stuck"
    assert order({"do": "sit"}).ok
    assert did(stage, "sit") == [SEAT, SECOND]


def test_a_failed_way_ends_the_scene_but_not_the_return(stage):
    stage.seats = []
    reply = order({"do": "sit"}, {"do": "eat"})
    assert not reply.ok and "no free seat near; the rest was left out" in reply.text
    assert not did(stage, "play") and did(stage, "go")


def test_tells_when_an_animation_did_not_play(stage):
    stage.plays = False
    reply = order({"do": "eat"}, then="free")
    assert not reply.ok and "did not play" in reply.text
    assert not did(stage, "go")


@pytest.mark.parametrize(
    "steps",
    [[], ["sit"], [{"do": "fly"}], [{"do": "go"}], [{"do": "mood", "name": "x"}], [{"do": "play"}]],
)
def test_wrong_steps_are_told_before_anything_moves(stage, steps):
    with pytest.raises(ValueError):
        order({"do": "wait"}, *steps) if steps else order()
    assert not stage.log


def test_who_sleeps_is_not_directed(stage, isolated_spf_runtime):
    isolated_spf_runtime.actors[NPC]["sit_sleep_state"] = 7
    reply = order({"do": "wait"})
    assert not reply.ok and "asleep" in reply.text and not stage.log


def test_a_new_order_stops_the_old_one(stage, monkeypatch):
    why: list[str] = []
    old = Job("a1", {}, "spf_npc", {}, False, 0.0, task=why)  # type: ignore[arg-type]
    monkeypatch.setitem(_agent_npc._directs, "a1", NPC)
    assert order({"do": "wait"}, jobs={"a1": old}).ok
    assert why == ["replaced by a new order"]


def test_find_seats(monkeypatch):
    def ref(form_id, base, distance, name="Chair", z=0.0):
        pos = Vec3(0.0, 0.0, z)
        return SimpleNamespace(
            form_id=form_id, base_form_id=base, distance=distance, name=name, pos=pos
        )

    def form(use="sit", model="chair.nif", keywords=()):
        return SimpleNamespace(furniture_use=use, model=model, keywords=keywords)

    forms = {
        1: form(),
        2: form("sleep"),
        3: form(keywords=("FurnitureSpecial",)),
        4: form(model="Markers\\ChairMarker.nif"),
    }
    refs = [
        ref(0x10, 1, 100.0, z=200.0),
        ref(0x11, 1, 300.0),
        ref(0x12, 1, 400.0),
        ref(0x13, 1, 50.0),
        ref(0x14, 1, 10.0, name=""),
        ref(0x20, 2, 20.0),
        ref(0x30, 3, 20.0),
        ref(0x40, 4, 20.0),
    ]

    async def free(seat, _npc=0):
        return seat != 0x13

    monkeypatch.setattr(seats, "get_ref_details", lambda _i: SimpleNamespace(pos=Vec3(0, 0, 0)))
    monkeypatch.setattr(seats, "get_references_in_range", lambda *_a, **_k: list(refs))
    monkeypatch.setattr(seats, "read_many", lambda asked: [forms[base] for _op, base in asked])
    monkeypatch.setattr(seats, "is_seat_free", free)
    monkeypatch.setattr(seats, "_has_table", lambda seat: seat == 0x12)
    assert asyncio.run(seats.find_seats(NPC)) == [0x11, 0x12, 0x10]
    assert asyncio.run(seats.find_seats(NPC, limit=1, at_table=True)) == [0x12]
