"""Arena Trial: Shift+F10 starts a 60 s challenge - kill 3 enemies, get gold.

Tests in game: async/await (spf.sleep, spf.wait_for_event with timeout), HUD countdown,
save storage (best time survives save/load).
Optional: if the EncWolf form is found, 3 wolves are spawned next to the player.
"""

from __future__ import annotations

import time

import spf

GOAL = 3
TIME_LIMIT = 60.0
REWARD_GOLD = 250
GOLD_FORM_ID = 0x0000000F

_storage = spf.get_save_storage()
_hud: spf.HudPanel | None = None
_running = False


def _draw(kills: int, left: float) -> None:
    if _hud is None:
        return
    _hud.clear_widgets()
    _hud.colored_text("Испытание арены", (1.0, 0.6, 0.15, 1.0))
    _hud.text(f"Убито: {kills}/{GOAL}")
    _hud.progress_bar(max(0.0, left / TIME_LIMIT), overlay_text=f"{left:.0f} с", width=180.0)
    best = _storage.get("best_time", None)
    if best is not None:
        _hud.text(f"Рекорд: {float(best):.1f} с")
    _hud.show()


@spf.async_task(name="arena_countdown")
async def _countdown(state: dict) -> None:
    while state["active"]:
        _draw(state["kills"], TIME_LIMIT - (time.monotonic() - state["t0"]))
        await spf.sleep(0.5)


@spf.async_task(name="arena_trial")
async def _trial() -> None:
    global _running
    _running = True
    state = {"active": True, "kills": 0, "t0": time.monotonic()}
    _countdown(state)

    wolf = spf.lookup_form_by_editor_id("EncWolf")
    if wolf is not None:
        for _ in range(GOAL):
            spf.place_at_me(wolf.form_id)
    spf.show_notification(f"Испытание! Убей {GOAL} врагов за {TIME_LIMIT:.0f} секунд.")

    try:
        while state["kills"] < GOAL:
            left = TIME_LIMIT - (time.monotonic() - state["t0"])
            if left <= 0:
                break
            ev = await spf.wait_for_event(
                "actor_death",
                predicate=lambda e: bool(e.payload.get("killer_is_player")),
                timeout=left,
            )
            if ev is None:
                break  # timeout
            state["kills"] += 1
            spf.show_notification(f"Убит {state['kills']}/{GOAL}")
    finally:
        state["active"] = False
        _running = False

    elapsed = time.monotonic() - state["t0"]
    if state["kills"] >= GOAL:
        spf.add_item(spf.PLAYER_FORM_ID, GOLD_FORM_ID, REWARD_GOLD, silent=False)
        best = _storage.get("best_time", None)
        if best is None or elapsed < float(best):
            _storage.set("best_time", round(elapsed, 1))
            spf.show_notification(f"Победа за {elapsed:.1f} с - новый рекорд!")
        else:
            spf.show_notification(f"Победа за {elapsed:.1f} с (+{REWARD_GOLD} золота)")
    else:
        spf.show_notification(f"Время вышло: {state['kills']}/{GOAL}.")
    await spf.sleep(4.0)
    if _hud is not None and not _running:
        _hud.hide()


@spf.on_hotkey("F10", shift=True)
def _start(_ev: spf.EventContext) -> None:
    if _running:
        spf.show_notification("Испытание уже идёт.")
        return
    _trial()


def on_load() -> None:
    global _hud
    _hud = spf.HudPanel("arena_trial_hud", x=0.80, y=0.20, bg_alpha=0.5, visible=False)
    spf.log_info("arena_trial ready: Shift+F10")


def on_unload() -> None:
    if _hud is not None:
        _hud.hide()
