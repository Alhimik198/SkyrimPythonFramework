"""spf.acting: loans, giving back, interruptions, checked animations, speech; spf.together."""

from __future__ import annotations

import pytest

import spf
from spf._backend import module_owner_context
from spf.events import bus
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext

A, B = 0x501, 0x502
CLOCK = [0.0]


@pytest.fixture
def cast(isolated_spf_runtime, monkeypatch):
    mock = isolated_spf_runtime
    for i in (A, B):
        mock.actors[i] = {"form_id": i, "name": f"N{i}", "health": 10.0, "max_health": 10.0}
        mock.npc_ai_states[i] = {"form_id": i}
    CLOCK[0] = 0.0
    monkeypatch.setattr("time.monotonic", lambda: CLOCK[0])
    monkeypatch.setattr(scheduler, "_clock", lambda: CLOCK[0])
    return mock


def run(seconds: float) -> None:
    for _ in range(round(seconds / 0.05)):
        CLOCK[0] += 0.05
        scheduler.tick(CLOCK[0])


def done(mock, name: str) -> list:
    return [args for op, args in mock.mutations if op == name]


def test_borrow_refuse_and_return(cast) -> None:
    log: list[str] = []

    async def scene(who: str, seconds: float, priority: int = 0) -> None:
        try:
            async with spf.borrow_npcs(A, B, priority=priority) as (a, b):
                assert (a.form_id, b.name) == (A, f"N{B}")
                a.look_at(b)
                b.mood("happy")
                await a.wait(seconds)
            log.append(f"{who} done")
        except spf.NpcUnavailable as exc:
            log.append(f"{who} {type(exc).__name__} {exc.reason}")

    with module_owner_context("one"):
        spf.spawn_task(scene("one", 5.0))
    with module_owner_context("two"):
        spf.spawn_task(scene("two", 5.0))
    assert log == ["two NpcUnavailable borrowed by one"]
    assert spf.borrow_npcs.holder(A) == "one"
    with module_owner_context("boss"):
        spf.spawn_task(scene("boss", 2.0, priority=1))
    run(1.0)
    assert log[-1] == "one NpcInterrupted taken" and spf.borrow_npcs.holder(A) == "boss"
    assert not done(cast, "clear_headtrack_target")  # the new holder's look stays
    run(3.0)
    assert log[-1] == "boss done" and spf.borrow_npcs.holder(A) is None
    assert done(cast, "clear_headtrack_target")


@pytest.mark.parametrize(
    ("change", "reason"),
    [({"is_in_combat": True}, "combat"), ({"is_dead": True}, "dead"), ({}, "scene")],
)
def test_interrupted_by_the_game(cast, change, reason) -> None:
    caught: list[str] = []

    async def scene() -> None:
        try:
            async with spf.borrow_npcs(A, B) as (a, _):
                await a.wait(30.0)
        except spf.NpcInterrupted as exc:
            caught.append(exc.reason)

    spf.spawn_task(scene())
    run(1.0)
    cast.actors[B].update(change)
    if not change:
        cast.npc_ai_states[B]["scene_id"] = 0x77
    run(1.0)
    assert caught == [reason] and spf.borrow_npcs.holder(A) is None


def test_cancel_gives_back(cast) -> None:
    async def scene() -> None:
        async with spf.borrow_npcs(A) as (a,):
            a.look_at(0x14)
            await a.wait(30.0)

    with module_owner_context("mod"):
        spf.spawn_task(scene())
    task_runner.clear_owner("mod")
    assert spf.borrow_npcs.holder(A) is None and done(cast, "clear_headtrack_target")


def test_perform_checks_what_plays(cast) -> None:
    clip = {"node": "", "time": 0.0, "duration": 2.0, "speed": 1.0, "looping": False}
    result: list[object] = []

    async def scene() -> None:
        async with spf.borrow_npcs(A) as (a,):
            result.append(await a.perform("IdleDropped"))
            cast.play_animation = lambda npc, *_: (
                cast.active_clips.__setitem__(
                    npc, [{**clip, "animation": "wave.hkx", "finished": False}]
                )
                or True
            )
            result.append(await a.perform("IdleWave", longest=2.0))

    spf.spawn_task(scene())
    run(12.0)
    assert result == [False, True]


def test_cast(cast) -> None:
    log: list = []

    async def scene() -> None:
        async with spf.borrow_npcs(A, B) as (a, b):
            log.append(await a.cast(0x99, b))
            log.append(await a.cast(0x98, timeout=1.0))

    spf.spawn_task(scene())
    run(0.5)
    assert done(cast, "npc_use_magic") == [(A, 0x99, B, 0.0)]
    bus.dispatch(
        EventContext(
            name="spell_cast",
            source="native",
            timestamp_ms=0,
            session_gen=0,
            payload={"caster_id": B, "spell_id": 0x99},
        )
    )
    run(0.5)
    assert log == []
    bus.dispatch(
        EventContext(
            name="spell_cast",
            source="native",
            timestamp_ms=0,
            session_gen=0,
            payload={"caster_id": A, "spell_id": 0x99},
        )
    )
    run(1.0)
    assert log == [True]
    run(2.0)
    assert log == [True, False]
    assert not cast.npc_controls.get(A)


def test_say_waits_for_the_voice(cast, monkeypatch) -> None:
    said: list[int] = []
    head = {"x": 0.0, "y": 0.0, "z": 0.0}
    cast.node_positions[A] = {spf.BODY_NODES["head"]: head}

    async def topic(_npc: int, topic_id: int) -> None:
        said.append(topic_id)
        if topic_id == 2:
            sound = {"name": "", "category": "", "descriptor_id": 0, "pos": head, "volume": 1.0}
            sound |= {"distance": 0.0, "duration": 3.0, "age": 0.0, "is_playing": True}
            cast.recent_sounds = [sound]

    monkeypatch.setattr("spf.acting.say_topic", topic)
    result: list[float] = []

    async def scene() -> None:
        async with spf.borrow_npcs(A) as (a,):
            result.append(await a.say([1, 2, 3]))

    spf.spawn_task(scene())
    run(8.0)
    assert said == [1, 2] and 2.9 <= result[0] <= 3.6 and spf.is_speaking(A)


def test_together(cast) -> None:
    out: list[object] = []

    async def after(seconds: float, value: int) -> int:
        await spf.sleep(seconds)
        if value < 0:
            raise ValueError("no")
        out.append(value)
        return value

    async def main() -> None:
        out.append(await spf.together(after(2.0, 1), after(1.0, 2)))
        try:
            await spf.together(after(0.5, -1), after(1.0, 3))
        except ValueError:
            out.append("raised")

    spf.spawn_task(main())
    run(5.0)
    assert out == [2, 1, [1, 2], "raised"]


def test_gaze(cast) -> None:
    head = {"x": 0.0, "y": 0.0, "z": 0.0}
    cast.node_positions[A] = {spf.BODY_NODES["head"]: head, "NPCEyeBone": {"x": 0, "y": 8, "z": 4}}
    gaze = spf.get_gaze(A)
    assert gaze is not None and gaze.y > 0.99 and abs(gaze.z) < 0.05
    assert spf.get_gaze(B) is None


def test_idle_only_leaves_the_busy_alone(cast) -> None:
    log: list[str] = []
    cast.npc_ai_states[A] = {"form_id": A, "activity": "escort", "busy": True}

    async def scene(idle_only: bool) -> None:
        try:
            async with spf.borrow_npcs(A, idle_only=idle_only):
                log.append("took")
        except spf.NpcUnavailable as exc:
            log.append(exc.reason)

    spf.spawn_task(scene(True))
    spf.spawn_task(scene(False))
    assert log == ["busy", "took"]
    state = spf.get_npc_ai_state(A)
    assert state is not None and state.busy and state.activity == "escort"


@pytest.mark.parametrize(("blocker", "walks"), [(B, 2), (0, 1)])
def test_a_person_in_the_way_is_waited_for_a_wall_is_not(cast, blocker, walks) -> None:
    ends: list[str] = []

    async def scene() -> None:
        async with spf.borrow_npcs(A) as (a,):
            ends.append(await a.go_to((1.0, 2.0, 3.0)))

    spf.spawn_task(scene())
    for _ in range(2):
        data = {"actor_id": A, "result": "blocked", "blocker_id": blocker}
        bus.dispatch(EventContext("npc_travel_end", "native", 0, 0, data))
        run(2.5)
    assert ends == ["blocked"] and len(done(cast, "npc_travel")) == walks
