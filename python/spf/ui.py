"""Declarative ImGui UI SDK for always-visible HUD widgets, MCM pages, and windows."""

from __future__ import annotations

import inspect
import json
from collections.abc import Callable, Sequence
from typing import Any

from spf._backend import get_backend, get_current_owner, safe_call
from spf.events import EventHandler, bus
from spf.storage import ScopedStorage
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext

UiActionCallback = Callable[[Any], Any]


_VALUE_OF = {
    "checkbox": "bool_val",
    "slider_float": "float_val",
    "slider_int": "int_val",
    "combo": "int_val",
    "input_text": "text",
}


class UiSurface:
    """Declarative ImGui surface synchronized with C++ `CustomUiManager`."""

    def __init__(
        self,
        surface_id: str,
        *,
        kind: str = "hud",
        title: str = "",
        visible: bool = True,
        show_in_menus: bool | None = None,
        hide_when_paused: bool | None = None,
        normalized_pos: bool | None = None,
        x: float | None = None,
        y: float | None = None,
        pivot_x: float = 0.0,
        pivot_y: float = 0.0,
        width: float = 0.0,
        height: float = 0.0,
        bg_alpha: float | None = None,
        font_size: float = 0.0,
        order: int = 0,
        owner: str | None = None,
    ) -> None:
        self.id = str(surface_id).strip()
        if not self.id:
            raise ValueError("UiSurface 'surface_id' cannot be empty")
        self.kind = str(kind)
        self.title = title or self.id
        self.visible = bool(visible)
        self.show_in_menus = (
            bool(show_in_menus) if show_in_menus is not None else (self.kind != "hud")
        )
        self.hide_when_paused = (
            bool(hide_when_paused) if hide_when_paused is not None else (self.kind == "hud")
        )
        self.normalized_pos = (
            bool(normalized_pos) if normalized_pos is not None else (self.kind == "hud")
        )
        self.x = float(x) if x is not None else (0.02 if self.kind == "hud" else 80.0)
        self.y = float(y) if y is not None else (0.05 if self.kind == "hud" else 80.0)
        self.pivot_x = float(pivot_x)
        self.pivot_y = float(pivot_y)
        self.width = float(width) if width > 0.0 else (420.0 if self.kind == "window" else 0.0)
        self.height = float(height)
        self.bg_alpha = (
            float(bg_alpha) if bg_alpha is not None else (0.55 if self.kind == "hud" else 0.92)
        )
        self.font_size = float(font_size)
        self.order = int(order)
        self.owner = owner if owner is not None else (get_current_owner() or "")
        self._widgets: list[dict[str, Any]] = []
        self._callbacks: dict[str, UiActionCallback] = {}
        self._auto_seq: int = 1
        self._storage: ScopedStorage | None = None
        self._storage_prefix: str = ""
        ui_manager._register_surface(self)

    def _next_auto_id(self, prefix: str) -> str:
        wid = f"{prefix}_{self._auto_seq}"
        self._auto_seq += 1
        return wid

    def _hydrate_widget_from_storage(self, widget: dict[str, Any]) -> None:
        if self._storage is None or widget.get("kind") == "button":
            return
        wid = str(widget["id"])
        saved = self._storage.get(f"{self._storage_prefix}{wid}")
        if saved is None:
            return
        wkind = widget.get("kind")
        if wkind == "checkbox" and isinstance(saved, bool):
            widget["bool_val"] = saved
        elif wkind == "slider_float" and isinstance(saved, (int, float)):
            widget["float_val"] = float(saved)
        elif wkind in ("slider_int", "combo") and isinstance(saved, (int, float)):
            widget["int_val"] = int(saved)
        elif wkind == "input_text" and isinstance(saved, str):
            widget["text"] = saved

    def bind_storage(self, storage: ScopedStorage, *, prefix: str = "") -> UiSurface:
        """Bind `ScopedStorage` to persist and restore widget states automatically."""
        self._storage = storage
        self._storage_prefix = str(prefix)
        for widget in self._widgets:
            self._hydrate_widget_from_storage(widget)
        if self._widgets:
            self.update()
        return self

    def clear_widgets(self) -> UiSurface:
        self._widgets.clear()
        self._callbacks.clear()
        self._auto_seq = 1
        return self

    def _add_widget(
        self,
        spec: dict[str, Any],
        callback: UiActionCallback | None = None,
    ) -> UiSurface:
        if (value := _VALUE_OF.get(str(spec.get("kind")))) is not None:
            spec["default"] = spec.get(value)
        self._hydrate_widget_from_storage(spec)
        self._widgets.append(spec)
        if callback is not None:
            self._callbacks[str(spec["id"])] = callback
        return self

    def text(self, text: str, *, widget_id: str | None = None) -> UiSurface:
        wid = widget_id or self._next_auto_id("txt")
        return self._add_widget({"id": wid, "kind": "text", "text": str(text)})

    def colored_text(
        self,
        text: str,
        color: Sequence[float] = (1.0, 1.0, 1.0, 1.0),
        *,
        widget_id: str | None = None,
    ) -> UiSurface:
        wid = widget_id or self._next_auto_id("ctxt")
        rgba = [float(c) for c in color[:4]]
        while len(rgba) < 4:
            rgba.append(1.0)
        return self._add_widget(
            {"id": wid, "kind": "colored_text", "text": str(text), "color": rgba}
        )

    def progress_bar(
        self,
        fraction: float,
        *,
        overlay_text: str = "",
        width: float = 0.0,
        height: float = 0.0,
        widget_id: str | None = None,
    ) -> UiSurface:
        wid = widget_id or self._next_auto_id("bar")
        return self._add_widget(
            {
                "id": wid,
                "kind": "progress_bar",
                "float_val": max(0.0, min(1.0, float(fraction))),
                "overlay_text": str(overlay_text),
                "width": float(width),
                "height": float(height),
            }
        )

    def separator(self, *, widget_id: str | None = None) -> UiSurface:
        return self._add_widget({"id": widget_id or self._next_auto_id("sep"), "kind": "separator"})

    def spacing(self, *, widget_id: str | None = None) -> UiSurface:
        return self._add_widget({"id": widget_id or self._next_auto_id("spc"), "kind": "spacing"})

    def same_line(self, *, widget_id: str | None = None) -> UiSurface:
        return self._add_widget(
            {"id": widget_id or self._next_auto_id("sameline"), "kind": "same_line"}
        )

    def collapsing_header(
        self,
        label: str,
        *,
        default_open: bool = True,
        widget_id: str | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": widget_id or self._next_auto_id("hdr"),
                "kind": "collapsing_header",
                "label": str(label),
                "default_open": bool(default_open),
            }
        )

    def button(
        self,
        widget_id: str,
        label: str,
        *,
        width: float = 0.0,
        height: float = 0.0,
        on_click: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "button",
                "label": str(label),
                "width": float(width),
                "height": float(height),
            },
            callback=on_click,
        )

    def checkbox(
        self,
        widget_id: str,
        label: str,
        value: bool = False,
        *,
        on_change: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "checkbox",
                "label": str(label),
                "bool_val": bool(value),
            },
            callback=on_change,
        )

    def slider_float(
        self,
        widget_id: str,
        label: str,
        value: float,
        min_val: float,
        max_val: float,
        *,
        fmt: str = "%.2f",
        width: float = 0.0,
        on_change: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "slider_float",
                "label": str(label),
                "float_val": float(value),
                "min": float(min_val),
                "max": float(max_val),
                "format": str(fmt),
                "width": float(width),
            },
            callback=on_change,
        )

    def slider_int(
        self,
        widget_id: str,
        label: str,
        value: int,
        min_val: int,
        max_val: int,
        *,
        width: float = 0.0,
        on_change: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "slider_int",
                "label": str(label),
                "int_val": int(value),
                "min": float(min_val),
                "max": float(max_val),
                "width": float(width),
            },
            callback=on_change,
        )

    def input_text(
        self,
        widget_id: str,
        label: str,
        value: str = "",
        *,
        width: float = 0.0,
        on_change: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "input_text",
                "label": str(label),
                "text": str(value),
                "width": float(width),
            },
            callback=on_change,
        )

    def combo(
        self,
        widget_id: str,
        label: str,
        options: Sequence[str],
        index: int = 0,
        *,
        width: float = 0.0,
        on_change: UiActionCallback | None = None,
    ) -> UiSurface:
        return self._add_widget(
            {
                "id": str(widget_id),
                "kind": "combo",
                "label": str(label),
                "options": [str(opt) for opt in options],
                "int_val": int(index),
                "width": float(width),
            },
            callback=on_change,
        )

    def get_widget_value(self, widget_id: str, default: Any = None) -> Any:
        for w in self._widgets:
            if w.get("id") != widget_id:
                continue
            kind = w.get("kind")
            if kind == "checkbox":
                return w.get("bool_val", default)
            if kind in ("slider_float", "progress_bar"):
                return w.get("float_val", default)
            if kind in ("slider_int", "combo"):
                return w.get("int_val", default)
            if kind in ("text", "colored_text", "input_text"):
                return w.get("text", default)
        return default

    def set_widget_value(self, widget_id: str, value: Any) -> bool:
        for w in self._widgets:
            if w.get("id") != widget_id:
                continue
            kind = w.get("kind")
            if kind == "checkbox":
                w["bool_val"] = bool(value)
            elif kind in ("slider_float", "progress_bar"):
                w["float_val"] = float(value)
            elif kind in ("slider_int", "combo"):
                w["int_val"] = int(value)
            elif kind in ("text", "colored_text", "input_text"):
                w["text"] = str(value)
            return True
        return False

    def reset(self) -> UiSurface:
        """Put every setting back to the value the script gave it, as if the player had done it."""
        for widget in list(self._widgets):
            if "default" in widget and self.get_widget_value(widget["id"]) != widget["default"]:
                self._handle_action(str(widget["id"]), widget["default"], str(widget["kind"]))
        self.update()
        return self

    def to_dict(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "title": self.title,
            "owner": self.owner,
            "kind": self.kind,
            "visible": self.visible,
            "show_in_menus": self.show_in_menus,
            "hide_when_paused": self.hide_when_paused,
            "normalized_pos": self.normalized_pos,
            "x": self.x,
            "y": self.y,
            "pivot_x": self.pivot_x,
            "pivot_y": self.pivot_y,
            "width": self.width,
            "height": self.height,
            "bg_alpha": self.bg_alpha,
            "font_size": self.font_size,
            "order": self.order,
            "widgets": self._widgets,
        }

    def update(self) -> bool:
        """Push the current declarative widget layout to the ImGui C++ layer."""
        ui_manager._register_surface(self)
        payload = json.dumps(self.to_dict(), ensure_ascii=False)
        return bool(get_backend().ui_upsert_surface(payload))

    def render(self) -> bool:
        return self.update()

    def show(self) -> bool:
        self.visible = True
        return self.update()

    def hide(self) -> bool:
        self.visible = False
        return bool(get_backend().ui_set_surface_visible(self.id, False))

    def destroy(self) -> bool:
        ui_manager._unregister_surface(self.id)
        return bool(get_backend().ui_remove_surface(self.id))

    def _handle_action(self, widget_id: str, value: Any, kind: str) -> None:
        if kind != "button":
            self.set_widget_value(widget_id, value)
            if self._storage is not None:
                self._storage.set(f"{self._storage_prefix}{widget_id}", value)
                if self._storage.kind == "global":
                    _save_soon()
        cb = self._callbacks.get(widget_id)
        if cb is not None:
            res = safe_call(
                lambda: cb(value),
                f"UI action '{self.id}.{widget_id}'",
                self.owner or None,
            )
            if inspect.iscoroutine(res):
                task_runner.spawn(
                    res,
                    owner=self.owner or None,
                    name=f"ui:{self.id}.{widget_id}",
                )


_saving = [0]


def _save_soon() -> None:
    """A slider sends a value every frame while it is dragged: the file is written once after it."""
    if _saving[0]:
        scheduler.cancel(_saving[0])

    def save() -> None:
        _saving[0] = 0
        get_backend().storage_save_global()

    _saving[0] = scheduler.after(0.5, save, owner="", pause_in_menus=False)


class HudPanel(UiSurface):
    """Click-through always-visible HUD widget overlay rendered independently of Shift+F5.

    `font_size`: letters in pixels, before the size of the menu is applied; 0 is that of the menu.
    """

    def __init__(
        self,
        surface_id: str,
        *,
        x: float = 0.02,
        y: float = 0.05,
        pivot_x: float = 0.0,
        pivot_y: float = 0.0,
        normalized_pos: bool = True,
        width: float = 0.0,
        height: float = 0.0,
        bg_alpha: float = 0.50,
        font_size: float = 0.0,
        visible: bool = True,
        show_in_menus: bool = False,
        hide_when_paused: bool = True,
        order: int = 0,
        owner: str | None = None,
    ) -> None:
        super().__init__(
            surface_id,
            kind="hud",
            title=surface_id,
            visible=visible,
            show_in_menus=show_in_menus,
            hide_when_paused=hide_when_paused,
            normalized_pos=normalized_pos,
            x=x,
            y=y,
            pivot_x=pivot_x,
            pivot_y=pivot_y,
            width=width,
            height=height,
            bg_alpha=bg_alpha,
            font_size=font_size,
            order=order,
            owner=owner,
        )


class McmPage(UiSurface):
    """Settings page on the card of the script in the Control Center."""

    def __init__(
        self,
        surface_id: str,
        *,
        title: str = "",
        order: int = 0,
        owner: str | None = None,
    ) -> None:
        super().__init__(
            surface_id,
            kind="mcm",
            title=title or surface_id,
            visible=True,
            show_in_menus=True,
            hide_when_paused=False,
            normalized_pos=False,
            x=0.0,
            y=0.0,
            width=0.0,
            height=0.0,
            bg_alpha=0.92,
            order=order,
            owner=owner,
        )


class UiWindow(UiSurface):
    """Interactive standalone ImGui window toggleable independently from Control Center."""

    def __init__(
        self,
        surface_id: str,
        *,
        title: str = "",
        x: float = 80.0,
        y: float = 80.0,
        width: float = 420.0,
        height: float = 300.0,
        visible: bool = True,
        bg_alpha: float = 0.92,
        order: int = 0,
        owner: str | None = None,
    ) -> None:
        super().__init__(
            surface_id,
            kind="window",
            title=title or surface_id,
            visible=visible,
            show_in_menus=True,
            hide_when_paused=False,
            normalized_pos=False,
            x=x,
            y=y,
            width=width,
            height=height,
            bg_alpha=bg_alpha,
            order=order,
            owner=owner,
        )


class UiManager:
    """Routes ImGui `ui_action` events back to Python surfaces and cleans up on hot-reload."""

    def __init__(self) -> None:
        self._surfaces: dict[str, UiSurface] = {}

    def _ensure_listening(self) -> None:
        action_subs = bus._listeners.get("ui_action", ())
        if not any(s.callback == self._on_ui_action for s in action_subs):
            bus.subscribe("ui_action", self._on_ui_action, owner="__spf_ui_internal__")
        close_subs = bus._listeners.get("ui_window_closed", ())
        if not any(s.callback == self._on_window_closed for s in close_subs):
            bus.subscribe("ui_window_closed", self._on_window_closed, owner="__spf_ui_internal__")

    def _register_surface(self, surface: UiSurface) -> None:
        self._ensure_listening()
        self._surfaces[surface.id] = surface

    def _unregister_surface(self, surface_id: str) -> None:
        self._surfaces.pop(surface_id, None)

    def _on_ui_action(self, ev: EventContext) -> None:
        sid = str(ev.payload.get("surface_id", ""))
        wid = str(ev.payload.get("widget_id", ""))
        kind = str(ev.payload.get("kind", ""))
        val = ev.payload.get("value")
        surf = self._surfaces.get(sid)
        if surf is not None and wid:
            surf._handle_action(wid, val, kind)

    def _on_window_closed(self, ev: EventContext) -> None:
        sid = str(ev.payload.get("surface_id", ""))
        surf = self._surfaces.get(sid)
        if surf is not None:
            surf.visible = False

    def reset_page(self, surface_id: str) -> None:
        """The button "Back to defaults" of the Control Center."""
        if (surface := self._surfaces.get(surface_id)) is not None:
            surface.reset()

    def clear_owner(self, owner: str) -> int:
        to_del = [sid for sid, surf in self._surfaces.items() if surf.owner == owner]
        for sid in to_del:
            self._surfaces.pop(sid, None)
        return int(get_backend().ui_clear_owner(owner))

    def clear_all(self) -> None:
        self._surfaces.clear()
        get_backend().ui_clear_all()

    def list_surfaces(self) -> list[dict[str, Any]]:
        return list(get_backend().ui_list_surfaces())


ui_manager = UiManager()


def on_ui_action(
    *,
    surface_id: str | None = None,
    widget_id: str | None = None,
    priority: int = 0,
    owner: str | None = None,
) -> Callable[[EventHandler], EventHandler]:
    """Decorator subscribing to interactive ImGui `ui_action` events."""

    def _matches(ev: EventContext) -> bool:
        if surface_id is not None and str(ev.payload.get("surface_id", "")) != surface_id:
            return False
        return not (widget_id is not None and str(ev.payload.get("widget_id", "")) != widget_id)

    def _decorator(fn: EventHandler) -> EventHandler:
        bus.subscribe(
            "ui_action",
            fn,
            priority=priority,
            owner=owner,
            predicate=_matches if (surface_id is not None or widget_id is not None) else None,
        )
        return fn

    return _decorator
