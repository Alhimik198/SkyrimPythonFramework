"""Example SPF Mechanic: emergency adrenaline heal when the player falls below 25% health."""

from __future__ import annotations

import spf


@spf.mechanic("last_stand")
class LastStandMechanic(spf.Mechanic):
    HEALTH_THRESHOLD = 0.25
    COOLDOWN_SECONDS = 30.0
    HEAL_AMOUNT = 60.0
    STAMINA_BONUS = 40.0

    def on_enable(self) -> None:
        self.on("actor_hit", self._on_hit)
        spf.log_info("LastStandMechanic enabled")

    def _on_hit(self, event: spf.EventContext) -> None:
        if not bool(event.payload.get("target_is_player", False)):
            return

        player = spf.get_player()
        if player is None or player.is_dead:
            return

        if player.health_pct > self.HEALTH_THRESHOLD:
            return

        if not self.cooldown("trigger", self.COOLDOWN_SECONDS):
            return

        triggers = int(self.save_storage.get("trigger_count", 0)) + 1
        self.save_storage.set("trigger_count", triggers)

        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Health", self.HEAL_AMOUNT)
        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Stamina", self.STAMINA_BONUS)
        spf.show_notification(f"Last Stand activated! (+{self.HEAL_AMOUNT:.0f} HP)")
        spf.log_info(f"Last Stand triggered (#{triggers}) at {player.health_pct * 100:.1f}% HP")
