"""Part of spf.player. Windows of the game: which are open, how to answer and close them."""

from __future__ import annotations

import time
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend
from spf.tasks import sleep

_MESSAGE_BOX, _DIALOGUE, _LOADING = "MessageBoxMenu", "Dialogue Menu", "Loading Menu"
_HIDE_TALK = "_root.DialogueMenu_mc.StartHideMenu"
_BACKDROP = frozenset(("Cursor Menu", "HUD Menu", "Fader Menu"))  # never a window to close
_BUSY_MENUS = frozenset(
    (_MESSAGE_BOX, _DIALOGUE, _LOADING, "ContainerMenu", "BarterMenu", "InventoryMenu")
)


async def _wait(seconds: float) -> None:
    await sleep(seconds, pause_in_menus=False)


# -- What is on the screen -------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Topic:
    """A line the player may say. `index` is its place in the list."""

    index: int
    text: str
    topic_id: int
    info_id: int
    never_said: bool


@dataclass(frozen=True, slots=True)
class UiState:
    """Windows of the game now. `message` is None when no message box waits for an answer."""

    is_paused: bool
    menus: tuple[str, ...]
    message: str | None
    buttons: tuple[str, ...]
    talking_to: int
    is_npc_speaking: bool
    topics: tuple[Topic, ...]
    subtitles: tuple[tuple[int, str], ...]

    def is_open(self, menu: str) -> bool:
        return menu in self.menus


def get_ui() -> UiState | None:
    """Open menus, the message box, the talk and the subtitles, or None when the game is loading."""
    raw = get_backend().player_ui_state()
    if raw is None:
        return None
    return UiState(
        is_paused=bool(raw["paused"]),
        menus=tuple(raw["menus"]),
        message=raw["message"],
        buttons=tuple(raw["buttons"]),
        talking_to=int(raw["talking_to"]),
        is_npc_speaking=bool(raw["speaking"]),
        topics=tuple(Topic(i, **t) for i, t in enumerate(raw["topics"])),
        subtitles=tuple((int(who), str(text)) for who, text in raw["subtitles"]),
    )


def _pick(options: Sequence[str], wanted: int | str) -> int:
    """Index of an option by number or by a part of its text, or -1."""
    if isinstance(wanted, int):
        return wanted if 0 <= wanted < len(options) else -1
    low = wanted.casefold()
    texts = [o.casefold() for o in options]
    if low in texts:
        return texts.index(low)
    return next((i for i, text in enumerate(texts) if low in text), -1)


def answer(button: int | str = 0) -> bool:
    """Press a button of the open message box, by number from 0 or by a part of its text."""
    ui = get_ui()
    if ui is None or ui.message is None:
        return False
    index = _pick(ui.buttons, button)
    return index >= 0 and call_menu(_MESSAGE_BOX, "buttonPress", float(index))


def show_menu(name: str, show: bool = True) -> bool:
    """Open or close a menu by its name in the game: "InventoryMenu", "MapMenu", "Journal Menu"."""
    return bool(get_backend().player_show_menu(str(name), bool(show)))


async def close_menus(timeout: float = 5.0) -> bool:
    """Close whatever pauses the game or takes the keys. A message box gets its first button."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        ui = get_ui()
        if ui is not None:
            if ui.message is not None:
                answer(0)
            elif ui.is_open(_LOADING):
                pass
            elif ui.is_paused:  # the topmost first: a talk goes on under a trade window
                shown = [name for name in ui.menus if name not in _BACKDROP]
                if shown:
                    show_menu(shown[-1], False)
            elif ui.is_open(_DIALOGUE):
                invoke_menu(_DIALOGUE, _HIDE_TALK)
            else:
                return True
        await _wait(0.3)
    return False


def call_menu(menu: str, method: str, *args: float | str | bool) -> bool:
    """Call what a button of an open menu calls in the game, such as "CloseMenu"."""
    # 0.0: the number under which the menu's script would wait for an answer; nobody waits.
    return bool(get_backend().player_menu_call(str(menu), str(method), [0.0, *args]))


def invoke_menu(menu: str, path: str, *args: float | str | bool) -> Any:
    """Call a function of an open menu's own script and return its number, text or flag."""
    return get_backend().player_menu_invoke(str(menu), str(path), list(args))


def get_menu_value(menu: str, path: str) -> float | str | bool | None:
    """A variable of an open menu's own script, e.g. "_root.Menu_mc._visible"."""
    return get_backend().player_menu_value(str(menu), str(path))


def set_menu_value(menu: str, path: str, value: float | str | bool) -> bool:
    return bool(get_backend().player_menu_set(str(menu), str(path), value))
