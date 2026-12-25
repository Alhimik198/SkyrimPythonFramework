"""spf.npc_control: wrappers, name validation, ownership and release on unload."""

from __future__ import annotations

import json

import pytest

import spf
from spf._backend import module_owner_context
from spf.hot_reload import ModuleManager

NPC = 0x501


def test_package_list_edit_and_release(isolated_spf_runtime) -> None:
    isolated_spf_runtime.npc_package_lists[NPC] = [1, 2, 3]
    assert spf.insert_npc_package(NPC, 9)
    assert spf.insert_npc_package(NPC, 1, index=-1)  # already there: moved to the end
    assert [p.form_id for p in spf.get_npc_packages(NPC)] == [9, 2, 3, 1]
    assert spf.remove_npc_package(NPC, 2)
    assert spf.set_npc_packages(NPC, [7, 8])
    assert spf.release_npc(NPC, "packages")
    assert [p.form_id for p in spf.get_npc_packages(NPC)] == [1, 2, 3]
    assert spf.get_npc_packages(0x999) is None


def test_turn_to(isolated_spf_runtime) -> None:
    assert spf.turn_to(NPC, 0x14) and spf.turn_to(NPC, (1, 2, 3))
    turns = [args for name, args in isolated_spf_runtime.mutations if name == "npc_turn_to"]
    assert turns == [(NPC, 0x14, 0.0, 0.0), (NPC, 0, 1.0, 2.0)]
    isolated_spf_runtime.actors[NPC] = {"form_id": NPC}
    isolated_spf_runtime.npc_ai_states[NPC] = {"scene_id": 7}
    state = spf.get_npc_ai_state(NPC)
    assert state is not None and state.controls == ("movement",) and state.scene_id == 7


def test_ai_state_reports_controls(isolated_spf_runtime) -> None:
    isolated_spf_runtime.actors[NPC] = {"form_id": NPC}
    isolated_spf_runtime.npc_ai_states[NPC] = {
        "package": {"form_id": 5},
        "in_combat": True,
        "combat_target_id": 0x14,
        "combat_target_ids": [0x14, 6],
    }
    spf.hold_position(NPC)
    spf.pin_combat_target(NPC, 0x14)
    state = spf.get_npc_ai_state(NPC)
    assert state is not None and state.package is not None
    assert (state.package.form_id, state.in_combat, state.combat_target_ids) == (5, True, (0x14, 6))
    assert state.controls == ("movement", "target")
    spf.release_npc(NPC, "movement")
    assert spf.get_npc_ai_state(NPC).controls == ("target",)
    spf.release_npc(NPC)
    assert spf.get_npc_ai_state(NPC).controls == ()
    assert spf.get_npc_ai_state(0x999) is None


def test_masks_and_bad_names(isolated_spf_runtime) -> None:
    assert spf.deny_combat_actions(NPC, "melee", "Shout")
    assert ("npc_deny_combat_actions", (NPC, 0b1001)) in isolated_spf_runtime.mutations
    with pytest.raises(ValueError, match="dance"):
        spf.deny_combat_actions(NPC, "dance")
    with pytest.raises(ValueError):
        spf.deny_combat_actions(NPC)
    with pytest.raises(ValueError, match="legs"):
        spf.release_npc(NPC, "legs")


def test_values_and_simple_setters(isolated_spf_runtime) -> None:
    assert spf.override_actor_values(NPC, {"Aggression": 0, "SpeedMult": 130})
    assert not spf.override_actor_values(NPC, {})
    assert spf.override_package(NPC, 7)
    assert spf.follow_with_offset(NPC, 0x14, 100, follow_radius=8)
    assert not spf.follow_with_offset(NPC, NPC)
    assert spf.block_combat(NPC, 5, stop_current=False)
    assert spf.force_sneak(NPC)
    assert spf.set_voice_type(NPC, 0x13)
    assert spf.set_npc_home(NPC, 0x14)
    assert ("npc_override_actor_value", (NPC, "SpeedMult", 130.0)) in isolated_spf_runtime.mutations
    assert set(isolated_spf_runtime.npc_controls[NPC]) == {1 << b for b in (0, 2, 4, 6, 7, 8, 9)}
    assert "actions" in spf.npc_control_support()


def test_release_leaves_the_orders_of_other_modules(isolated_spf_runtime) -> None:
    with module_owner_context("other"):
        spf.follow_actor(NPC, 0x14)
    spf.force_sneak(NPC)
    spf.release_npc(NPC)
    assert isolated_spf_runtime.npc_controls[NPC] == {1 << 0: "other"}
    spf.release_npc(NPC, "package", force=True)
    assert not isolated_spf_runtime.npc_controls.get(NPC)


def test_orders(isolated_spf_runtime) -> None:
    done = isolated_spf_runtime.mutations
    assert spf.travel_to(NPC, 0x700, speed=spf.TRAVEL_RUN, timeout=60)
    assert ("npc_travel", (NPC, 0x700, 96.0, 2, False, True, 60.0)) in done
    assert spf.travel_to(NPC, (1, 2, 3), stay=True)
    assert ("npc_travel", (NPC, (1.0, 2.0, 3.0), 96.0, 0, True, True, 0.0)) in done
    assert spf.use_furniture(NPC, 0x99, timeout=30)
    assert ("npc_use_furniture", (NPC, 0x99, True, 30.0)) in done
    assert not spf.use_furniture(NPC, 0)
    assert spf.follow_actor(NPC, 0x14, 100, 300)
    assert not spf.follow_actor(NPC, NPC)
    assert spf.use_magic(NPC, 0x5AD5C)
    assert ("npc_use_magic", (NPC, 0x5AD5C, 0, 0.0)) in done
    assert spf.use_weapon(NPC, 0x99, ranged=True)
    assert ("npc_use_weapon", (NPC, 0x99, True, False, 1.0)) in done
    assert not spf.use_weapon(NPC, NPC)
    assert spf.wander(NPC)
    assert ("npc_wander", (NPC, 0, 512.0)) in done
    assert set(isolated_spf_runtime.npc_controls[NPC]) == {1 << 0}
    for bad in (0, -1, (1, 2), ()):
        with pytest.raises(ValueError):
            spf.travel_to(NPC, bad)
    with pytest.raises(ValueError):
        spf.travel_to(NPC, None)


def test_unloading_a_module_releases_only_its_controls(isolated_spf_runtime, tmp_path) -> None:
    scripts = tmp_path / "scripts"
    mod = scripts / "holder"
    mod.mkdir()
    (mod / "spf_module.json").write_text(
        json.dumps({"id": "holder", "name": "Holder", "version": "1.0", "entry": "main.py"}),
        encoding="utf-8",
    )
    (mod / "main.py").write_text(
        f"import spf\n\ndef on_load():\n    spf.hold_position({NPC})\n", encoding="utf-8"
    )
    manager = ModuleManager(scripts)
    manager.reload_all()
    with module_owner_context("other"):
        spf.force_sneak(NPC)
    assert isolated_spf_runtime.npc_controls[NPC] == {1 << 2: "holder", 1 << 6: "other"}
    manager.unload_module("holder")
    assert isolated_spf_runtime.npc_controls[NPC] == {1 << 6: "other"}
