"""Ask the player something in the game's own message box."""

from __future__ import annotations

import itertools
import time
from collections.abc import Sequence

from spf._backend import get_backend
from spf._player_ui import answer, get_menu_value, get_ui, set_menu_value
from spf.events import bus
from spf.tasks import sleep
from spf.types import EventContext

MAX_OPTIONS = 10
IN_ONE_ROW = 3
ROW = 95  # letters that fit into one row, on narrow screens too
_GAP = 7  # letters between two buttons
_LOOK = 0.1  # seconds between looks at the box
GONE = 20  # looks without the box: nobody will answer any more
_MENU = "MessageBoxMenu"
_BUTTONS = "ButtonContainer"
_LINE = 0.75  # of the height of a button, which has much air around the text
_MARGIN = 24.0
_ids = itertools.count(int(time.time()) & 0x3FFFFFFF)  # a reloaded library starts with new ones


def _get(path: str) -> float | None:
    value = get_menu_value(_MENU, f"_root.MessageMenu.{path}")
    return float(value) if isinstance(value, int | float) else None


def _set(path: str, value: float) -> None:
    set_menu_value(_MENU, f"_root.MessageMenu.{path}", float(value))


def _fits(options: Sequence[str]) -> bool:
    letters = sum(map(len, options)) + _GAP * (len(options) - 1)
    return len(options) <= IN_ONE_ROW and letters <= ROW


def _stack(count: int) -> bool:
    """Put the buttons one below the other: the game knows only a row, cut off when too wide.

    The names inside the window are those of the game. Skins usually keep them; False if not.
    """
    widths = [_get(f"{_BUTTONS}.Button{i}._width") for i in range(count)]
    first, height = _get(f"{_BUTTONS}.Button0._x"), _get(f"{_BUTTONS}.Button0._height")
    left, row = _get(f"{_BUTTONS}._x"), _get(f"{_BUTTONS}._width")
    paper = _get("Background_mc._height")
    sizes = [w for w in widths if w]
    if len(sizes) < count or first is None or not height or left is None or not row or not paper:
        return False
    widest, line = max(sizes), height * _LINE
    more = line * (count - 1)
    for i in range(count):
        _set(f"{_BUTTONS}.Button{i}._x", widest * first / sizes[0])
        _set(f"{_BUTTONS}.Button{i}._y", line * i)
    _set(f"{_BUTTONS}._x", left + (row - widest) / 2.0)
    _set("Background_mc._height", paper + more + 2.0 * _MARGIN)
    for part in ("MessageText", "Divider", _BUTTONS):  # all hang on the middle of the window
        if (y := _get(f"{part}._y")) is not None:
            _set(f"{part}._y", y - more / 2.0)
    return True


async def _arrange(count: int) -> bool:
    for _ in range(30):
        ui = get_ui()
        if ui is not None and ui.message is not None and _get("MessageButtons.length") == count:
            return _stack(count)
        await sleep(0.05, pause_in_menus=False)
    return False


def _as_list(text: str, options: Sequence[str], cancel: int | None) -> tuple[str, list[str]]:
    """For windows that cannot be arranged: options in the text, their numbers on the buttons."""
    lines, buttons = [text, ""], []
    for i, option in enumerate(options):
        if i == cancel and len(option) <= ROW // 4:
            buttons.append(option)  # the way out stays readable
        else:
            buttons.append(str(i + 1))
            lines.append(f"{i + 1}. {option}")
    return "\n".join(lines), buttons


def _show(text: str, options: Sequence[str], cancel: int | None) -> int:
    """Returns the number of the question, 0 when the box could not be shown."""
    show = getattr(get_backend(), "ask_question", None)
    if show is None:
        get_backend().log_error("ask() needs a newer core of the framework")
        return 0
    question = next(_ids)
    return question if show(question, text, list(options), -1 if cancel is None else cancel) else 0


async def ask(text: str, options: Sequence[str], *, cancel: int | None = None) -> int | None:
    """Show a message box with buttons and wait. Returns the number of the button, from 0.

    More than three options, or long ones, stand one below the other. The game stands still
    meanwhile. `cancel` is the button that Esc means; without it only an answer closes the box.
    `None` when there was no answer: a save was loaded, or the box could not be shown.
    """
    if not text or not 1 <= len(options) <= MAX_OPTIONS:
        raise ValueError(f"ask() needs a text and 1 to {MAX_OPTIONS} options")
    if cancel is not None and not 0 <= cancel < len(options):
        raise ValueError("cancel must be the number of an option")
    text, options = str(text), [str(o) for o in options]
    answers: dict[int, int] = {}

    def answered(event: EventContext) -> None:
        answers[int(event.payload["question_id"])] = int(event.payload["button"])

    # Listens from the start: a quick answer may come while the window is still being arranged
    listener = bus.subscribe("question_answered", answered)
    try:
        question = _show(text, options, cancel)
        if question and not _fits(options) and not await _arrange(len(options)):
            ui = get_ui()
            if question not in answers and ui is not None and ui.message == text:
                answer(0)  # not such a window as the game has: ask anew in the plain way
                await sleep(0.2, pause_in_menus=False)
                question = _show(*_as_list(text, options, cancel), cancel)
        gone = 0
        while question and question not in answers and gone < GONE:
            await sleep(_LOOK, pause_in_menus=False)
            ui = get_ui()
            gone = gone + 1 if ui is not None and ui.message is None else 0
        return answers.get(question)
    finally:
        bus.unsubscribe(listener)
