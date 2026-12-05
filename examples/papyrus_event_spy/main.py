"""Papyrus Event Spy: Shift+F12 toggles a HUD with live Papyrus VM events.

Tests in game: wildcard Papyrus listener (papyrus:*) and args read on the game thread.
Switch it on, open a door / hit someone / pick up an item - event names scroll in the HUD.
Off by default: listening to every event costs performance.
"""

from __future__ import annotations

from collections import Counter, deque

import spf
from spf import papyrus
from spf.events import bus

_hud: spf.HudPanel | None = None
_sub_id: int | None = None
_recent: deque[str] = deque(maxlen=8)
_counts: Counter[str] = Counter()
_redraw_timer: int | None = None


def _on_any(ev: spf.EventContext) -> None:
    name = str(ev.payload.get("event", "?"))
    _counts[name] += 1
    nargs = len(ev.payload.get("args", []) or [])
    _recent.appendleft(f"{name} (0x{int(ev.payload.get('form_id', 0) or 0):08X}, args={nargs})")


def _redraw() -> None:
    if _hud is None:
        return
    _hud.clear_widgets()
    _hud.colored_text(f"Papyrus события: {sum(_counts.values())}", (1.0, 0.6, 0.15, 1.0))
    for line in _recent:
        _hud.text(line)
    _hud.separator()
    for name, n in _counts.most_common(3):
        _hud.text(f"топ: {name} x{n}")
    _hud.show()


@spf.on_hotkey("F12", shift=True)
def _toggle(_ev: spf.EventContext) -> None:
    global _sub_id, _redraw_timer
    if _sub_id is None:
        _sub_id = bus.subscribe(papyrus.event_key("*"), _on_any)
        _redraw_timer = spf.every(0.5, _redraw)
        spf.show_notification("Шпион событий Papyrus: ВКЛ")
    else:
        _stop()
        spf.show_notification("Шпион событий Papyrus: ВЫКЛ")


def _stop() -> None:
    global _sub_id, _redraw_timer
    if _sub_id is not None:
        bus.unsubscribe(_sub_id)
        _sub_id = None
    if _redraw_timer is not None:
        spf.cancel_timer(_redraw_timer)
        _redraw_timer = None
    _recent.clear()
    _counts.clear()
    if _hud is not None:
        _hud.hide()


def on_load() -> None:
    global _hud
    _hud = spf.HudPanel("papyrus_spy_hud", x=0.02, y=0.30, bg_alpha=0.55, visible=False)
    spf.log_info("papyrus_event_spy ready: Shift+F12")


def on_unload() -> None:
    _stop()
