from __future__ import annotations

from collections.abc import Callable, Sequence
from typing import Any

from spf.events import EventHandler
from spf.storage import ScopedStorage

UiActionCallback = Callable[[Any], Any]

class UiSurface:
    id: str
    kind: str
    title: str
    visible: bool
    show_in_menus: bool
    hide_when_paused: bool
    normalized_pos: bool
    x: float
    y: float
    pivot_x: float
    pivot_y: float
    width: float
    height: float
    bg_alpha: float
    order: int
    owner: str
    def __init__(self, surface_id: str, **kwargs: Any) -> None: ...
    def bind_storage(self, storage: ScopedStorage, *, prefix: str = ...) -> UiSurface: ...
    def clear_widgets(self) -> UiSurface: ...
    def text(self, text: str, *, widget_id: str | None = ...) -> UiSurface: ...
    def colored_text(
        self,
        text: str,
        color: Sequence[float] = ...,
        *,
        widget_id: str | None = ...,
    ) -> UiSurface: ...
    def progress_bar(
        self,
        fraction: float,
        *,
        overlay_text: str = ...,
        width: float = ...,
        height: float = ...,
        widget_id: str | None = ...,
    ) -> UiSurface: ...
    def separator(self, *, widget_id: str | None = ...) -> UiSurface: ...
    def spacing(self, *, widget_id: str | None = ...) -> UiSurface: ...
    def same_line(self, *, widget_id: str | None = ...) -> UiSurface: ...
    def collapsing_header(
        self,
        label: str,
        *,
        default_open: bool = ...,
        widget_id: str | None = ...,
    ) -> UiSurface: ...
    def button(
        self,
        widget_id: str,
        label: str,
        *,
        width: float = ...,
        height: float = ...,
        on_click: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def checkbox(
        self,
        widget_id: str,
        label: str,
        value: bool = ...,
        *,
        on_change: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def slider_float(
        self,
        widget_id: str,
        label: str,
        value: float,
        min_val: float,
        max_val: float,
        *,
        fmt: str = ...,
        width: float = ...,
        on_change: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def slider_int(
        self,
        widget_id: str,
        label: str,
        value: int,
        min_val: int,
        max_val: int,
        *,
        width: float = ...,
        on_change: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def input_text(
        self,
        widget_id: str,
        label: str,
        value: str = ...,
        *,
        width: float = ...,
        on_change: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def combo(
        self,
        widget_id: str,
        label: str,
        options: Sequence[str],
        index: int = ...,
        *,
        width: float = ...,
        on_change: UiActionCallback | None = ...,
    ) -> UiSurface: ...
    def get_widget_value(self, widget_id: str, default: Any = ...) -> Any: ...
    def set_widget_value(self, widget_id: str, value: Any) -> bool: ...
    def to_dict(self) -> dict[str, Any]: ...
    def update(self) -> bool: ...
    def render(self) -> bool: ...
    def show(self) -> bool: ...
    def hide(self) -> bool: ...
    def destroy(self) -> bool: ...

class HudPanel(UiSurface):
    def __init__(self, surface_id: str, **kwargs: Any) -> None: ...

class McmPage(UiSurface):
    def __init__(
        self,
        surface_id: str,
        *,
        title: str = ...,
        order: int = ...,
        owner: str | None = ...,
    ) -> None: ...

class UiWindow(UiSurface):
    def __init__(self, surface_id: str, **kwargs: Any) -> None: ...

class UiManager:
    def clear_owner(self, owner: str) -> int: ...
    def clear_all(self) -> None: ...
    def list_surfaces(self) -> list[dict[str, Any]]: ...

ui_manager: UiManager

def on_ui_action(
    *,
    surface_id: str | None = ...,
    widget_id: str | None = ...,
    priority: int = ...,
    owner: str | None = ...,
) -> Callable[[EventHandler], EventHandler]: ...
