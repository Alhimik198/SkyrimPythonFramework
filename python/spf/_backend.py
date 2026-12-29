"""Internal bridge to the C++ `_spf_native` module with pluggable mock support for tests."""

from __future__ import annotations

import json
import logging
import time
from collections.abc import Callable
from contextlib import contextmanager
from contextvars import ContextVar
from pathlib import Path
from typing import Any

from spf._mock_ai import InMemoryAiMixin

_log = logging.getLogger("spf")

_owner_ctx: ContextVar[str | None] = ContextVar("spf_module_owner", default=None)


@contextmanager
def module_owner_context(module_id: str | None):
    """Bind the active SPF module ID while loading or unloading a script module."""
    token = _owner_ctx.set(module_id)
    try:
        yield
    finally:
        _owner_ctx.reset(token)


def get_current_owner() -> str | None:
    """Return the active SPF module ID during module load/execution, or None."""
    return _owner_ctx.get()


class InMemoryBackend(InMemoryAiMixin):
    """Pure-Python in-memory backend for offline development and pytest verification."""

    def __init__(self, scripts_dir: Path | None = None) -> None:
        self.logs: list[tuple[str, str]] = []
        self.diagnostics: list[dict[str, Any]] = []
        self.mutations: list[tuple[str, tuple[Any, ...]]] = []
        self.papyrus_calls: list[tuple[Any, ...]] = []
        self.synthetic_events: list[tuple[str, str, dict[str, Any]]] = []
        self.reload_requests: int = 0
        self.reload_count: int = 0
        self.module_logs: dict[str, list[tuple[str, str]]] = {}
        self.recycled: list[str] = []
        self.published_modules_json: str = "[]"
        self.published_mechanics_json: str = "[]"
        self.storage: dict[str, dict[str, str]] = {}
        self.session: dict[str, Any] = {"generation": 1, "in_game": True}
        self.config: dict[str, Any] = {
            "enabled": True,
            "scripts_dir": "",
            "hot_reload": True,
            "debounce_ms": 250,
            "write_bytecode": False,
            "combat_hook_enabled": True,
            "game_thread_budget_us": 1500,
            "sync_query_timeout_ms": 750,
            "max_event_queue": 2048,
            "max_task_queue": 1024,
            "event_batch_size": 64,
            "default_trust_level": "standard",
            "log_level": "info",
            "ui_enabled": True,
            "ui_toggle_vk": 116,
            "ui_toggle_shift": True,
            "ui_toggle_ctrl": False,
            "ui_toggle_alt": False,
            "ui_scale": 1.0,
        }
        root = scripts_dir or (Path.cwd() / "python" / "examples")
        self.paths: dict[str, str] = {
            "plugin_dir": str(root.parent),
            "data_root": str(root.parent),
            "scripts_dir": str(root),
            "lib_dir": str(Path(__file__).resolve().parent.parent),
            "storage_dir": str(root.parent / "storage"),
            "bundled_python_dir": str(root.parent / "python"),
            "config_path": str(root.parent / "SkyrimPythonFramework.ini"),
        }
        self.player: dict[str, Any] | None = None
        self.actors: dict[int, dict[str, Any]] = {}
        self.actors_extended: dict[int, dict[str, Any]] = {}
        self.perks: set[tuple[int, int]] = set()
        self.spells: set[tuple[int, int]] = set()
        self.keywords: set[tuple[int, str]] = set()
        self.detection_levels: dict[tuple[int, int], int] = {}
        self.nearby_refs: list[dict[str, Any]] = []
        self.crosshair_ref: dict[str, Any] | None = None
        self.projectiles: list[dict[str, Any]] = []
        self.camera: dict[str, Any] | None = {
            "pos": {"x": 0.0, "y": 0.0, "z": 120.0},
            "forward": {"x": 0.0, "y": 1.0, "z": 0.0},
            "first_person": True,
        }
        self.dialogue_speaker: dict[str, Any] | None = None
        self.quests: dict[int, dict[str, Any]] = {}
        self.quest_alias_refs: dict[tuple[int, int | str], dict[str, Any]] = {}
        self.globals: dict[int, float] = {}
        self.factions: dict[tuple[int, int], int] = {}
        self.form_details: dict[int, dict[str, Any]] = {}
        self.papyrus_properties: dict[tuple[int, int, str, str], Any] = {}
        self.papyrus_chunks: dict[str, list[str]] = {}
        self.papyrus_scripts: dict[str, dict[str, Any]] = {}
        self.ui_surfaces: dict[str, dict[str, Any]] = {}
        self._next_spawn_id: int = 0xFF001000
        self.game_paused: bool = False
        self.mod_events: list[tuple[str, str, float, int]] = []
        self.graph_vars: dict[tuple[int, str], Any] = {}
        self.actor_values: dict[tuple[int, str], dict[str, Any]] = {}
        self.forms: dict[int, dict[str, Any]] = {}
        self.forms_by_editor_id: dict[str, dict[str, Any]] = {}
        self.forms_by_mod_id: dict[tuple[str, int], dict[str, Any]] = {}
        self.forms_by_stable_key: dict[str, dict[str, Any]] = {}
        self.world: dict[str, Any] | None = None
        self.inventories: dict[int, list[dict[str, Any]]] = {}
        self.combat_rules: list[dict[str, Any]] = []
        self.native_plugins: list[dict[str, Any]] = []
        self.native_command_handlers: dict[tuple[str, str], Callable[[str], tuple[bool, str]]] = {}
        self.registered_hotkeys: list[tuple[int, bool, bool, bool]] = []
        self.registered_hotkey_owners: list[tuple[int, bool, bool, bool, str]] = []
        self.subscribed_events: set[str] = set()
        self.optional_plugins: list[dict[str, Any]] = [
            {"name": "PapyrusExtenderSSE", "dll_name": "po3_PapyrusExtender.dll", "loaded": False},
            {"name": "PapyrusUtil", "dll_name": "PapyrusUtil.dll", "loaded": False},
            {"name": "TrueHUD", "dll_name": "TrueHUD.dll", "loaded": False},
        ]
        self._init_ai_mock_state()

    def log_debug(self, msg: str) -> None:
        self.logs.append(("debug", msg))
        _log.debug(msg)

    def log_info(self, msg: str) -> None:
        self.logs.append(("info", msg))
        _log.info(msg)

    def log_warn(self, msg: str) -> None:
        self.logs.append(("warn", msg))
        _log.warning(msg)

    def log_error(self, msg: str) -> None:
        self.logs.append(("error", msg))
        _log.error(msg)

    def report_diagnostic(self, level: str, category: str, msg: str) -> None:
        self.diagnostics.append(
            {
                "timestamp_ms": 0,
                "level": level,
                "category": category,
                "message": msg,
            }
        )

    def add_reload_count(self) -> None:
        self.reload_count += 1

    # Per-module activity log (Control Center "Module Log").
    def module_log_push(self, module: str, kind: str, text: str) -> None:
        self.module_logs.setdefault(module, []).append((kind, text))

    def module_log_read(self, module: str) -> list[tuple[str, str, str]]:
        return [("", kind, text) for kind, text in self.module_logs.get(module, [])]

    def module_log_clear(self, module: str) -> None:
        if module:
            self.module_logs.pop(module, None)
        else:
            self.module_logs.clear()

    def resolve_real_path(self, path: str) -> str:
        return path

    def move_to_recycle_bin(self, path: str) -> str:
        """Offline stand-in: deletes the folder (tests run in a temp dir)."""
        import shutil

        try:
            shutil.rmtree(path)
        except OSError as exc:
            return str(exc)
        self.recycled.append(path)
        return ""

    def publish_runtime_state(
        self, modules_json: str, mechanics_json: str, categories_json: str = "[]"
    ) -> None:
        self.published_modules_json = modules_json
        self.published_mechanics_json = mechanics_json
        self.published_categories_json = categories_json

    def get_paths(self) -> dict[str, str]:
        return dict(self.paths)

    def get_config(self) -> dict[str, Any]:
        return dict(self.config)

    def get_session_info(self) -> dict[str, Any]:
        return dict(self.session)

    def is_game_paused(self) -> bool:
        return bool(self.game_paused)

    def get_perf_snapshot(self) -> dict[str, Any]:
        return {
            "events_received": 0,
            "events_dropped": 0,
            "tasks_queued": len(self.mutations),
            "tasks_executed": len(self.mutations),
            "tasks_dropped": 0,
            "sync_queries": 0,
            "sync_query_timeouts": 0,
            "last_game_thread_drain_us": 0,
            "max_game_thread_drain_us": 0,
            "reload_count": self.reload_count,
            "python_errors": sum(1 for d in self.diagnostics if d["level"] == "error"),
            "event_queue_depth": 0,
            "task_queue_depth": 0,
        }

    def get_recent_diagnostics(self, limit: int = 64) -> list[dict[str, Any]]:
        return self.diagnostics[-limit:]

    def get_player(self) -> dict[str, Any] | None:
        return self.player

    def get_actor(self, form_id: int) -> dict[str, Any] | None:
        if form_id == 0x14 and self.player is not None:
            return self.player
        return self.actors.get(form_id)

    def get_actor_extended(self, form_id: int) -> dict[str, Any] | None:
        return self.actors_extended.get(form_id)

    def has_perk(self, actor_id: int, perk_id: int) -> bool | None:
        return (actor_id, perk_id) in self.perks

    def has_spell(self, actor_id: int, spell_id: int) -> bool | None:
        return (actor_id, spell_id) in self.spells

    def has_keyword(self, actor_id: int, keyword_editor_id: str) -> bool | None:
        return (actor_id, keyword_editor_id) in self.keywords

    def get_detection_level(self, observer_id: int, target_id: int) -> int | None:
        return self.detection_levels.get((observer_id, target_id), 0)

    def get_references_in_range(
        self,
        origin_id: int,
        radius: float = 1024.0,
        max_results: int = 64,
        actors_only: bool = False,
        base_form_types: list[int] | None = None,
        include_disabled: bool = False,
    ) -> list[dict[str, Any]] | None:
        del origin_id
        types = set(base_form_types or ())
        filtered = [
            r
            for r in self.nearby_refs
            if float(r.get("distance", 0.0)) <= radius
            and (include_disabled or not r.get("is_disabled"))
            and (not actors_only or r.get("is_actor"))
            and (not types or int(r.get("base_form_type", r.get("form_type", 0))) in types)
        ]
        filtered.sort(key=lambda item: float(item.get("distance", 0.0)))
        return filtered[:max_results]

    def get_projectiles(self, shooter_id: int, max_results: int) -> list[dict[str, Any]]:
        out = [p for p in self.projectiles if not shooter_id or p.get("shooter_id") == shooter_id]
        return out[:max_results]

    def get_camera(self) -> dict[str, Any] | None:
        return self.camera

    def get_crosshair_ref(self) -> dict[str, Any] | None:
        return self.crosshair_ref

    def get_graph_var_float(self, actor_id: int, var_name: str) -> float | None:
        val = self.graph_vars.get((actor_id, var_name))
        return float(val) if val is not None else 0.0

    def get_graph_var_int(self, actor_id: int, var_name: str) -> int | None:
        val = self.graph_vars.get((actor_id, var_name))
        return int(val) if val is not None else 0

    def get_graph_var_bool(self, actor_id: int, var_name: str) -> bool | None:
        val = self.graph_vars.get((actor_id, var_name))
        return bool(val) if val is not None else False

    def get_actor_value(self, form_id: int, av_name: str) -> dict[str, Any] | None:
        return self.actor_values.get((form_id, av_name.lower()))

    def lookup_form(self, form_id: int) -> dict[str, Any] | None:
        return self.forms.get(form_id)

    def lookup_form_by_editor_id(self, editor_id: str) -> dict[str, Any] | None:
        return self.forms_by_editor_id.get(editor_id)

    def lookup_form_by_mod_and_id(
        self, plugin_name: str, local_form_id: int
    ) -> dict[str, Any] | None:
        return self.forms_by_mod_id.get((plugin_name.lower(), local_form_id))

    def lookup_form_by_stable_key(self, stable_key: str) -> dict[str, Any] | None:
        return self.forms_by_stable_key.get(stable_key)

    def get_world(self) -> dict[str, Any] | None:
        return self.world

    def get_inventory(self, form_id: int, limit: int = 256) -> list[dict[str, Any]] | None:
        items = self.inventories.get(form_id)
        return items[:limit] if items is not None else None

    def restore_actor_value(self, form_id: int, av_name: str, amount: float) -> bool:
        self.mutations.append(("restore_actor_value", (form_id, av_name, amount)))
        return True

    def damage_actor_value(self, form_id: int, av_name: str, amount: float) -> bool:
        self.mutations.append(("damage_actor_value", (form_id, av_name, amount)))
        return True

    def mod_actor_value(self, form_id: int, av_name: str, amount: float) -> bool:
        self.mutations.append(("mod_actor_value", (form_id, av_name, amount)))
        return True

    def show_notification(self, text: str) -> bool:
        self.mutations.append(("show_notification", (text,)))
        return True

    def print_console(self, text: str) -> bool:
        self.mutations.append(("print_console", (text,)))
        return True

    def add_item(self, actor_id: int, item_id: int, count: int, silent: bool = True) -> bool:
        self.mutations.append(("add_item", (actor_id, item_id, count, silent)))
        return True

    def remove_item(self, actor_id: int, item_id: int, count: int, silent: bool = True) -> bool:
        self.mutations.append(("remove_item", (actor_id, item_id, count, silent)))
        return True

    def add_spell(self, actor_id: int, spell_id: int) -> bool:
        self.spells.add((actor_id, spell_id))
        self.mutations.append(("add_spell", (actor_id, spell_id)))
        return True

    def remove_spell(self, actor_id: int, spell_id: int) -> bool:
        self.spells.discard((actor_id, spell_id))
        self.mutations.append(("remove_spell", (actor_id, spell_id)))
        return True

    def cast_spell(
        self,
        caster_id: int,
        spell_id: int,
        target_id: int = 0,
        effectiveness: float = 1.0,
        magnitude_override: float = 0.0,
    ) -> bool:
        self.mutations.append(
            ("cast_spell", (caster_id, spell_id, target_id, effectiveness, magnitude_override))
        )
        return True

    def dispel_spell(self, actor_id: int, spell_id: int, caster_id: int = 0) -> bool:
        self.mutations.append(("dispel_spell", (actor_id, spell_id, caster_id)))
        return True

    def equip_item(
        self,
        actor_id: int,
        item_id: int,
        count: int = 1,
        force: bool = False,
        silent: bool = False,
    ) -> bool:
        self.mutations.append(("equip_item", (actor_id, item_id, count, force, silent)))
        return True

    def unequip_item(
        self,
        actor_id: int,
        item_id: int,
        count: int = 1,
        force: bool = False,
        silent: bool = False,
    ) -> bool:
        self.mutations.append(("unequip_item", (actor_id, item_id, count, force, silent)))
        return True

    def equip_spell(self, actor_id: int, spell_id: int, equip_slot_id: int = 0) -> bool:
        self.mutations.append(("equip_spell", (actor_id, spell_id, equip_slot_id)))
        return True

    def equip_shout(self, actor_id: int, shout_id: int) -> bool:
        self.mutations.append(("equip_shout", (actor_id, shout_id)))
        return True

    def set_graph_var_float(self, actor_id: int, var_name: str, value: float) -> bool:
        self.graph_vars[(actor_id, var_name)] = float(value)
        self.mutations.append(("set_graph_var_float", (actor_id, var_name, value)))
        return True

    def set_graph_var_int(self, actor_id: int, var_name: str, value: int) -> bool:
        self.graph_vars[(actor_id, var_name)] = int(value)
        self.mutations.append(("set_graph_var_int", (actor_id, var_name, value)))
        return True

    def set_graph_var_bool(self, actor_id: int, var_name: str, value: bool) -> bool:
        self.graph_vars[(actor_id, var_name)] = bool(value)
        self.mutations.append(("set_graph_var_bool", (actor_id, var_name, value)))
        return True

    def send_animation_event(self, actor_id: int, event_name: str) -> bool:
        self.mutations.append(("send_animation_event", (actor_id, event_name)))
        return True

    def place_at_me(
        self,
        anchor_id: int,
        base_form_id: int,
        force_persist: bool = False,
        initially_disabled: bool = False,
    ) -> dict[str, Any] | None:
        spawned_id = self._next_spawn_id
        self._next_spawn_id += 1
        snap = {
            "form_id": spawned_id,
            "stable_key": f"dynamic|0x{spawned_id:08X}",
            "name": f"Spawned_0x{base_form_id:X}",
            "editor_id": "",
            "form_type": 61,
            "is_actor": False,
            "is_dead": False,
            "distance": 0.0,
            "pos": {"x": 0.0, "y": 0.0, "z": 0.0},
        }
        self.mutations.append(
            ("place_at_me", (anchor_id, base_form_id, force_persist, initially_disabled))
        )
        return snap

    def set_position(self, ref_id: int, x: float, y: float, z: float) -> bool:
        self.mutations.append(("set_position", (ref_id, x, y, z)))
        return True

    def set_angle(self, ref_id: int, x: float, y: float, z: float) -> bool:
        self.mutations.append(("set_angle", (ref_id, x, y, z)))
        return True

    def move_to(
        self,
        ref_id: int,
        target_ref_id: int,
        offset_x: float = 0.0,
        offset_y: float = 0.0,
        offset_z: float = 0.0,
    ) -> bool:
        self.mutations.append(("move_to", (ref_id, target_ref_id, offset_x, offset_y, offset_z)))
        return True

    def set_scale(self, ref_id: int, scale: float) -> bool:
        self.mutations.append(("set_scale", (ref_id, scale)))
        return True

    def set_disabled(self, ref_id: int, disabled: bool = True) -> bool:
        if ref_id in (0, 0x14):
            return False
        self.mutations.append(("set_disabled", (ref_id, disabled)))
        return True

    def delete_reference(self, ref_id: int) -> bool:
        if ref_id in (0, 0x14):
            return False
        self.mutations.append(("delete_reference", (ref_id,)))
        return True

    def evaluate_package(
        self, actor_id: int, immediate: bool = False, reset_ai: bool = False
    ) -> bool:
        self.mutations.append(("evaluate_package", (actor_id, immediate, reset_ai)))
        return True

    def start_combat(self, actor_id: int, target_id: int) -> bool:
        self.mutations.append(("start_combat", (actor_id, target_id)))
        return True

    def stop_combat(self, actor_id: int) -> bool:
        self.mutations.append(("stop_combat", (actor_id,)))
        return True

    def is_in_dialogue_with_player(self, actor_id: int = 0) -> bool | None:
        if self.dialogue_speaker is None:
            return False
        if actor_id == 0:
            return True
        return int(self.dialogue_speaker.get("form_id", 0)) == actor_id

    def get_dialogue_speaker(self) -> dict[str, Any] | None:
        return self.dialogue_speaker

    def get_quest(self, quest_id: int) -> dict[str, Any] | None:
        return self.quests.get(quest_id)

    def is_quest_stage_done(self, quest_id: int, stage: int) -> bool | None:
        q = self.quests.get(quest_id)
        if q is None:
            return False
        return int(stage) in q.get("executed_stages", ())

    def get_quest_alias_ref(
        self, quest_id: int, alias_id: int = 0, alias_name: str = ""
    ) -> dict[str, Any] | None:
        key: int | str = alias_name.lower() if alias_name else alias_id
        return self.quest_alias_refs.get((quest_id, key))

    def start_quest(self, quest_id: int) -> bool:
        self.mutations.append(("start_quest", (quest_id,)))
        return True

    def stop_quest(self, quest_id: int) -> bool:
        self.mutations.append(("stop_quest", (quest_id,)))
        return True

    def reset_quest(self, quest_id: int) -> bool:
        self.mutations.append(("reset_quest", (quest_id,)))
        return True

    def force_ref_into_alias(
        self, quest_id: int, alias_id: int, ref_id: int, alias_name: str = ""
    ) -> bool:
        self.mutations.append(("force_ref_into_alias", (quest_id, alias_id, ref_id, alias_name)))
        return True

    def get_global_value(self, global_id: int) -> float | None:
        return self.globals.get(int(global_id))

    def set_global_value(self, global_id: int, value: float) -> bool:
        self.globals[int(global_id)] = float(value)
        self.mutations.append(("set_global_value", (global_id, value)))
        return True

    def set_game_hour(self, hour: float) -> bool:
        wrapped = float(hour) % 24.0
        if self.world is None:
            self.world = {"valid": True}
        self.world["game_hour"] = wrapped
        self.mutations.append(("set_game_hour", (wrapped,)))
        return True

    def set_time_scale(self, scale: float) -> bool:
        if scale < 0.0:
            return False
        if self.world is None:
            self.world = {"valid": True}
        self.world["time_scale"] = float(scale)
        self.mutations.append(("set_time_scale", (scale,)))
        return True

    def get_faction_rank(self, actor_id: int, faction_id: int) -> int | None:
        return self.factions.get((int(actor_id), int(faction_id)), -2)

    def set_faction_rank(self, actor_id: int, faction_id: int, rank: int) -> bool:
        self.factions[(int(actor_id), int(faction_id))] = int(rank)
        self.mutations.append(("set_faction_rank", (actor_id, faction_id, rank)))
        return True

    def remove_from_faction(self, actor_id: int, faction_id: int) -> bool:
        self.factions.pop((int(actor_id), int(faction_id)), None)
        self.mutations.append(("remove_from_faction", (actor_id, faction_id)))
        return True

    def force_weather(self, weather_id: int, override: bool = True) -> bool:
        self.mutations.append(("force_weather", (weather_id, override)))
        return True

    def release_weather_override(self) -> bool:
        self.mutations.append(("release_weather_override", ()))
        return True

    def set_activation_blocked(self, ref_id: int, blocked: bool = True) -> bool:
        self.mutations.append(("set_activation_blocked", (ref_id, blocked)))
        return True

    def set_essential(self, actor_or_npc_id: int, essential: bool = True) -> bool:
        details = self.form_details.get(int(actor_or_npc_id))
        if details is not None:
            details["is_essential"] = bool(essential)
        self.mutations.append(("set_essential", (actor_or_npc_id, essential)))
        return True

    def set_protected(self, actor_or_npc_id: int, protected: bool = True) -> bool:
        details = self.form_details.get(int(actor_or_npc_id))
        if details is not None:
            details["is_protected"] = bool(protected)
        self.mutations.append(("set_protected", (actor_or_npc_id, protected)))
        return True

    def get_form_details(self, form_id: int) -> dict[str, Any] | None:
        if form_id in self.form_details:
            return dict(self.form_details[form_id])
        base = self.forms.get(form_id)
        if base is None:
            return None
        return {
            **base,
            "value": 0,
            "weight": 0.0,
            "keywords": [],
            "attack_damage": None,
            "weapon_speed": None,
            "weapon_reach": None,
            "weapon_stagger": None,
            "crit_damage": None,
            "armor_rating": None,
            "spell_cost": None,
            "spell_charge_time": None,
            "spell_cast_duration": None,
            "spell_range": None,
            "consume_as": None,
            "furniture_use": None,
            "furniture_places": None,
            "model": "",
            "is_essential": None,
            "is_protected": None,
        }

    def clone_form(self, template_form_id: int, editor_id: str = "") -> dict[str, Any] | None:
        src = self.forms.get(int(template_form_id))
        if src is None:
            return None
        clone_id = self._next_spawn_id
        self._next_spawn_id += 1
        snap = {
            "valid": True,
            "form_id": clone_id,
            "local_form_id": clone_id,
            "plugin_name": "Dynamic",
            "stable_key": f"Dynamic|0x{clone_id:08X}",
            "form_type": int(src.get("form_type", 0)),
            "editor_id": editor_id or str(src.get("editor_id", "")),
            "name": str(src.get("name", "")),
        }
        self.forms[clone_id] = dict(snap)
        self.forms_by_stable_key[snap["stable_key"]] = dict(snap)
        if snap["editor_id"]:
            self.forms_by_editor_id[snap["editor_id"]] = dict(snap)
        src_details = self.get_form_details(int(template_form_id)) or {}
        cloned_details = {**src_details, **snap}
        if "keywords" in cloned_details and isinstance(cloned_details["keywords"], list):
            cloned_details["keywords"] = list(cloned_details["keywords"])
        self.form_details[clone_id] = cloned_details
        self.mutations.append(("clone_form", (template_form_id, editor_id, clone_id)))
        return snap

    def _ensure_form_detail(self, form_id: int) -> dict[str, Any] | None:
        if form_id not in self.form_details:
            existing = self.get_form_details(form_id)
            if existing is None:
                return None
            self.form_details[form_id] = existing
        return self.form_details[form_id]

    def set_form_name(self, form_id: int, name: str) -> bool:
        if form_id in self.forms:
            self.forms[form_id]["name"] = str(name)
        det = self._ensure_form_detail(form_id)
        if det is not None:
            det["name"] = str(name)
        self.mutations.append(("set_form_name", (form_id, name)))
        return True

    def set_form_value(self, form_id: int, value: int) -> bool:
        if value < 0:
            return False
        det = self._ensure_form_detail(form_id)
        if det is not None:
            det["value"] = int(value)
        self.mutations.append(("set_form_value", (form_id, value)))
        return True

    def set_form_weight(self, form_id: int, weight: float) -> bool:
        if weight < 0.0:
            return False
        det = self._ensure_form_detail(form_id)
        if det is not None:
            det["weight"] = float(weight)
        self.mutations.append(("set_form_weight", (form_id, weight)))
        return True

    def add_keyword_to_form(self, form_id: int, keyword: str) -> bool:
        det = self._ensure_form_detail(form_id)
        if det is not None:
            kws = list(det.get("keywords", []))
            if keyword not in kws:
                kws.append(str(keyword))
            det["keywords"] = kws
        self.keywords.add((int(form_id), str(keyword)))
        self.mutations.append(("add_keyword_to_form", (form_id, keyword)))
        return True

    def remove_keyword_from_form(self, form_id: int, keyword: str) -> bool:
        det = self._ensure_form_detail(form_id)
        if det is not None:
            det["keywords"] = [k for k in det.get("keywords", []) if k != keyword]
        self.keywords.discard((int(form_id), str(keyword)))
        self.mutations.append(("remove_keyword_from_form", (form_id, keyword)))
        return True

    def edit_weapon(
        self,
        weapon_id: int,
        damage: int | None = None,
        speed: float | None = None,
        reach: float | None = None,
        stagger: float | None = None,
        crit_damage: int | None = None,
    ) -> bool:
        det = self._ensure_form_detail(weapon_id)
        if det is not None:
            if damage is not None:
                det["attack_damage"] = int(damage)
            if speed is not None:
                det["weapon_speed"] = float(speed)
            if reach is not None:
                det["weapon_reach"] = float(reach)
            if stagger is not None:
                det["weapon_stagger"] = float(stagger)
            if crit_damage is not None:
                det["crit_damage"] = int(crit_damage)
        self.mutations.append(
            ("edit_weapon", (weapon_id, damage, speed, reach, stagger, crit_damage))
        )
        return True

    def edit_armor(self, armor_id: int, armor_rating: float) -> bool:
        if armor_rating < 0.0:
            return False
        det = self._ensure_form_detail(armor_id)
        if det is not None:
            det["armor_rating"] = float(armor_rating)
        self.mutations.append(("edit_armor", (armor_id, armor_rating)))
        return True

    def edit_spell(
        self,
        spell_id: int,
        cost_override: int | None = None,
        charge_time: float | None = None,
        cast_duration: float | None = None,
        range_val: float | None = None,
    ) -> bool:
        det = self._ensure_form_detail(spell_id)
        if det is not None:
            if cost_override is not None:
                det["spell_cost"] = int(cost_override)
            if charge_time is not None:
                det["spell_charge_time"] = float(charge_time)
            if cast_duration is not None:
                det["spell_cast_duration"] = float(cast_duration)
            if range_val is not None:
                det["spell_range"] = float(range_val)
        self.mutations.append(
            ("edit_spell", (spell_id, cost_override, charge_time, cast_duration, range_val))
        )
        return True

    def combat_add_rule(
        self,
        rule_id: str,
        target_form_id: int = 0,
        attacker_form_id: int = 0,
        target_player_only: bool = False,
        attacker_player_only: bool = False,
        multiplier: float = 1.0,
        flat_delta: float = 0.0,
        cancel: bool = False,
        duration_ms: int = 0,
        session_bound: bool = True,
        owner: str = "",
    ) -> None:
        expires_ms = (int(time.time() * 1000) + duration_ms) if duration_ms > 0 else 0
        rule = {
            "id": rule_id,
            "target_form_id": target_form_id,
            "attacker_form_id": attacker_form_id,
            "target_player_only": target_player_only,
            "attacker_player_only": attacker_player_only,
            "multiplier": multiplier,
            "flat_delta": flat_delta,
            "cancel": cancel,
            "expires_ms": expires_ms,
            "session_bound": session_bound,
            "owner": owner,
        }
        self.combat_rules = [r for r in self.combat_rules if r["id"] != rule_id]
        self.combat_rules.append(rule)

    def combat_remove_rule(self, rule_id: str) -> bool:
        before = len(self.combat_rules)
        self.combat_rules = [r for r in self.combat_rules if r["id"] != rule_id]
        return len(self.combat_rules) != before

    def combat_clear_owner_rules(self, owner: str) -> int:
        if not owner:
            return 0
        before = len(self.combat_rules)
        self.combat_rules = [r for r in self.combat_rules if r.get("owner") != owner]
        return before - len(self.combat_rules)

    def combat_clear_rules(self) -> None:
        self.combat_rules.clear()

    def combat_list_rules(self) -> list[dict[str, Any]]:
        return list(self.combat_rules)

    def return_python_call(self, call_id: str, ok: bool, result_json: str) -> bool:
        self.python_call_results = getattr(self, "python_call_results", [])
        self.python_call_results.append((call_id, ok, json.loads(result_json)))
        return True

    def get_form_journal(self) -> str:
        return json.dumps({"ops": [], "clones": {}, "originals": 0})

    def run_read_batch(self, ops: list[tuple[Any, ...]]) -> list[Any]:
        self.batch_calls = getattr(self, "batch_calls", 0) + 1
        out: list[Any] = []
        for op in ops:
            fn = getattr(self, str(op[0]), None)
            out.append(fn(*op[1:]) if callable(fn) else None)
        return out

    def describe_papyrus_script(self, class_name: str) -> str | None:
        for name, desc in self.papyrus_scripts.items():
            if name.lower() == str(class_name).lower():
                return json.dumps(desc)
        return None

    def list_papyrus_scripts(self) -> list[str]:
        return sorted(self.papyrus_scripts, key=str.lower)

    def dispatch_papyrus_static(self, script_name: str, func_name: str) -> bool:
        self.papyrus_calls.append((script_name, func_name))
        return True

    def dispatch_papyrus_static_ex(
        self, script_name: str, func_name: str, args_json: str = "[]", call_id: str = ""
    ) -> bool:
        self.papyrus_calls.append(("static", script_name, func_name, args_json, call_id))
        return True

    def dispatch_papyrus_method(
        self,
        form_id: int,
        script_name: str,
        func_name: str,
        args_json: str = "[]",
        call_id: str = "",
    ) -> bool:
        self.papyrus_calls.append(("method", form_id, script_name, func_name, args_json, call_id))
        return True

    def dispatch_papyrus_method_handle(
        self,
        vm_handle: int,
        script_name: str,
        func_name: str,
        args_json: str = "[]",
        call_id: str = "",
    ) -> bool:
        self.papyrus_calls.append(
            ("method_handle", vm_handle, script_name, func_name, args_json, call_id)
        )
        return True

    def get_papyrus_property(
        self,
        form_id: int = 0,
        vm_handle: int = 0,
        script_name: str = "",
        prop_name: str = "",
    ) -> str | None:
        key = (int(form_id), int(vm_handle), script_name, prop_name)
        if key not in self.papyrus_properties:
            return None
        return json.dumps(self.papyrus_properties[key], ensure_ascii=False)

    def set_papyrus_property(
        self,
        form_id: int = 0,
        vm_handle: int = 0,
        script_name: str = "",
        prop_name: str = "",
        value_json: str = "null",
    ) -> bool:
        try:
            val = json.loads(value_json) if value_json else None
        except json.JSONDecodeError:
            return False
        self.papyrus_properties[(int(form_id), int(vm_handle), script_name, prop_name)] = val
        self.papyrus_calls.append(
            ("set_property", form_id, vm_handle, script_name, prop_name, value_json)
        )
        return True

    def papyrus_push_chunk(self, channel: str, chunk: str) -> int:
        if not channel:
            return -1
        bucket = self.papyrus_chunks.setdefault(str(channel), [])
        bucket.append(str(chunk))
        return len(bucket)

    def papyrus_get_chunks(self, channel: str) -> list[str]:
        return list(self.papyrus_chunks.get(str(channel), ()))

    def papyrus_clear_chunks(self, channel: str) -> bool:
        return self.papyrus_chunks.pop(str(channel), None) is not None

    def send_mod_event(
        self,
        event_name: str,
        str_arg: str = "",
        num_arg: float = 0.0,
        sender_form_id: int = 0,
    ) -> bool:
        if not event_name:
            return False
        self.mod_events.append((event_name, str_arg, float(num_arg), int(sender_form_id)))
        return True

    def list_native_plugins(self) -> list[dict[str, Any]]:
        return list(self.native_plugins)

    def invoke_native_plugin_command(
        self, plugin_id: str, command_name: str, args_json: str = "{}"
    ) -> tuple[bool, str]:
        handler = self.native_command_handlers.get((plugin_id, command_name))
        if handler is None:
            return False, json.dumps({"error": "Command not registered"})
        return handler(args_json)

    def probe_optional_skyrim_plugins(self) -> list[dict[str, Any]]:
        return list(self.optional_plugins)

    def storage_get_json(self, scope: str, key: str) -> str | None:
        return self.storage.get(scope, {}).get(key)

    def storage_set_json(self, scope: str, key: str, json_value: str) -> bool:
        self.storage.setdefault(scope, {})[key] = json_value
        return True

    def storage_delete(self, scope: str, key: str) -> bool:
        bucket = self.storage.get(scope)
        if bucket and key in bucket:
            del bucket[key]
            return True
        return False

    def storage_list_keys(self, scope: str) -> list[str]:
        return sorted(self.storage.get(scope, {}).keys())

    def storage_save_global(self) -> bool:
        return True

    def emit_synthetic_event(
        self, name: str, source: str = "synthetic", payload_json: str = "{}"
    ) -> None:
        try:
            payload = json.loads(payload_json) if payload_json else {}
        except json.JSONDecodeError:
            payload = {"raw": payload_json}
        self.synthetic_events.append((name, source, payload))

    def request_reload_all(self) -> None:
        self.reload_requests += 1

    def register_hotkey(
        self,
        vk: int,
        shift: bool = False,
        ctrl: bool = False,
        alt: bool = False,
        owner: str = "",
    ) -> None:
        combo = (int(vk), bool(shift), bool(ctrl), bool(alt))
        owned = (combo[0], combo[1], combo[2], combo[3], str(owner))
        if owned not in self.registered_hotkey_owners:
            self.registered_hotkey_owners.append(owned)
        if combo not in self.registered_hotkeys:
            self.registered_hotkeys.append(combo)

    def clear_hotkeys_for_owner(self, owner: str) -> int:
        if not owner:
            return 0
        before = len(self.registered_hotkey_owners)
        self.registered_hotkey_owners = [e for e in self.registered_hotkey_owners if e[4] != owner]
        self.registered_hotkeys = list(
            dict.fromkeys((e[0], e[1], e[2], e[3]) for e in self.registered_hotkey_owners)
        )
        return before - len(self.registered_hotkey_owners)

    def clear_registered_hotkeys(self) -> None:
        self.registered_hotkeys.clear()
        self.registered_hotkey_owners.clear()

    def list_registered_hotkeys(self) -> list[dict[str, Any]]:
        out: list[dict[str, Any]] = []
        for vk, shift, ctrl, alt, owner in self.registered_hotkey_owners:
            key_name = (
                f"F{vk - 0x6F}"
                if 0x70 <= vk <= 0x7B
                else (chr(vk) if 0x41 <= vk <= 0x5A or 0x30 <= vk <= 0x39 else f"0x{vk:X}")
            )
            prefix = f"{'Ctrl+' if ctrl else ''}{'Shift+' if shift else ''}{'Alt+' if alt else ''}"
            out.append(
                {
                    "combo": prefix + key_name,
                    "vk": vk,
                    "shift": shift,
                    "ctrl": ctrl,
                    "alt": alt,
                    "owner": owner,
                }
            )
        return out

    def set_subscribed_events(self, event_names: list[str]) -> None:
        self.subscribed_events = set(event_names)

    def ui_upsert_surface(self, spec_json: str) -> bool:
        try:
            spec = json.loads(spec_json)
        except json.JSONDecodeError:
            return False
        if not isinstance(spec, dict) or not spec.get("id"):
            return False
        sid = str(spec["id"])
        self.ui_surfaces[sid] = spec
        return True

    def ui_remove_surface(self, surface_id: str) -> bool:
        return self.ui_surfaces.pop(str(surface_id), None) is not None

    def ui_set_surface_visible(self, surface_id: str, visible: bool = True) -> bool:
        surf = self.ui_surfaces.get(str(surface_id))
        if surf is None:
            return False
        surf["visible"] = bool(visible)
        return True

    def ui_clear_owner(self, owner: str) -> int:
        if not owner:
            return 0
        to_del = [sid for sid, s in self.ui_surfaces.items() if s.get("owner") == owner]
        for sid in to_del:
            del self.ui_surfaces[sid]
        return len(to_del)

    def ui_clear_all(self) -> None:
        self.ui_surfaces.clear()

    def ui_list_surfaces(self) -> list[dict[str, Any]]:
        return [
            {
                "id": sid,
                "title": str(s.get("title", sid)),
                "owner": str(s.get("owner", "")),
                "kind": str(s.get("kind", "hud")),
                "visible": bool(s.get("visible", True)),
                "widget_count": len(s.get("widgets", ())),
            }
            for sid, s in self.ui_surfaces.items()
        ]


_active_backend: Any | None = None


def _resolve_default_backend() -> Any:
    try:
        import _spf_native  # type: ignore[import-not-found]

        return _spf_native
    except ImportError:
        return InMemoryBackend()


def get_backend() -> Any:
    """Return the active native module or test mock backend."""
    global _active_backend
    if _active_backend is None:
        _active_backend = _resolve_default_backend()
    return _active_backend


def game_data_dir() -> Path:
    """The game's `Data`; the "data_root" path is the framework's own folder inside it."""
    root = Path(str(get_backend().get_paths()["data_root"]))
    inside = [part.lower() for part in root.parts[-3:-1]] == ["skse", "plugins"]
    return root.parents[2] if inside else root


def set_backend(backend: Any) -> None:
    """Override the backend implementation (intended for tests and offline tools)."""
    global _active_backend
    _active_backend = backend


def reset_backend() -> None:
    """Reset the cached backend back to auto-detection."""
    global _active_backend
    _active_backend = None


def safe_call(fn: Callable[[], Any], context: str, owner: str | None = None) -> Any:
    """Invoke user code under the watchdog, isolating exceptions (see :mod:`spf.guard`)."""
    from spf import guard

    return guard.run(fn, context, owner)


def json_default(value: Any) -> Any:
    """Forms (snapshots, proxies, papyrus forms) become ``{"form_id": n}``; others ``str()``."""
    for attr in ("form_id", "_form_id"):
        fid = getattr(value, attr, None)
        if isinstance(fid, int) and not isinstance(fid, bool):
            return {"form_id": fid}
    if isinstance(value, dict | list | tuple):
        return value
    if isinstance(getattr(value, "__dataclass_fields__", None), dict):
        return {k: getattr(value, k) for k in value.__dataclass_fields__}
    return str(value)
