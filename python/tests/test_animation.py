"""spf.animation: subscription names, commands, sequences and their clean-up."""

from __future__ import annotations

import time

import pytest

import spf
from spf._backend import module_owner_context
from spf.events import bus
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext

NPC = 0x501


def _fire(name: str, **payload) -> None:
    bus.dispatch(EventContext.from_dict({"name": name, "source": "native", "payload": payload}))


def _played(backend) -> list:
    return [args[1] for name, args in backend.mutations if name == "play_animation"]


def test_event_subscription_names() -> None:
    seen = []
    spf.on_animation_event(["weaponSwing", "WEAPONSWING", "HitFrame"])(seen.append)
    spf.on_animation_event("*", actor_id=0x14)(seen.append)
    assert bus.active_event_names() == ["anim:*@14", "anim:hitframe", "anim:weaponswing"]
    _fire("anim:weaponswing", actor_id=NPC, event="weaponSwing")
    assert [ev.payload["event"] for ev in seen] == ["weaponSwing"]
    for bad in ("*", "", []):
        with pytest.raises(ValueError):
            spf.on_animation_event(bad)


def test_actor_id_is_upper_case_hex() -> None:
    # The literal is what AnimationEvents.cpp sends (fmt "{:X}") for actor 0x12077EF4.
    seen: list[str] = []
    spf.on_animation_event("*", actor_id=0x12077EF4)(lambda ev: seen.append(ev.name))
    _fire("anim:*@12077EF4")
    assert seen == ["anim:*@12077EF4"]


def test_command() -> None:
    seen = []
    spf.on_animation_command("Sparks")(lambda ev: seen.append(ev.payload["args"]))
    _fire("animcmd:sparks", actor_id=NPC, args=["2", "red"])
    assert seen == [["2", "red"]]
    with pytest.raises(ValueError):
        spf.on_animation_command("a|b")


def test_play_animation(isolated_spf_runtime) -> None:
    isolated_spf_runtime.refused_animations.add("Nope")
    assert spf.play_animation(NPC, "IdleWave") is True
    assert spf.play_animation(NPC, 0xABC, target_id=0x14) is True
    assert spf.play_animation(NPC, "Nope") is False
    assert _played(isolated_spf_runtime) == ["IdleWave", 0xABC]
    with pytest.raises(ValueError):
        spf.play_animation(NPC, "")


def test_sequence_runs_on_events_and_time(isolated_spf_runtime) -> None:
    steps = [
        spf.AnimStep("A", until="Hit"),
        spf.AnimStep("B", until="End", seconds=1),
        spf.AnimStep("C", seconds=1),
    ]
    task = spf.spawn_task(spf.play_sequence(NPC, steps))
    _fire(f"anim:hit@{NPC:X}")
    assert _played(isolated_spf_runtime) == ["A", "B"]
    now = time.monotonic()
    scheduler.tick(now + 2)
    assert _played(isolated_spf_runtime) == ["A", "B", "C"]
    scheduler.tick(now + 5)
    assert task.result == spf.SequenceResult(True, "done", 3, (1,))
    assert _played(isolated_spf_runtime)[-1] == "IdleStop"
    assert bus.active_event_names() == []


def test_sequence_refused_recovers(isolated_spf_runtime) -> None:
    isolated_spf_runtime.refused_animations.add("B")
    task = spf.spawn_task(
        spf.play_sequence(NPC, [spf.AnimStep("A", until="Hit"), spf.AnimStep("B")])
    )
    _fire(f"anim:hit@{NPC:X}")
    assert task.result == spf.SequenceResult(False, "refused", 1)
    assert _played(isolated_spf_runtime) == ["A", "IdleForceDefaultState"]


def test_sequence_leaves_an_earlier_idle(isolated_spf_runtime) -> None:
    isolated_spf_runtime.actors[NPC] = {"form_id": NPC}
    isolated_spf_runtime.refused_animations.add("B")
    task = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B", seconds=1)]))
    assert _played(isolated_spf_runtime) == ["IdleStop"]
    isolated_spf_runtime.refused_animations.clear()
    now = time.monotonic()
    scheduler.tick(now + 1)
    assert _played(isolated_spf_runtime) == ["IdleStop", "B"]
    scheduler.tick(now + 3)
    assert task.result == spf.SequenceResult(True, "done", 1)


def test_sequence_on_a_sitting_actor(isolated_spf_runtime) -> None:
    isolated_spf_runtime.actors[NPC] = {"form_id": NPC, "sit_sleep_state": 3}
    isolated_spf_runtime.actors_extended[NPC] = {"form_id": NPC, "occupied_furniture_ref_id": 0x99}
    isolated_spf_runtime.refused_animations.add("B")
    task = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B", until="Hit")]))
    isolated_spf_runtime.refused_animations.clear()
    now = time.monotonic()
    scheduler.tick(now + 1)
    assert _played(isolated_spf_runtime) == ["IdleStop", "B"]
    task.cancel()
    assert _played(isolated_spf_runtime) == ["IdleStop", "B", "IdleStop"]

    isolated_spf_runtime.refused_animations.add("B")
    task = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B")]))
    for i in range(8):
        scheduler.tick(now + 2 + i)
    assert task.result == spf.SequenceResult(False, "refused", 0)
    assert "IdleForceDefaultState" not in _played(isolated_spf_runtime)


def test_sequence_gets_a_kneeling_actor_up(isolated_spf_runtime) -> None:
    isolated_spf_runtime.actors[NPC] = {"form_id": NPC, "sit_sleep_state": 3}
    isolated_spf_runtime.refused_animations.update({"B", "IdleStop"})
    task = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B", seconds=1)]))
    assert _played(isolated_spf_runtime) == ["IdleChairExitStart"]
    isolated_spf_runtime.refused_animations.discard("B")
    now = time.monotonic()
    scheduler.tick(now + 1)
    scheduler.tick(now + 3)
    assert task.result == spf.SequenceResult(True, "done", 1)
    assert _played(isolated_spf_runtime) == ["IdleChairExitStart", "B", "IdleChairExitStart"]


def test_stop_animation_keeps_an_actor_in_its_chair(isolated_spf_runtime) -> None:
    assert spf.stop_animation(NPC)
    isolated_spf_runtime.refused_animations.add("IdleStop")
    isolated_spf_runtime.actors_extended[NPC] = {"form_id": NPC, "occupied_furniture_ref_id": 0x99}
    assert not spf.stop_animation(NPC)
    assert _played(isolated_spf_runtime) == ["IdleStop"]


def test_sequence_replaced_by_a_new_one(isolated_spf_runtime) -> None:
    old = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("A", until="Hit")]))
    new = spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B", until="Hit")], finish=""))
    _fire(f"anim:hit@{NPC:X}")
    assert old.result.reason == "replaced"
    assert new.result.ok
    assert _played(isolated_spf_runtime) == ["A", "B"]


def test_sequence_unload_recovers_but_load_does_not(isolated_spf_runtime) -> None:
    with module_owner_context("mod"):
        spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("A", until="Hit")]))
    task_runner.clear_owner("mod")
    assert _played(isolated_spf_runtime) == ["A", "IdleForceDefaultState"]
    assert bus.active_event_names() == []

    spf.spawn_task(spf.play_sequence(NPC, [spf.AnimStep("B", until="Hit")]))
    isolated_spf_runtime.session["generation"] += 1
    task_runner.clear_session_tasks()
    assert _played(isolated_spf_runtime)[-1] == "B"
