"""Auto Heal: restores player Health to 100% when it drops below the threshold."""

from __future__ import annotations

import time

import spf

MODULE_ID = "auto_heal"
POLL_INTERVAL = 0.5

_mcm: spf.McmPage | None = None


def _cfg_enabled() -> bool:
    return bool(_mcm.get_widget_value("enabled", True)) if _mcm is not None else True


def _cfg_threshold_pct() -> int:
    return int(_mcm.get_widget_value("threshold_pct", 50)) if _mcm is not None else 50


def _cfg_cooldown_sec() -> float:
    return float(_mcm.get_widget_value("cooldown_sec", 0.5)) if _mcm is not None else 0.5


def _cfg_notify() -> bool:
    return bool(_mcm.get_widget_value("notify", True)) if _mcm is not None else True


@spf.mechanic(MODULE_ID)
class AutoHeal(spf.Mechanic):
    """Restores player Health to full when below threshold."""

    def __init__(self, mechanic_id: str | None = None, *, owner: str | None = None) -> None:
        super().__init__(mechanic_id, owner=owner)
        self._in_session: bool = False
        self._timer_id: int | None = None
        self._pending_hit_check: bool = False
        self._last_heal: float = 0.0

    def on_enable(self) -> None:
        self.on("game_loaded", self._on_game_loaded)
        self.on("new_game", self._on_new_game)
        self.on("game_pre_load", self._on_game_pre_load)
        self.on("actor_hit", self._on_actor_hit)
        self.on("pre_health_damage", self._on_pre_health_damage)

    def on_disable(self) -> None:
        self.stop_session()

    def start_session(self) -> None:
        self.stop_session()
        self._in_session = True
        self._last_heal = 0.0
        self._timer_id = spf.every(POLL_INTERVAL, self._check_and_heal)

    def stop_session(self) -> None:
        if self._timer_id is not None:
            spf.cancel_timer(self._timer_id)
            self._timer_id = None
        self._in_session = False
        self._pending_hit_check = False

    def _on_game_loaded(self, ev: spf.EventContext) -> None:
        if ev.payload.get("success", True):
            self.start_session()

    def _on_new_game(self, _ev: spf.EventContext) -> None:
        self.start_session()

    def _on_game_pre_load(self, _ev: spf.EventContext) -> None:
        self.stop_session()

    def _on_actor_hit(self, ev: spf.EventContext) -> None:
        if ev.payload.get("target_is_player"):
            self._check_and_heal()

    def _on_pre_health_damage(self, ev: spf.EventContext) -> None:
        if not ev.payload.get("target_is_player") or ev.payload.get("cancelled"):
            return
        if not self._in_session or self._pending_hit_check:
            return
        self._pending_hit_check = True
        self.after(0.05, self._on_delayed_hit_check)

    def _on_delayed_hit_check(self) -> None:
        self._pending_hit_check = False
        self._check_and_heal()

    def _check_and_heal(self) -> None:
        if not self._in_session or not _cfg_enabled() or spf.is_game_paused():
            return
        now = time.monotonic()
        if now - self._last_heal < max(0.2, _cfg_cooldown_sec()):
            return
        player = spf.get_player()
        if player is None or player.is_dead or player.max_health <= 0.0:
            return
        threshold = _cfg_threshold_pct() / 100.0
        if player.health_pct >= threshold:
            return
        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Health", player.max_health)
        self._last_heal = now
        if _cfg_notify():
            spf.show_notification(
                f"{spf.tr('Auto Heal')}: {player.health:.0f} -> {player.max_health:.0f}"
            )
        spf.log_debug(
            f"[{MODULE_ID}] healed player HP {player.health:.1f}/{player.max_health:.1f} "
            f"(threshold {_cfg_threshold_pct()}%)"
        )


def on_load() -> None:
    global _mcm
    storage = spf.get_global_storage()
    _mcm = (
        spf.McmPage(MODULE_ID, title="Auto Heal")
        .bind_storage(storage)
        .checkbox("enabled", "Enable Auto Heal", True)
        .slider_int("threshold_pct", "Heal Below HP (%)", 50, 5, 95)
        .slider_float("cooldown_sec", "Cooldown (sec)", 0.5, 0.2, 60.0, fmt="%.1f")
        .checkbox("notify", "Show Heal Notification", True)
    )
    _mcm.update()
    mech = spf.mechanics.registry.get(MODULE_ID)
    if isinstance(mech, AutoHeal) and not mech._in_session:
        if spf.get_session_info().get("in_game", False):
            mech.start_session()
    spf.log_info(f"[{MODULE_ID}] loaded")


def on_unload() -> None:
    mech = spf.mechanics.registry.get(MODULE_ID)
    if isinstance(mech, AutoHeal):
        mech.stop_session()
