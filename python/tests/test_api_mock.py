from __future__ import annotations

import ast
import json
from pathlib import Path

from tools.prepare_embedded_python import stage_spf_layout

import spf
from spf._backend import get_backend


def _repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def test_api_reads_mutations_and_telemetry(isolated_spf_runtime) -> None:
    isolated_spf_runtime.player = {
        "form_id": 0x14,
        "stable_key": "Skyrim.esm|0x000014",
        "name": "Prisoner",
        "editor_id": "Player",
        "level": 5,
        "is_player": True,
        "is_dead": False,
        "is_in_combat": True,
        "is_sneaking": False,
        "health": 45.0,
        "max_health": 100.0,
        "magicka": 80.0,
        "max_magicka": 100.0,
        "stamina": 50.0,
        "max_stamina": 100.0,
        "pos": {"x": 1.0, "y": 2.0, "z": 3.0},
        "angle": {"x": 0.0, "y": 0.0, "z": 90.0},
        "cell_form_id": 0x1A2B,
        "cell_name": "Whiterun",
        "worldspace_form_id": 0x3C,
        "worldspace_name": "Tamriel",
        "gold_count": 250,
    }
    isolated_spf_runtime.actor_values[(0x14, "health")] = {
        "valid": True,
        "name": "Health",
        "current": 45.0,
        "base": 100.0,
        "permanent": 100.0,
        "max": 125.0,
    }
    gold_form = {
        "valid": True,
        "form_id": 0x0F,
        "local_form_id": 0x0F,
        "plugin_name": "Skyrim.esm",
        "stable_key": "Skyrim.esm|0x00000F",
        "form_type": 46,
        "editor_id": "Gold001",
        "name": "Gold",
    }
    isolated_spf_runtime.forms_by_editor_id["Gold001"] = gold_form
    isolated_spf_runtime.forms_by_stable_key["Skyrim.esm|0x00000F"] = gold_form
    isolated_spf_runtime.inventories[0x14] = [
        {
            "form_id": 0x0F,
            "stable_key": "Skyrim.esm|0x00000F",
            "name": "Gold",
            "editor_id": "Gold001",
            "form_type": 46,
            "count": 250,
            "worn": False,
        }
    ]
    isolated_spf_runtime.crosshair_ref = {
        "form_id": 0x301,
        "stable_key": "Skyrim.esm|0x000301",
        "name": "Lydia",
        "editor_id": "HousecarlWhiterun",
        "form_type": 62,
        "is_actor": True,
        "is_dead": False,
        "distance": 180.0,
        "pos": {"x": 5.0, "y": 6.0, "z": 7.0},
    }
    isolated_spf_runtime.game_paused = True

    cross = spf.get_crosshair_ref()
    assert cross is not None and cross.form_id == 0x301 and cross.name == "Lydia"
    assert spf.is_game_paused() is True
    assert spf.send_mod_event("SPF_Ping", "payload", 3.5, 0x14) is True
    assert isolated_spf_runtime.mod_events == [("SPF_Ping", "payload", 3.5, 0x14)]

    player = spf.get_player()
    assert player is not None
    assert player.name == "Prisoner"
    assert abs(player.health_pct - 0.45) < 1e-6

    av = spf.get_actor_value(spf.PLAYER_FORM_ID, "Health")
    assert av is not None and av.valid and av.current == 45.0 and av.max == 125.0

    gold = spf.lookup_form_by_editor_id("Gold001")
    assert gold is not None and gold.stable_key == "Skyrim.esm|0x00000F"
    resolved_gold = spf.resolve_stable_key("Skyrim.esm|0x00000F")
    assert resolved_gold is not None and resolved_gold.form_id == 0x0F

    inv = spf.get_inventory(spf.PLAYER_FORM_ID)
    assert inv is not None and inv[0].count == 250

    assert spf.restore_actor_value(0x14, "Health", 25.0) is True
    assert spf.add_item(0x14, 0x0F, 10, silent=True) is True
    assert spf.dispatch_papyrus_static("MyQuestScript", "OnPythonPing") is True
    spf.emit_event("custom_ping", {"ok": True})
    spf.request_reload_all()

    perf = spf.get_perf_snapshot()
    assert perf.tasks_queued == 2
    assert isolated_spf_runtime.papyrus_calls == [("MyQuestScript", "OnPythonPing")]
    assert isolated_spf_runtime.synthetic_events[-1] == ("custom_ping", "python", {"ok": True})
    assert isolated_spf_runtime.reload_requests == 1


def test_form_authoring_world_and_papyrus_v3_apis(isolated_spf_runtime) -> None:
    iron_sword = {
        "valid": True,
        "form_id": 0x12EB7,
        "local_form_id": 0x12EB7,
        "plugin_name": "Skyrim.esm",
        "stable_key": "Skyrim.esm|0x00012EB7",
        "form_type": 41,
        "editor_id": "IronSword",
        "name": "Iron Sword",
    }
    isolated_spf_runtime.forms[0x12EB7] = iron_sword
    isolated_spf_runtime.form_details[0x12EB7] = {
        **iron_sword,
        "value": 25,
        "weight": 9.0,
        "keywords": ["WeapTypeSword"],
        "attack_damage": 7,
        "weapon_speed": 1.0,
        "weapon_reach": 1.0,
        "weapon_stagger": 0.75,
        "crit_damage": 3,
    }

    cloned = spf.clone_form(0x12EB7, "SPF_ClonedSword")
    assert cloned is not None and cloned.form_id >= 0xFF001000
    assert spf.set_form_name(cloned.form_id, "Python Blade") is True
    assert spf.set_form_value(cloned.form_id, 500) is True
    assert spf.set_form_weight(cloned.form_id, 4.5) is True
    assert spf.add_keyword_to_form(cloned.form_id, "WeapMaterialDaedric") is True
    assert spf.edit_weapon(cloned.form_id, damage=42, speed=1.35, reach=1.2, crit_damage=15) is True
    assert spf.edit_armor(cloned.form_id, 88.5) is True
    assert (
        spf.edit_spell(cloned.form_id, cost_override=12, charge_time=0.25, range_val=64.0) is True
    )

    details = spf.get_form_details(cloned.form_id)
    assert details is not None
    assert details.name == "Python Blade"
    assert details.value == 500
    assert details.weight == 4.5
    assert "WeapMaterialDaedric" in details.keywords
    assert details.attack_damage == 42
    assert details.weapon_speed == 1.35
    assert details.armor_rating == 88.5
    assert details.spell_cost == 12

    assert spf.set_global_value(0x37, 9.0) is True
    assert spf.get_global_value(0x37) == 9.0
    assert spf.set_game_hour(26.5) is True
    assert spf.set_time_scale(10.0) is True
    assert isolated_spf_runtime.world is not None
    assert isolated_spf_runtime.world["game_hour"] == 2.5
    assert spf.set_faction_rank(0x14, 0x200, 3) is True
    assert spf.get_faction_rank(0x14, 0x200) == 3
    assert spf.remove_from_faction(0x14, 0x200) is True
    assert spf.force_weather(0x10A237) is True
    assert spf.release_weather_override() is True
    assert spf.set_activation_blocked(0x500, True) is True
    assert spf.set_essential(0x301, True) is True
    assert spf.set_protected(0x301, True) is True

    h_arg = spf.papyrus_handle(0xABCDEF01, "ActiveMagicEffect")
    assert h_arg == {"vm_handle": 0xABCDEF01, "class_name": "ActiveMagicEffect"}
    fut = spf.call_papyrus_handle_method(0xABCDEF01, "MyEffectScript", "ApplyBonus", 3)
    assert fut.dispatched is True
    assert spf.set_papyrus_property("MyScript", "Rank", 7, form_id=0x20) is True
    assert spf.get_papyrus_property("MyScript", "Rank", form_id=0x20) == 7

    chunks_written = spf.papyrus_mailbox_write_json(
        "big_data", {"items": list(range(300))}, chunk_size=300
    )
    assert chunks_written >= 2
    assert spf.papyrus_mailbox_read_json("big_data", clear=True) == {"items": list(range(300))}
    assert spf.papyrus_mailbox_read_json("big_data") is None

    psc = spf.generate_papyrus_bridge_script("SPF_DemoAliasBridge", extends="ReferenceAlias")
    assert "Scriptname SPF_DemoAliasBridge extends ReferenceAlias" in psc
    assert "SPF_Bridge.EmitEventWithForm" in psc


def test_typings_examples_and_staging_tool(tmp_path) -> None:
    root = _repo_root()
    stub_files = list((root / "python" / "typings" / "spf").glob("*.pyi"))
    assert len(stub_files) == 57
    for stub in stub_files:
        ast.parse(stub.read_text(encoding="utf-8"), filename=str(stub))

    examples_dir = root / "python" / "examples"
    for manifest_file in examples_dir.glob("*/spf_module.json"):
        data = json.loads(manifest_file.read_text(encoding="utf-8"))
        assert "id" in data and "entry" in data
        entry_py = manifest_file.parent / data["entry"]
        assert entry_py.is_file()
        ast.parse(entry_py.read_text(encoding="utf-8"), filename=str(entry_py))

    fake_embed = tmp_path / "embed_src"
    fake_embed.mkdir()
    (fake_embed / "python313.dll").write_bytes(b"MZ")
    import zipfile

    with zipfile.ZipFile(fake_embed / "python313.zip", "w") as zf:
        zf.writestr("os.pyc", b"")
    (fake_embed / "python.exe").write_bytes(b"MZ")
    (fake_embed / "python313._pth").write_text("python313.zip\n", encoding="utf-8")

    out_spf = tmp_path / "Data" / "SKSE" / "Plugins" / "SkyrimPythonFramework"
    res = stage_spf_layout(out_spf, fake_embed, with_examples=True)
    assert res["has_python313_dll"] is True
    assert res["has_blocking_pth"] is False
    assert res["lib_spf_staged"] is True
    staged_py = out_spf / "python"
    assert (staged_py / "Lib" / "os.pyc").is_file()
    assert not list(staged_py.glob("*.zip")) and not (staged_py / "python.exe").exists()
    modules_dir = out_spf.parent.parent.parent / "PythonScripts"
    assert (modules_dir / "hello_player" / "main.py").is_file()
    assert (modules_dir / "last_stand_mechanic" / "main.py").is_file()


def test_alarms_are_raised_by_the_criminal() -> None:
    """The game asks the thief to raise the alarm; asked of a witness it does nothing."""
    backend = get_backend()
    assert spf.steal_alarm(0x501, spf.PLAYER_FORM_ID, 0x64B33, owner_id=7)
    assert spf.trespass_alarm(0x501, spf.PLAYER_FORM_ID, ownership_id=7)
    calls = {name: args for name, args in backend.mutations if name.endswith("_alarm")}
    assert calls["steal_alarm"][0] == spf.PLAYER_FORM_ID
    assert calls["trespass_alarm"][:2] == (spf.PLAYER_FORM_ID, 0x501)
