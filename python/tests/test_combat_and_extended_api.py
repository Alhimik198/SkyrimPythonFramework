from __future__ import annotations

import json

import spf
from spf import runtime_loop


def test_combat_rules_and_extended_apis(isolated_spf_runtime) -> None:
    isolated_spf_runtime.actors_extended[0x14] = {
        "valid": True,
        "form_id": 0x14,
        "race_form_id": 0x13746,
        "race_editor_id": "NordRace",
        "race_name": "Nord",
        "combat_target_form_id": 0xABC,
        "current_package_form_id": 0xDEF,
        "current_package_editor_id": "DefaultSandbox",
        "keywords": ["ActorTypeNPC"],
        "factions": [
            {"form_id": 0x1C, "editor_id": "CompanionsFaction", "name": "Companions", "rank": 2}
        ],
        "active_effects": [
            {
                "base_effect_form_id": 0x12F,
                "base_effect_editor_id": "HealEffect",
                "name": "Restore Health",
                "spell_form_id": 0x12C,
                "magnitude": 15.0,
                "duration": 5.0,
                "elapsed_seconds": 1.0,
                "inactive": False,
                "dispelled": False,
            }
        ],
    }
    isolated_spf_runtime.perks.add((0x14, 0xBEEF))
    isolated_spf_runtime.keywords.add((0x14, "ActorTypeNPC"))
    isolated_spf_runtime.detection_levels[(0xABC, 0x14)] = 35
    isolated_spf_runtime.nearby_refs = [
        {
            "form_id": 0x201,
            "stable_key": "Skyrim.esm|0x201",
            "name": "Bandit",
            "editor_id": "EncBandit",
            "form_type": 62,
            "is_actor": True,
            "is_dead": False,
            "distance": 420.0,
            "pos": {"x": 10.0, "y": 20.0, "z": 0.0},
        },
        {
            "form_id": 0x202,
            "stable_key": "Skyrim.esm|0x202",
            "name": "Chest",
            "editor_id": "TreasureChest",
            "form_type": 28,
            "is_actor": False,
            "is_dead": False,
            "distance": 150.0,
            "pos": {"x": 2.0, "y": 3.0, "z": 0.0},
        },
    ]

    ext = spf.get_actor_extended()
    assert ext is not None and ext.race_name == "Nord"
    assert ext.factions[0].rank == 2
    assert ext.active_effects[0].base_effect_editor_id == "HealEffect"
    assert spf.has_perk(0x14, 0xBEEF) is True
    assert spf.has_keyword(0x14, "ActorTypeNPC") is True
    assert spf.get_detection_level(0xABC, 0x14) == 35

    actors_near = spf.get_references_in_range(0x14, 500.0, actors_only=True)
    assert actors_near is not None and len(actors_near) == 1 and actors_near[0].form_id == 0x201

    assert spf.add_spell(0x14, 0x12F42) is True
    assert spf.has_spell(0x14, 0x12F42) is True
    assert spf.cast_spell(0x14, 0x12F42, 0x201) is True
    assert spf.dispel_spell(0x14, 0x12F42) is True
    assert spf.remove_spell(0x14, 0x12F42) is True
    assert spf.equip_item(0x14, 0x139B9, force=True) is True
    assert spf.unequip_item(0x14, 0x139B9, silent=True) is True
    assert spf.equip_spell(0x14, 0x12F42) is True
    assert spf.equip_shout(0x14, 0x13E07) is True

    assert spf.set_graph_var_float(0x14, "SpeedSampled", 220.5) is True
    assert spf.get_graph_var_float(0x14, "SpeedSampled") == 220.5
    assert spf.send_animation_event(0x14, "attackStart") is True

    spf.add_damage_rule("ward", target_player_only=True, multiplier=0.5, flat_delta=-5.0)
    rules = spf.list_damage_rules()
    assert len(rules) == 1 and rules[0].id == "ward"
    assert spf.remove_damage_rule("ward") is True
    spf.clear_damage_rules()
    assert spf.list_damage_rules() == []


def test_papyrus_future_and_control_events(tmp_path, isolated_spf_runtime) -> None:
    runtime_loop.bootstrap(str(tmp_path / "scripts"))
    resolved: list[tuple[bool, object]] = []

    fut = spf.call_papyrus_static("Game", "GetFormFromFile", 0x0F, "Skyrim.esm")
    fut.add_done_callback(lambda f: resolved.append((f.ok, f.result)))
    assert fut.done is False

    batch = json.dumps(
        [
            {
                "name": "papyrus_call_result",
                "source": "papyrus",
                "timestamp_ms": 1,
                "session_gen": 1,
                "payload": {"call_id": fut.call_id, "ok": True, "value": 42},
            },
            {
                "name": "_spf_eval",
                "source": "ui",
                "timestamp_ms": 2,
                "session_gen": 1,
                "payload": {"code": "1 + 2 + 3"},
            },
        ]
    )
    runtime_loop.tick(batch, [], 10.0)
    assert fut.done is True and fut.ok is True and fut.result == 42
    assert resolved == [(True, 42)]
    assert any("=> 6" in d["message"] for d in isolated_spf_runtime.diagnostics)

    fut2 = spf.call_papyrus_method(
        0x14,
        "Actor",
        "TestArrays",
        [1, 2, 3],
        spf.papyrus_array("Form", [spf.papyrus_form(0x0F), spf.papyrus_form(0x14)]),
    )
    assert fut2.dispatched is True
    last_call = isolated_spf_runtime.papyrus_calls[-1]
    assert last_call[0] == "method" and last_call[1] == 0x14 and last_call[2] == "Actor"
    parsed_args = json.loads(last_call[4])
    assert parsed_args[0] == [1, 2, 3]
    assert parsed_args[1] == {"array_type": "Form", "values": [{"form_id": 15}, {"form_id": 20}]}
    runtime_loop.shutdown()


def test_game_api_v3_positioning_dialogue_and_quests(isolated_spf_runtime) -> None:
    spawned = spf.place_at_me(0x13135, anchor_id=0x14, force_persist=True)
    assert spawned is not None and spawned.form_id == 0xFF001000

    assert spf.set_position(spawned.form_id, 10.0, 20.0, 30.0) is True
    assert spf.set_angle(spawned.form_id, 0.0, 0.0, 1.5) is True
    assert spf.move_to(spawned.form_id, 0x14, offset_z=64.0) is True
    assert spf.set_scale(spawned.form_id, 1.25) is True
    assert spf.set_disabled(spawned.form_id, True) is True
    assert spf.set_disabled(0x14, True) is False
    assert spf.delete_reference(spawned.form_id) is True
    assert spf.delete_reference(0x14) is False

    assert spf.evaluate_package(0x201, immediate=True, reset_ai=False) is True
    assert spf.start_combat(0x201, 0x202) is True
    assert spf.stop_combat(0x201) is True

    tr_fut = spf.translate_to(spawned.form_id, 100.0, 200.0, 300.0, speed=150.0)
    assert tr_fut.dispatched is True
    stop_fut = spf.stop_translation(spawned.form_id)
    assert stop_fut.dispatched is True

    isolated_spf_runtime.dialogue_speaker = {
        "form_id": 0x401,
        "stable_key": "Skyrim.esm|0x000401",
        "name": "Balgruuf",
        "editor_id": "JarlBalgruuf",
        "form_type": 62,
        "is_actor": True,
        "is_dead": False,
        "distance": 120.0,
        "pos": {"x": 1.0, "y": 2.0, "z": 3.0},
    }
    assert spf.is_in_dialogue_with_player() is True
    assert spf.is_in_dialogue_with_player(0x401) is True
    assert spf.is_in_dialogue_with_player(0x999) is False
    speaker = spf.get_dialogue_speaker()
    assert speaker is not None and speaker.form_id == 0x401

    isolated_spf_runtime.quests[0x5000] = {
        "valid": True,
        "form_id": 0x5000,
        "stable_key": "Skyrim.esm|0x005000",
        "editor_id": "MQ101",
        "name": "Unbound",
        "current_stage": 20,
        "is_running": True,
        "is_enabled": True,
        "is_completed": False,
        "is_active": True,
        "is_starting": False,
        "is_stopping": False,
        "is_stopped": False,
        "executed_stages": [10, 20],
        "objectives": [
            {"index": 10, "state": 1, "state_name": "displayed", "display_text": "Escape Helgen"}
        ],
        "aliases": [{"alias_id": 1, "name": "Ralof", "type": "Ref", "ref_form_id": 0x2BF9E}],
    }
    isolated_spf_runtime.quest_alias_refs[(0x5000, "ralof")] = isolated_spf_runtime.dialogue_speaker
    isolated_spf_runtime.quest_alias_refs[(0x5000, 1)] = isolated_spf_runtime.dialogue_speaker

    q = spf.get_quest(0x5000)
    assert q is not None and q.current_stage == 20 and q.objectives[0].state_name == "displayed"
    assert spf.is_quest_stage_done(0x5000, 20) is True
    assert spf.is_quest_stage_done(0x5000, 30) is False

    ref_by_name = spf.get_quest_alias_ref(0x5000, "Ralof")
    ref_by_id = spf.get_quest_alias_ref(0x5000, 1)
    assert ref_by_name is not None and ref_by_id is not None and ref_by_name.form_id == 0x401

    assert spf.start_quest(0x5000) is True
    assert spf.stop_quest(0x5000) is True
    assert spf.reset_quest(0x5000) is True
    assert spf.force_ref_into_alias(0x5000, "Ralof", 0x401) is True

    assert spf.set_quest_stage(0x5000, 30).dispatched is True
    assert spf.set_quest_objective_displayed(0x5000, 10, True).dispatched is True
    assert spf.set_quest_objective_completed(0x5000, 10, True).dispatched is True
    assert spf.set_quest_objective_failed(0x5000, 20, True).dispatched is True
