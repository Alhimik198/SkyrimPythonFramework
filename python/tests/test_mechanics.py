from __future__ import annotations

import time

import spf
from spf._backend import module_owner_context
from spf.events import bus
from spf.mechanics import registry
from spf.timers import scheduler
from spf.types import EventContext


class SampleMechanic(spf.Mechanic):
    tick_interval = 0.5

    def __init__(self) -> None:
        super().__init__("sample_mech")
        self.events_seen = 0
        self.ticks = 0
        self.disabled_called = False

    def on_enable(self) -> None:
        self.on("combat_state", self._on_combat)

    def _on_combat(self, ev: EventContext) -> None:
        if not self.cooldown("combat_cd", 5.0, now=float(ev.payload.get("t", 0.0))):
            return
        self.events_seen += 1
        self.save_storage.set("hits", self.events_seen)

    def on_tick(self) -> None:
        self.ticks += 1

    def on_disable(self) -> None:
        self.disabled_called = True


def test_mechanic_lifecycle_cooldown_and_cleanup(isolated_spf_runtime) -> None:
    with module_owner_context("combat_pack"):
        mech = SampleMechanic()
        spf.register_mechanic(mech)

    assert mech.enabled is True
    assert scheduler.count() == 1
    assert bus.subscriber_count("combat_state") == 1
    assert isolated_spf_runtime.synthetic_events[-1][0] == "mechanic_activated"

    bus.dispatch(EventContext("combat_state", "SKSE", 1, 1, {"t": 10.0}))
    bus.dispatch(EventContext("combat_state", "SKSE", 2, 1, {"t": 12.0}))
    bus.dispatch(EventContext("combat_state", "SKSE", 3, 1, {"t": 16.0}))
    assert mech.events_seen == 2
    assert mech.save_storage.get("hits") == 2

    now = time.monotonic()
    scheduler.tick(now + 0.6)
    assert mech.ticks >= 1

    removed = registry.deactivate_owner("combat_pack")
    assert removed == 1
    assert mech.enabled is False
    assert mech.disabled_called is True
    assert scheduler.count() == 0
    assert bus.subscriber_count("combat_state") == 0
    assert isolated_spf_runtime.synthetic_events[-1][0] == "mechanic_deactivated"


def test_state_machine_and_stack_counter(isolated_spf_runtime) -> None:
    del isolated_spf_runtime
    fsm = spf.StateMachine("idle")
    entered: list[str] = []
    fsm.add_transition(
        "charge",
        "idle",
        "armed",
        guard=lambda stacks: int(stacks) >= 2,
        action=lambda stacks: entered.append(f"armed:{stacks}"),
    )
    fsm.add_transition("reset", "*", "idle")

    assert fsm.can_trigger("charge", 1) is False
    assert fsm.trigger("charge", 1) is False
    assert fsm.trigger("charge", 3) is True
    assert fsm.state == "armed" and entered == ["armed:3"]
    assert fsm.trigger("reset") is True and fsm.state == "idle"
    assert fsm.history == ["idle", "armed", "idle"]

    stacks = spf.StackCounter(max_stacks=3, decay_seconds=5.0)
    assert stacks.add(2, now=100.0) == 2
    assert stacks.add(5, now=101.0) == 3
    assert stacks.consume(2, now=102.0) is True
    assert stacks.count(now=103.0) == 1
    assert stacks.count(now=107.0) == 0  # decayed

