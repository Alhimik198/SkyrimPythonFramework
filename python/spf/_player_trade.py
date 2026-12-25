"""Part of spf.player. Bags, containers and traders."""

from __future__ import annotations

import time
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend
from spf._player_ui import (
    _pick,
    _wait,
    call_menu,
    get_menu_value,
    get_ui,
    invoke_menu,
    set_menu_value,
)
from spf._player_walk import use
from spf.api import call_papyrus_method, equip_item, get_inventory, papyrus_form
from spf.plugins import invoke_plugin_command
from spf.types import PLAYER_FORM_ID

_PRICES = (  # of the item under the cursor: SkyUI and its kin, then the game's own menu
    "_root.Menu_mc.itemCard.itemInfo.value",
    "_root.Menu_mc.ItemCard_mc.itemInfo.value",
)
_ELERIUM = "EleriumInventoryMenu"  # EleriumUI shows its own window instead of the game's
_ELERIUM_MODES = {
    "InventoryMenu": ("bag",),
    "ContainerMenu": ("container", "pickpocket", "follower"),
    "BarterMenu": ("barter",),
    "GiftMenu": ("gift_give", "gift_take"),
}


# -- Things ----------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class MenuItem:
    """A line of an item menu. `owner_id` tells whose it is: the player's or the other side's."""

    index: int
    form_id: int
    name: str
    count: int
    is_equipped: bool
    owner_id: int


def get_menu_items(menu: str = "InventoryMenu") -> list[MenuItem] | None:
    """Items of the open "InventoryMenu", "ContainerMenu", "BarterMenu" or "GiftMenu".

    The names stay the same when EleriumUI shows its own window instead.
    """
    if _is_elerium():
        lines = _elerium_items(menu)
        return None if lines is None else [line for line, _ in lines]
    raw = get_backend().player_menu_items(str(menu))
    return None if raw is None else [MenuItem(**item) for item in raw]


def select_menu_item(menu: str, index: int) -> bool:
    """Put the cursor of an item menu on a line, by its `index`."""
    return bool(get_backend().player_menu_select(str(menu), int(index)))


def _is_elerium() -> bool:
    ui = get_ui()
    return ui is not None and ui.is_open(_ELERIUM)


def _elerium(command: str, **args: Any) -> dict[str, Any] | None:
    """A command of EleriumUI, or None when it refused. The reason goes to the log."""
    try:
        return invoke_plugin_command("EleriumUI", command, args)
    except RuntimeError as error:
        get_backend().log_info(f"[player] {error}")
        return None


def _elerium_items(menu: str) -> list[tuple[MenuItem, int]] | None:
    """Items of EleriumUI's window, each with the number that tells copies apart."""
    state = _elerium("state")
    if state is None or state.get("mode") not in _ELERIUM_MODES.get(menu, ()):
        return None
    other = int(state.get("container_id") or state.get("merchant_id") or 0)
    sides = [("bag", PLAYER_FORM_ID)]
    if menu != "InventoryMenu":
        sides.insert(0, ("other", other))
    found: list[tuple[MenuItem, int]] = []
    seen: set[tuple[int, int, int]] = set()  # the list may shift between two pages
    for side, owner in sides:
        offset: int | None = 0
        while offset is not None:
            page = _elerium("items", side=side, offset=offset, limit=100)
            if page is None:
                return None
            for raw in page["items"]:
                key = (owner, int(raw["form_id"]), int(raw["sig"]))
                if key in seen:
                    continue
                seen.add(key)
                line = MenuItem(
                    index=len(found),
                    form_id=int(raw["form_id"]),
                    name=raw["name"],
                    count=int(raw["count"]),
                    is_equipped=bool(raw["worn"]),
                    owner_id=owner,
                )
                found.append((line, int(raw["sig"])))
            offset = page.get("next_offset")
    return found


def _elerium_move(menu: str, command: str, item: int | str, count: int, mine: bool) -> bool:
    lines = _elerium_items(menu) or []
    line = _find_in([line for line, _ in lines], item, mine)
    if line is None:
        return False
    amount = min(count, line.count)
    done = _elerium(command, form_id=line.form_id, sig=lines[line.index][1], count=amount)
    return done is not None and done.get("moved") != 0


async def _opened(menu: str, timeout: float = 5.0) -> bool:
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if get_menu_items(menu) is not None:
            await _wait(0.4)  # the list is laid out, and another mod's window has taken over
            if get_menu_items(menu) is not None:
                return True
        await _wait(0.15)
    return False


def open_container(ref: int) -> bool:
    """Show what a container, a body or an NPC carries, from any distance. Nothing is stolen."""
    return bool(get_backend().player_open_container(int(ref)))


def open_barter(merchant: int) -> bool:
    """Show the trade window of an NPC that is a merchant."""
    return bool(get_backend().player_open_barter(int(merchant)))


def _find_in(items: Sequence[MenuItem], item: int | str, mine: bool) -> MenuItem | None:
    lines = [i for i in items if (i.owner_id == PLAYER_FORM_ID) == mine and i.count > 0]
    if isinstance(item, int):
        return next((line for line in lines if line.form_id == item), None)
    index = _pick([line.name for line in lines], item)
    return lines[index] if index >= 0 else None


def use_item(item_id: int) -> bool:
    """Eat, drink, read or put on an item the player carries."""
    return equip_item(PLAYER_FORM_ID, item_id)


def drop(item_id: int, count: int = 1) -> bool:
    """Drop an item from the player's inventory to the ground."""
    held = sum(i.count for i in get_inventory(PLAYER_FORM_ID) or () if i.form_id == item_id)
    if held < count:
        return False
    call_papyrus_method(
        PLAYER_FORM_ID, "ObjectReference", "DropObject", papyrus_form(item_id), count
    )
    return True


async def loot(ref: int | str, *, timeout: float = 60.0) -> bool:
    """Walk to a container or a body and open it as the player does. Then `take`."""
    return bool(await use(ref, timeout=timeout)) and await _opened("ContainerMenu")


async def _choose(menu: str, item: int | str, mine: bool) -> MenuItem | None:
    """Put the cursor on an item of one side, switching to the tab of that side."""
    lists = "_root.Menu_mc.inventoryLists."
    tab = 1.0 if mine else 0.0
    if get_menu_value(menu, lists + "categoryList.activeSegment") not in (None, tab):
        set_menu_value(menu, lists + "tabBar.activeTab", tab)
        set_menu_value(menu, lists + "categoryList.activeSegment", tab)
        invoke_menu(menu, lists + "showItemsList")
        await _wait(0.4)
    line = _find_in(get_menu_items(menu) or (), item, mine)
    if line is None or not select_menu_item(menu, line.index):
        return None
    return line


async def _transfer(item: int | str, count: int, taking: bool) -> bool:
    if _is_elerium():
        return _elerium_move(
            "ContainerMenu", "take" if taking else "store", item, count, not taking
        )
    line = await _choose("ContainerMenu", item, mine=not taking)
    if line is None:
        return False
    await _wait(0.15)
    done = call_menu("ContainerMenu", "ItemTransfer", float(min(count, line.count)), taking)
    await _wait(0.3)
    return done


async def take(item: int | str, count: int = 1) -> bool:
    """Take an item out of the open container, by FormID or by a part of its name."""
    return await _transfer(item, count, True)


async def put(item: int | str, count: int = 1) -> bool:
    """Put an item of the player into the open container."""
    return await _transfer(item, count, False)


async def _trade(item: int | str, count: int, buying: bool) -> bool:
    if _is_elerium():
        return _elerium_move("BarterMenu", "buy" if buying else "sell", item, count, not buying)
    line = await _choose("BarterMenu", item, mine=not buying)
    if line is None:
        return False
    await _wait(0.4)  # the menu asks for the price itself
    values = (get_menu_value("BarterMenu", path) for path in _PRICES)
    price = next((v for v in values if isinstance(v, int | float)), None)
    if price is None:
        return False
    amount = float(min(count, line.count))
    done = call_menu("BarterMenu", "ItemSelect", amount, float(price), buying)
    await _wait(0.4)
    return done


async def buy(item: int | str, count: int = 1) -> bool:
    """Buy an item in the open trade window, by FormID or by a part of its name."""
    return await _trade(item, count, True)


async def sell(item: int | str, count: int = 1) -> bool:
    """Sell an item in the open trade window, by FormID or by a part of its name."""
    return await _trade(item, count, False)
