"""UiManager must subscribe to ui_action once, however often a surface is re-rendered."""

from __future__ import annotations

from spf.events import bus
from spf.ui import UiWindow, ui_manager


def _count(event: str, callback) -> int:
    return sum(1 for s in bus._listeners.get(event, ()) if s.callback == callback)


def test_rerender_does_not_duplicate_ui_listeners() -> None:
    win = UiWindow("test_rerender_window", title="t")
    for _ in range(5):
        win.clear_widgets()
        win.button("b", "B")
        win.show()
    assert _count("ui_action", ui_manager._on_ui_action) == 1
    assert _count("ui_window_closed", ui_manager._on_window_closed) == 1
    win.destroy()


def test_button_click_runs_callback_once() -> None:
    hits: list[object] = []
    win = UiWindow("test_click_window", title="t")
    win.button("b", "B", on_click=hits.append)
    for _ in range(3):
        win.show()
    ui_manager._on_ui_action(
        type(
            "Ev",
            (),
            {"payload": {"surface_id": win.id, "widget_id": "b", "kind": "button", "value": True}},
        )()
    )
    assert hits == [True]
    win.destroy()
