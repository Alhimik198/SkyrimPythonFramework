"""Simple SPF smoke test: sets player Health to 50% on Shift+F6 (or hot reload)."""

from __future__ import annotations

import spf

# Change this value (e.g. 0.50 -> 0.80) and press Ctrl+S while playing to test Hot Reload!
TARGET_HEALTH_RATIO = 0.50


def apply_target_health(reason: str) -> None:
    player = spf.get_player()
    if player is None or player.is_dead or player.max_health <= 0.0:
        return

    target = max(1.0, player.max_health * TARGET_HEALTH_RATIO)
    delta = target - player.health

    if delta < -0.5:
        spf.damage_actor_value(spf.PLAYER_FORM_ID, "Health", abs(delta))
    elif delta > 0.5:
        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Health", delta)

    pct = int(round(TARGET_HEALTH_RATIO * 100))
    msg = (
        f"[SPF Test] HP: {player.health:.0f} -> "
        f"{target:.0f}/{player.max_health:.0f} ({pct}%, {reason})"
    )
    spf.log_info(msg)
    spf.show_notification(msg)


@spf.on_hotkey("F6", shift=True)
def _on_shift_f6(_event: spf.EventContext) -> None:
    apply_target_health("Shift+F6")


@spf.on("half_health_now")
def _on_manual_trigger(_event: spf.EventContext) -> None:
    apply_target_health("manual")


def on_load() -> None:
    spf.log_info("half_health_test ready: press Shift+F6 to set player Health to 50%")
    if spf.get_session_info().get("in_game", False):
        apply_target_health("hot_reload")
