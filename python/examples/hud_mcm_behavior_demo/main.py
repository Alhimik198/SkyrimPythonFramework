"""Demo module (disabled by default) showcasing HUD, MCM, FormBehavior, and async/await."""

from __future__ import annotations

import spf

_storage = spf.get_save_storage()
_hud: spf.HudPanel | None = None
_mcm: spf.McmPage | None = None


@spf.bind_behavior(editor_ids=("IronSword",))
class IronSwordTracker(spf.FormBehavior):
    """Virtual script attached to IronSword without Creation Kit ESP edits."""

    def on_equip(self, actor_id: int, equipped: bool, event: spf.EventContext) -> None:
        del event
        if actor_id == spf.PLAYER_FORM_ID and equipped:
            hits = int(self.state.get("equip_count", 0)) + 1
            self.state.set("equip_count", hits)
            _refresh_hud()


def _refresh_hud() -> None:
    if _hud is None:
        return
    enabled = bool(_mcm.get_widget_value("show_hud", True)) if _mcm else True
    if not enabled:
        _hud.hide()
        return
    player = spf.get_player()
    hp_pct = player.health_pct if player else 1.0
    mult = float(_mcm.get_widget_value("hud_scale_pct", 100.0)) if _mcm else 100.0
    _hud.clear_widgets()
    _hud.colored_text(f"SPF HUD ({mult:.0f}%)", (0.55, 0.85, 1.0, 1.0))
    _hud.progress_bar(hp_pct, overlay_text=f"HP {hp_pct * 100:.0f}%", width=180.0)
    _hud.show()


def on_load() -> None:
    global _hud, _mcm
    _hud = spf.HudPanel("demo_status_hud", x=0.02, y=0.06, bg_alpha=0.45)
    _mcm = (
        spf.McmPage("demo_mcm", title="HUD & Behavior Demo")
        .bind_storage(_storage)
        .collapsing_header("Overlay Settings")
        .checkbox("show_hud", "Show Status HUD", True, on_change=lambda _v: _refresh_hud())
        .slider_float(
            "hud_scale_pct",
            "Display Readout %",
            100.0,
            50.0,
            200.0,
            on_change=lambda _v: _refresh_hud(),
        )
        .button("clone_blade", "Clone & Buff Iron Sword", on_click=_on_clone_clicked)
    )
    _mcm.update()
    _refresh_hud()


@spf.async_task()
async def _on_clone_clicked(_clicked: object) -> None:
    base = spf.lookup_form_by_editor_id("IronSword")
    if base is None:
        spf.show_notification("IronSword form not found")
        return
    cloned = spf.clone_form(base.form_id)
    if cloned is not None:
        spf.set_form_name(cloned.form_id, "Blade of Python")
        spf.edit_weapon(cloned.form_id, damage=35, speed=1.25)
        spf.add_item(spf.PLAYER_FORM_ID, cloned.form_id, 1, silent=False)
        await spf.sleep(0.1)
        spf.show_notification("Spawned Blade of Python!")


@spf.on("game_loaded")
def _on_game_loaded(_ev: spf.EventContext) -> None:
    _refresh_hud()
