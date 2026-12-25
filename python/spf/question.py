"""Ask the player something in the game's own message box."""

from __future__ import annotations

import itertools
import time
from collections.abc import Sequence

from spf._backend import get_backend
from spf._player_ui import get_ui
from spf.tasks import wait_for_event

MAX_OPTIONS = 10
_LOOK = 1.0  # seconds between looks whether the box is still there
_ids = itertools.count(int(time.time()) & 0x3FFFFFFF)  # a reloaded library starts with new ones


async def ask(text: str, options: Sequence[str], *, cancel: int | None = None) -> int | None:
    """Show a message box with buttons and wait. Returns the number of the button, from 0.

    The game stands still meanwhile. `cancel` is the button that Esc means; without it only an
    answer closes the box. `None` when there was no answer: a save was loaded, or the box could not
    be shown.
    """
    if not text or not 1 <= len(options) <= MAX_OPTIONS:
        raise ValueError(f"ask() needs a text and 1 to {MAX_OPTIONS} options")
    if cancel is not None and not 0 <= cancel < len(options):
        raise ValueError("cancel must be the number of an option")
    question = next(_ids)
    esc = -1 if cancel is None else cancel
    show = getattr(get_backend(), "ask_question", None)
    if show is None:
        get_backend().log_error("ask() needs a newer core of the framework")
        return None
    if not show(question, str(text), [str(o) for o in options], esc):
        return None
    gone = 0
    while gone < 3:
        event = await wait_for_event(
            "question_answered",
            predicate=lambda e: e.payload.get("question_id") == question,
            timeout=_LOOK,
            pause_in_menus=False,
        )
        if event is not None:
            return int(event.payload["button"])
        ui = get_ui()
        gone = gone + 1 if ui is not None and ui.message is None else 0
    return None
