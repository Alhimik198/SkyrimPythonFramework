from __future__ import annotations

import importlib.util
import sys
from pathlib import Path
from typing import Any

import pytest

import spf


def _load_sos_module(monkeypatch: pytest.MonkeyPatch, fake_clock: list[float]) -> Any:
    mod_path = (
        Path(__file__).resolve().parents[1]
        / "examples"
        / "scared_of_shootings"
        / "main.py"
    )
    spec = importlib.util.spec_from_file_location("spf_test_scared_of_shootings", mod_path)
    assert spec is not None and spec.loader is not None
    mod = importlib.util.module_from_spec(spec)
    monkeypatch.setitem(sys.modules, spec.name, mod)
    spec.loader.exec_module(mod)
    monkeypatch.setattr(mod, "_now_fn", lambda: fake_clock[0])
    mod.on_load()
    return mod


def _setup_sos_scene(
    backend: Any,
    *,
    npc_id: int = 0x501,
    npc_name: str = "Guard",
    npc_level: int = 10,
    player_level: int = 10,
    confidence: float = 2.0,
    attack_state: int = spf.ATTACK_STATE_BOW_DRAWN,
    sit_sleep_state: int = spf.SIT_SLEEP_NORMAL,
    furniture_base_id: int = 0,
    teammate: bool = False,
    hostile: bool = False,
    has_los: bool = True,
    detection: int = 10,
    relationship_rank: int = 0,
    has_actor_type_npc: bool = True,
) -> None:
    backend.player = {
        "form_id": spf.PLAYER_FORM_ID,
        "level": player_level,
        "is_player": True,
        "is_dead": False,
        "is_in_combat": False,
        "attack_state": attack_state,
    }
    backend.crosshair_ref = {
        "form_id": npc_id,
        "name": npc_name,
        "is_actor": True,
        "is_dead": False,
        "distance": 350.0,
    }
    backend.actors[npc_id] = {
        "form_id": npc_id,
        "name": npc_name,
        "level": npc_level,
        "is_dead": False,
        "is_in_combat": False,
        "is_player_teammate": teammate,
        "sit_sleep_state": sit_sleep_state,
        "is_weapon_drawn": False,
    }
    backend.actors_extended[npc_id] = {
        "valid": True,
        "form_id": npc_id,
        "occupied_furniture_base_id": furniture_base_id,
    }
    backend.actor_values[(npc_id, "confidence")] = {
        "valid": True,
        "name": "Confidence",
        "current": confidence,
        "base": confidence,
        "permanent": confidence,
        "max": confidence,
    }
    if has_actor_type_npc:
        backend.keywords.add((npc_id, "ActorTypeNPC"))
    else:
        backend.keywords.discard((npc_id, "ActorTypeNPC"))
    backend.line_of_sight[(npc_id, spf.PLAYER_FORM_ID)] = has_los
    backend.detection_levels[(npc_id, spf.PLAYER_FORM_ID)] = detection
    backend.relationship_ranks[(npc_id, spf.PLAYER_FORM_ID)] = relationship_rank
    backend.hostility[(npc_id, spf.PLAYER_FORM_ID)] = hostile


def test_v5_snapshot_fields_and_backward_compat() -> None:
    minimal_actor = spf.ActorSnapshot.from_dict({"form_id": 0x14, "name": "Hero"})
    assert minimal_actor.attack_state == 0
    assert minimal_actor.is_weapon_drawn is False
    assert minimal_actor.is_player_teammate is False

    full_actor = spf.ActorSnapshot.from_dict(
        {
            "form_id": 0x14,
            "base_form_id": 0x07,
            "attack_state": spf.ATTACK_STATE_BOW_DRAWN,
            "sit_sleep_state": spf.SIT_SLEEP_SITTING,
            "is_weapon_drawn": True,
            "is_guard": True,
            "is_player_teammate": False,
        }
    )
    assert full_actor.base_form_id == 0x07
    assert full_actor.attack_state == spf.ATTACK_STATE_BOW_DRAWN
    assert full_actor.sit_sleep_state == spf.SIT_SLEEP_SITTING
    assert full_actor.is_weapon_drawn is True
    assert full_actor.is_guard is True

    ext = spf.ActorExtendedSnapshot.from_dict(
        {
            "valid": True,
            "form_id": 0x501,
            "occupied_furniture_base_id": 0x000A19DF,
            "crime_faction_form_id": 0x000267EA,
            "equipped_right_form_id": 0x00013985,
            "is_movement_blocked": True,
        }
    )
    assert ext.occupied_furniture_base_id == 0x000A19DF
    assert ext.crime_faction_form_id == 0x000267EA
    assert ext.equipped_right_form_id == 0x00013985
    assert ext.is_movement_blocked is True

    nref = spf.NearbyRefSnapshot.from_dict(
        {"form_id": 0x700, "base_form_id": 0x000A19DF, "is_locked": True, "is_3d_loaded": True}
    )
    assert nref.base_form_id == 0x000A19DF
    assert nref.is_locked is True
    assert nref.is_3d_loaded is True

    world = spf.WorldSnapshot.from_dict(
        {"valid": True, "is_interior": True, "location_form_id": 0x1234, "location_name": "Tavern"}
    )
    assert world.is_interior is True
    assert world.location_form_id == 0x1234
    assert world.location_name == "Tavern"

    ref_det = spf.RefDetailsSnapshot.from_dict(
        {
            "valid": True,
            "form_id": 0x900,
            "base_form_id": 0x200,
            "lock_level": 75,
            "is_locked": True,
        }
    )
    assert ref_det.valid is True
    assert ref_det.lock_level == 75

    crime = spf.CrimeGoldSnapshot.from_dict(
        {"valid": True, "faction_form_id": 0x10, "total": 1040, "violent": 1000, "non_violent": 40}
    )
    assert crime.total == 1040 and crime.violent == 1000

    p_extra = spf.PlayerExtraSnapshot.from_dict(
        {"valid": True, "is_god_mode": True, "is_grabbing": True, "grabbed_ref_form_id": 0x444}
    )
    assert p_extra.is_god_mode is True and p_extra.grabbed_ref_form_id == 0x444


def test_game_api_v5_wrappers_and_papyrus_helpers(isolated_spf_runtime) -> None:
    b = isolated_spf_runtime
    b.line_of_sight[(0x501, 0x14)] = True
    b.hostility[(0x501, 0x14)] = False
    b.relationship_ranks[(0x501, 0x14)] = 1
    b.faction_reactions[(0x501, 0x14)] = spf.FACTION_REACTION_FRIEND
    b.heading_angles[(0x501, 0x14)] = -22.5
    b.distances[(0x501, 0x14)] = 320.0
    b.mgef_keywords.add((0x501, "MagicCloak"))
    b.ref_details[0x800] = {
        "valid": True,
        "form_id": 0x800,
        "base_form_id": 0x900,
        "is_locked": True,
        "lock_level": 50,
    }
    b.quest_alias_refs[(0x777, 1)] = {"form_id": 0x501}

    assert spf.has_line_of_sight(0x501, 0x14) is True
    assert spf.is_hostile_to_actor(0x501, 0x14) is False
    assert spf.get_relationship_rank(0x501, 0x14) == 1
    assert spf.get_faction_reaction(0x501, 0x14) == spf.FACTION_REACTION_FRIEND
    assert spf.get_heading_angle(0x501, 0x14, abs_angle=True) == 22.5
    assert spf.get_distance(0x501, 0x14) == 320.0
    assert spf.has_magic_effect_with_keyword(0x501, "MagicCloak") is True
    assert spf.get_ref_details(0x800) is not None
    assert spf.add_form_to_list(0x400, 0x501) is True
    assert spf.form_list_has_form(0x400, 0x501) is True
    assert len(spf.get_form_list(0x400) or []) == 1

    assert spf.set_crime_gold(0x267EA, 500) is True
    assert spf.mod_crime_gold(0x267EA, 1000, violent=True) is True
    cg = spf.get_crime_gold(0x267EA)
    assert cg is not None and cg.total == 1500
    assert spf.clear_all_crime_gold(0x267EA) is True
    assert spf.get_crime_gold(0x267EA).total == 0

    assert spf.set_god_mode(True) is True
    pe = spf.get_player_extra()
    assert pe is not None and pe.is_god_mode is True

    assert spf.initiate_flee(0x501, 0x14, flee_from_dist=600.0, flee_to_dist=1200.0) is True
    assert spf.set_run_once_package(0x501, 0x197F1) is True
    assert spf.put_created_package(0x501, 0x197F1) is True
    assert spf.end_interrupt_package(0x501) is True
    assert spf.stop_alarm_on_actor(0x501) is True
    assert spf.set_headtrack_target(0x501, 0x14) is True
    assert spf.clear_headtrack_target(0x501) is True
    assert spf.draw_weapon(0x501, True) is True
    assert spf.set_dont_move(0x501, True) is True
    assert spf.set_expression(0x501, spf.EXPRESSION_FEAR, 0.9) is True
    assert spf.clear_expression_override(0x501) is True
    assert spf.clear_quest_alias(0x777, alias_id=1) is True
    assert spf.get_quest_alias_ref(0x777, 1) is None
    assert spf.set_lock(0x800, False) is True
    assert spf.get_ref_details(0x800).is_locked is False
    assert spf.play_sound(0xABC, 0x501) is True

    fut_say = spf.say_topic(0x501, 0x0003F501)
    fut_alarm = spf.send_assault_alarm(0x501)
    assert fut_say.dispatched and fut_alarm.dispatched
    method_calls = [c for c in b.papyrus_calls if c[0] == "method"]
    assert method_calls[-2][:4] == ("method", 0x501, "ObjectReference", "Say")
    assert method_calls[-1][:4] == ("method", 0x501, "Actor", "SendAssaultAlarm")


def test_decide_reaction_tiers() -> None:
    from examples.scared_of_shootings.main import decide_reaction

    cases = [
        (0, 0, True, 10, 10, "say"),
        (0, 1, True, 10, 10, "flee"),
        (1, 1, True, 10, 10, "say"),
        (1, 2, True, 10, 10, "flee"),
        (2, 6, True, 5, 10, "flee"),
        (2, 6, True, 15, 10, "warn"),
        (3, 6, True, 1, 50, "warn"),
        (3, 10, True, 1, 50, "alarm"),
        (0, 12, False, 1, 50, "say"),
    ]
    for conf, cnt, can_move, npc_lvl, pl_lvl, expected in cases:
        got = decide_reaction(
            confidence=conf,
            count=cnt,
            can_move=can_move,
            npc_level=npc_lvl,
            player_level=pl_lvl,
        )
        assert got == expected


def test_sos_coward_flee_grace_and_bow_release_cleanup(
    isolated_spf_runtime, monkeypatch: pytest.MonkeyPatch
) -> None:
    clock = [0.0]
    mod = _load_sos_module(monkeypatch, clock)
    _setup_sos_scene(isolated_spf_runtime, confidence=0.0)

    # First tick triggers Say immediately even at t=0.0
    mod.tick(0.25)
    assert ("set_dont_move", (0x501, True)) in isolated_spf_runtime.mutations
    assert (
        "set_headtrack_target",
        (0x501, 0x14, spf.HEADTRACK_SCRIPT),
    ) in isolated_spf_runtime.mutations
    assert any(c[2:4] == ("ObjectReference", "Say") for c in isolated_spf_runtime.papyrus_calls)

    # Advance past 1.0s -> confidence 0 escalates to flee
    for _step in range(4):
        clock[0] += 0.25
        mod.tick(0.25)
    assert any(m[0] == "initiate_flee" and m[1][0] == 0x501 for m in isolated_spf_runtime.mutations)

    # Fleeing NPC leaves crosshair while bow stays drawn -> grace keeps flee active for < 2.5s
    isolated_spf_runtime.crosshair_ref = None
    clock[0] += 0.5
    mod.tick(0.5)
    assert ("end_interrupt_package", (0x501, False)) not in isolated_spf_runtime.mutations

    # Release bow event -> stops flee immediately
    spf.bus.dispatch(
        spf.EventContext(
            name="actor_action",
            source="skse",
            timestamp_ms=0,
            session_gen=1,
            payload={"actor_is_player": True, "action_name": "bow_release"},
        )
    )
    assert ("end_interrupt_package", (0x501, False)) in isolated_spf_runtime.mutations
    assert ("set_dont_move", (0x501, False)) in isolated_spf_runtime.mutations
    mod.on_unload()


def test_sos_brave_warn_alarm_and_weapon_sheathe(
    isolated_spf_runtime, monkeypatch: pytest.MonkeyPatch
) -> None:
    clock = [10.0]
    mod = _load_sos_module(monkeypatch, clock)
    _setup_sos_scene(isolated_spf_runtime, confidence=3.0)

    # Aim 6.0s -> Warn + DrawWeapon
    for _ in range(25):
        clock[0] += 0.25
        mod.tick(0.25)
    assert ("draw_weapon", (0x501, True)) in isolated_spf_runtime.mutations

    # Aim past 10.0s -> SendAssaultAlarm
    for _ in range(16):
        clock[0] += 0.25
        mod.tick(0.25)
    assert any(
        c[0] == "method" and c[1] == 0x501 and c[3] == "SendAssaultAlarm"
        for c in isolated_spf_runtime.papyrus_calls
    )

    # Lower bow -> sheathes weapon we drew and releases locks on unload
    isolated_spf_runtime.player["attack_state"] = spf.ATTACK_STATE_NONE
    mod.tick(0.25)
    assert ("draw_weapon", (0x501, False)) in isolated_spf_runtime.mutations
    mod.on_unload()


def test_sos_restrained_filters_and_aim_reset(
    isolated_spf_runtime, monkeypatch: pytest.MonkeyPatch
) -> None:
    clock = [100.0]
    mod = _load_sos_module(monkeypatch, clock)

    # Bound captive furniture -> stays in Say even after > 10s
    _setup_sos_scene(
        isolated_spf_runtime,
        confidence=0.0,
        sit_sleep_state=spf.SIT_SLEEP_SITTING,
        furniture_base_id=0x000A19DF,
    )
    for _ in range(45):
        clock[0] += 0.25
        mod.tick(0.25)
    assert not any(m[0] == "initiate_flee" for m in isolated_spf_runtime.mutations)
    assert not any(
        m[0] == "set_dont_move" and m[1][1] is True for m in isolated_spf_runtime.mutations
    )

    # Filtered targets: teammate, hostile, no LOS, undetected, friendly(rank>=2), no ActorTypeNPC
    for override in (
        {"teammate": True},
        {"hostile": True},
        {"has_los": False},
        {"detection": 0},
        {"relationship_rank": 2},
        {"has_actor_type_npc": False},
    ):
        isolated_spf_runtime.mutations.clear()
        isolated_spf_runtime.papyrus_calls.clear()
        _setup_sos_scene(isolated_spf_runtime, confidence=0.0, **override)
        mod.tick(0.25)
        assert isolated_spf_runtime.papyrus_calls == []

    # Aim-away resets count so re-aiming does not carry old escalation
    isolated_spf_runtime.mutations.clear()
    _setup_sos_scene(isolated_spf_runtime, confidence=1.0)
    mod.tick(0.25)  # t=0.0 (say)
    clock[0] += 0.75
    mod.tick(0.75)  # aim_elapsed=0.75 (still say)
    isolated_spf_runtime.crosshair_ref = None
    mod.tick(0.25)  # resets _active
    _setup_sos_scene(isolated_spf_runtime, confidence=1.0)
    isolated_spf_runtime.mutations.clear()
    mod.tick(0.25)  # fresh target -> count=0 (say, NOT flee)
    assert not any(m[0] == "initiate_flee" for m in isolated_spf_runtime.mutations)
    mod.on_unload()
