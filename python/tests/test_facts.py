"""spf.facts: relations, shops and settings."""

from __future__ import annotations

import spf


def test_relations_and_shop_hours(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    bond = {"base_form_id": 0x1234, "kind": "wife", "is_family": True, "rank": 4}
    mock.relations[0x501] = [bond]
    assert spf.get_relations(0x501) == [spf.Relation(0x1234, "wife", True, 4)]
    assert spf.get_vendor(0x501) is None

    def shop(opens: int, closes: int) -> spf.Vendor:
        return spf.Vendor(1, 2, opens, closes, False)

    assert shop(8, 20).is_open(8.0) and not shop(8, 20).is_open(20.0)
    assert shop(20, 4).is_open(23.0) and shop(20, 4).is_open(1.0) and not shop(20, 4).is_open(12.0)
    assert shop(0, 0).is_open(3.0)


def test_settings(isolated_spf_runtime) -> None:
    isolated_spf_runtime.settings["fJumpHeightMin"] = 76.0
    assert spf.set_game_setting("fJumpHeightMin", 100)
    assert spf.get_game_setting("fJumpHeightMin") == 100.0
    assert not spf.set_game_setting("fNoSuch", 1) and spf.get_ini_setting("sNo:General") is None
