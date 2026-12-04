"""Example P1/P2 Mechanic: rechargeable arcane ward canceling the 3rd incoming hit."""

from __future__ import annotations

import spf


@spf.mechanic("combat_ward")
class CombatWardMechanic(spf.Mechanic):
    RULE_ID = "combat_ward_absorb"

    def on_enable(self) -> None:
        self.stacks = spf.StackCounter(max_stacks=3, decay_seconds=12.0)
        self.fsm = spf.StateMachine("charging")
        self.fsm.add_transition(
            "hit_taken",
            "charging",
            "ward_ready",
            guard=lambda count: int(count) >= 2,
            action=lambda _c: spf.add_damage_rule(
                self.RULE_ID,
                target_player_only=True,
                cancel=True,
                duration_ms=5000,
            ),
        )
        self.fsm.add_transition(
            "ward_consumed",
            "ward_ready",
            "charging",
            action=lambda _p: spf.remove_damage_rule(self.RULE_ID),
        )
        self.on("pre_health_damage", self._on_pre_damage)

    def on_disable(self) -> None:
        spf.remove_damage_rule(self.RULE_ID)

    def _on_pre_damage(self, event: spf.EventContext) -> None:
        if not bool(event.payload.get("target_is_player", False)):
            return

        if bool(event.payload.get("cancelled", False)):
            self.stacks.clear()
            self.fsm.trigger("ward_consumed")
            spf.show_notification("Arcane Ward absorbed all damage!")
            return

        new_count = self.stacks.add(1)
        self.fsm.trigger("hit_taken", new_count)
