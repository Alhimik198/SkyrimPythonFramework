"""The best of the Papyrus extenders: things the game has no other door to.

They need the mod named in each docstring: put it into `uses_mods` of the manifest. Everything else
of these mods is one `spf.papyrus.script("PO3_SKSEFunctions")` away. A call goes through Papyrus and
takes a few frames, so these are for single acts, not for every tick.
"""

from __future__ import annotations

import math
from collections.abc import Callable, Coroutine, Sequence
from typing import Any

from spf import _undo
from spf._backend import get_backend
from spf.api import papyrus_form
from spf.papyrus import bind, script
from spf.tasks import spawn_task

__all__ = [
    "ask_text",
    "choose",
    "conditions_met",
    "launch_arrow",
    "launch_spell",
    "set_can_be_detected",
    "set_can_detect",
]

_PO3 = "PO3_SKSEFunctions"
_UI = "UIExtensions"
#: Which mod each function needs: a script that uses one is told to name it in `uses_mods`.
NEEDS = {
    "ask_text": "UIExtensions",
    "choose": "UIExtensions",
    "conditions_met": "powerofthree's Papyrus Extender",
    "launch_arrow": "powerofthree's Papyrus Extender",
    "launch_spell": "powerofthree's Papyrus Extender",
    "set_can_be_detected": "powerofthree's Papyrus Extender",
    "set_can_detect": "powerofthree's Papyrus Extender",
}
_ROWS = 128  # the list of UIExtensions has room for no more


async def _po3(function: str, *args: Any) -> tuple[bool, Any]:
    """(whether the call went through, its result)"""
    try:
        return True, await getattr(script(_PO3), function)(*args)
    except RuntimeError as exc:  # no such mod, or an older one without the function
        get_backend().log_error(f"{function}: {exc}")
        return False, None


def _until_unloaded(
    what: str, actor: int, normal: bool, undo: Callable[[int], Coroutine[Any, Any, bool]]
) -> None:
    if normal:
        _undo.forget((what, actor))
    else:
        _undo.remember((what, actor), lambda: spawn_task(undo(actor), owner=""))


async def set_can_detect(actor_id: int, can: bool = True) -> bool:
    """Whether an NPC notices anybody at all. Off: they are blind and deaf until it is on again.

    Needs powerofthree's Papyrus Extender.
    """
    _until_unloaded("blind", actor_id, can, set_can_detect)
    name = "ResetActorDetecting" if can else "PreventActorDetecting"
    return (await _po3(name, papyrus_form(int(actor_id))))[0]


async def set_can_be_detected(actor_id: int, can: bool = True) -> bool:
    """Whether others notice this actor, the player too. Off: nobody does, whatever they do.

    Needs powerofthree's Papyrus Extender.
    """
    _until_unloaded("unseen", actor_id, can, set_can_be_detected)
    name = "ResetActorDetection" if can else "PreventActorDetection"
    return (await _po3(name, papyrus_form(int(actor_id))))[0]


async def launch_arrow(
    actor_id: int, ammo_id: int, weapon_id: int, target_id: int = 0, *, node: str = ""
) -> bool:
    """Let an arrow fly from an actor at once, without a bow in hand and without the gesture.

    Needs powerofthree's Papyrus Extender.
    """
    target = papyrus_form(int(target_id)) if target_id else None
    forms = papyrus_form(int(actor_id)), papyrus_form(int(ammo_id)), papyrus_form(int(weapon_id))
    return (await _po3("LaunchArrow", *forms, str(node), -1, target, None))[0]


async def launch_spell(actor_id: int, spell_id: int, source: int = 2) -> bool:
    """Let the projectile of a spell fly. `source`: 0 left hand, 1 right hand, 2 neither.

    Needs powerofthree's Papyrus Extender.
    """
    forms = papyrus_form(int(actor_id)), papyrus_form(int(spell_id))
    return (await _po3("LaunchSpell", *forms, int(source)))[0]


async def conditions_met(form_id: int, subject_id: int, target_id: int) -> bool | None:
    """Do the conditions of a spell, potion, enchantment or magic effect hold for these two now?

    The mod promises nothing for other forms. An idle was tried once and gave False, which proves
    nothing: do not rely on it there. Needs powerofthree's Papyrus Extender.
    """
    forms = (papyrus_form(int(i)) for i in (form_id, subject_id, target_id))
    ok, result = await _po3("EvaluateConditionList", *forms)
    return bool(result) if ok else None


async def _menu(name: str) -> Any | None:
    """A window of UIExtensions, emptied, or None without the mod."""
    try:
        form = await script(_UI).GetMenu(name, True)
    except RuntimeError as exc:
        get_backend().log_error(f"{name}: {exc}")
        return None
    form_id = int(form.get("form_id", 0)) if isinstance(form, dict) else int(form or 0)
    if not form_id:
        get_backend().log_error(f"{name}: UIExtensions is not installed")
        return None
    return bind(form_id, name)


async def _pick(rows: Sequence[str]) -> int | None:
    menu = await _menu("UIListMenu")
    if menu is None:
        return None
    for row in rows:
        # The menu glues the parts of a row together with ";;"
        await menu.AddEntryItem(row.replace(";;", "; ;"), -1, -1, False)
    await menu.OpenMenu(None, None)
    index = await menu.GetResultInt()
    return int(index) if index is not None and 0 <= int(index) < len(rows) else None


async def choose(options: Sequence[str]) -> int | None:
    """Pick from a scrolling list. Returns the number from 0, or None for Esc.

    More than 128 options come in pages, with rows "<<< 1/3" and ">>> 3/3" to turn them. For a
    short question use `spf.ask`, which needs no mod. Needs UIExtensions.
    """
    rows = [str(option) for option in options]
    if len(rows) <= _ROWS:
        return await _pick(rows) if rows else None
    size = _ROWS - 2
    pages, page = math.ceil(len(rows) / size), 0
    while True:
        start = page * size
        back = [f"<<< {page}/{pages}"] if page else []
        onward = [f">>> {page + 2}/{pages}"] if page + 1 < pages else []
        shown = rows[start : start + size]
        picked = await _pick([*back, *shown, *onward])
        if picked is None:
            return None
        picked -= len(back)
        if 0 <= picked < len(shown):
            return start + picked
        page += 1 if picked >= 0 else -1


async def ask_text(text: str = "") -> str | None:
    """Let the player type a line; `text` stands there already. None for Esc or an empty line.

    Needs UIExtensions.
    """
    menu = await _menu("UITextEntryMenu")
    if menu is None:
        return None
    if text:
        await menu.SetPropertyString("text", str(text))
    await menu.OpenMenu(None, None)
    result = await menu.GetResultString()
    return str(result) if result else None
