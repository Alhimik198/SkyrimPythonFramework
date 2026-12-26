"""Things on their way: move_item and drop_item."""

from __future__ import annotations

from typing import Any

import spf

SWORD, KEY, CHEST = 0x12EB7, 0x500, 0x900


def _bag(mock: Any) -> None:
    mock.inventories[spf.PLAYER_FORM_ID] = [
        {
            "form_id": SWORD,
            "name": "Sword",
            "count": 2,
            "worn": True,
            "value": 25,
            "is_favorite": True,
        },
        {"form_id": KEY, "name": "Key", "count": 1, "is_quest": True},
    ]
    mock.inventories[CHEST] = []


def test_moves_no_more_than_there_is(isolated_spf_runtime: Any) -> None:
    _bag(isolated_spf_runtime)
    assert spf.move_item(spf.PLAYER_FORM_ID, CHEST, SWORD, 5) == 2
    (there,) = spf.get_inventory(CHEST) or []
    assert (there.count, there.worn, there.value, there.is_favorite) == (2, False, 25, True)


def test_quest_items_stay(isolated_spf_runtime: Any) -> None:
    _bag(isolated_spf_runtime)
    assert spf.move_item(spf.PLAYER_FORM_ID, CHEST, KEY) == 0
    assert spf.drop_item(KEY) == 0
    assert (spf.get_inventory() or [])[1].is_quest


def test_player_drops(isolated_spf_runtime: Any) -> None:
    _bag(isolated_spf_runtime)
    assert spf.player.drop(SWORD)
    assert not spf.player.drop(0x777)
    assert spf.move_item(spf.PLAYER_FORM_ID, CHEST, SWORD, 0) == 0
