"""Public typed Python API wrapping SPF native reads, mutations, combat rules, and Papyrus."""

from __future__ import annotations

import json
import re
import time
import uuid
from collections.abc import Iterable, Sequence
from typing import Any

from spf import module_log
from spf._backend import get_backend, get_current_owner, json_default
from spf.types import (
    PLAYER_FORM_ID,
    ActorExtendedSnapshot,
    ActorSnapshot,
    ActorValueSnapshot,
    CameraSnapshot,
    DamageRule,
    DiagnosticEntry,
    FormDetailsSnapshot,
    FormSnapshot,
    HotkeyBindingInfo,
    InventoryItem,
    NearbyRefSnapshot,
    PapyrusFuture,
    PerfSnapshot,
    ProjectileSnapshot,
    QuestSnapshot,
    WorldSnapshot,
)

_pending_papyrus_futures: dict[str, PapyrusFuture] = {}
_pending_papyrus_deadlines: dict[str, float] = {}

#: Seconds after which an unanswered Papyrus call is failed with a timeout error.
#: The VM can legitimately be slow (heavy script load), but a call can also be lost
#: (e.g. the target unloaded), and an awaiting coroutine must never hang forever.
PAPYRUS_CALL_TIMEOUT_SEC: float = 30.0


def _track_papyrus_future(fut: PapyrusFuture) -> None:
    _pending_papyrus_futures[fut.call_id] = fut
    _pending_papyrus_deadlines[fut.call_id] = time.monotonic() + PAPYRUS_CALL_TIMEOUT_SEC


def expire_papyrus_futures(now: float | None = None) -> int:
    """Fail pending Papyrus futures whose deadline passed. Returns the number expired."""
    if not _pending_papyrus_deadlines:
        return 0
    now = time.monotonic() if now is None else now
    expired = [cid for cid, deadline in _pending_papyrus_deadlines.items() if deadline <= now]
    for cid in expired:
        _pending_papyrus_deadlines.pop(cid, None)
        fut = _pending_papyrus_futures.pop(cid, None)
        if fut is not None:
            fut.resolve(
                ok=False,
                error=f"Papyrus call '{fut.script_name}.{fut.func_name}' timed out "
                f"after {PAPYRUS_CALL_TIMEOUT_SEC:.0f}s",
            )
    return len(expired)


def resolve_papyrus_future(payload: dict[str, Any]) -> bool:
    """Resolve an awaiting PapyrusFuture from a `papyrus_call_result` event."""
    call_id = str(payload.get("call_id", ""))
    fut = _pending_papyrus_futures.pop(call_id, None)
    _pending_papyrus_deadlines.pop(call_id, None)
    if fut is None:
        return False
    fut.resolve(
        ok=bool(payload.get("ok", False)),
        result=payload.get("value"),
        error=payload.get("error"),
    )
    return True


def pending_papyrus_count() -> int:
    return len(_pending_papyrus_futures)


def forget_papyrus_callbacks(owner: str) -> None:
    """A module is gone: its callbacks of calls still under way must not run."""
    for fut in _pending_papyrus_futures.values():
        fut.forget_owner(owner)


def clear_pending_papyrus_futures(reason: str = "Papyrus call cancelled") -> None:
    """Fail (not silently drop) every pending future so done-callbacks still fire."""
    pending = list(_pending_papyrus_futures.values())
    _pending_papyrus_futures.clear()
    _pending_papyrus_deadlines.clear()
    for fut in pending:
        fut.resolve(ok=False, error=reason)


def log_debug(message: str) -> None:
    get_backend().log_debug(str(message))
    module_log.record_current("debug", str(message))


def log_info(message: str) -> None:
    get_backend().log_info(str(message))
    module_log.record_current("info", str(message))


def log_warn(message: str) -> None:
    get_backend().log_warn(str(message))
    module_log.record_current("warn", str(message))


def log_error(message: str) -> None:
    get_backend().log_error(str(message))
    module_log.record_current("error", str(message))


def get_paths() -> dict[str, str]:
    return dict(get_backend().get_paths())


def get_config() -> dict[str, Any]:
    return dict(get_backend().get_config())


def get_form_journal() -> dict[str, Any]:
    """Persisted form edits/clones of the current save: ``{"ops", "clones", "originals"}``."""
    fn = getattr(get_backend(), "get_form_journal", None)
    if not callable(fn):
        return {"ops": [], "clones": {}, "originals": 0}
    try:
        data = json.loads(fn() or "{}")
    except (TypeError, ValueError):
        return {"ops": [], "clones": {}, "originals": 0}
    return data if isinstance(data, dict) else {"ops": [], "clones": {}, "originals": 0}


def get_session_info() -> dict[str, Any]:
    return dict(get_backend().get_session_info())


def is_game_paused() -> bool:
    return bool(get_backend().is_game_paused())


def get_perf_snapshot() -> PerfSnapshot:
    return PerfSnapshot.from_dict(get_backend().get_perf_snapshot())


def get_recent_diagnostics(limit: int = 64) -> list[DiagnosticEntry]:
    raw = get_backend().get_recent_diagnostics(int(limit))
    return [DiagnosticEntry.from_dict(entry) for entry in raw]


def get_player() -> ActorSnapshot | None:
    raw = get_backend().get_player()
    return ActorSnapshot.from_dict(raw) if raw is not None else None


def get_actor(form_id: int = PLAYER_FORM_ID) -> ActorSnapshot | None:
    raw = get_backend().get_actor(int(form_id))
    return ActorSnapshot.from_dict(raw) if raw is not None else None


def get_actor_extended(form_id: int = PLAYER_FORM_ID) -> ActorExtendedSnapshot | None:
    raw = get_backend().get_actor_extended(int(form_id))
    return ActorExtendedSnapshot.from_dict(raw) if raw is not None else None


def has_perk(actor_id: int, perk_id: int) -> bool | None:
    return get_backend().has_perk(int(actor_id), int(perk_id))


def has_spell(actor_id: int, spell_id: int) -> bool | None:
    return get_backend().has_spell(int(actor_id), int(spell_id))


def has_keyword(actor_id: int, keyword_editor_id: str) -> bool | None:
    return get_backend().has_keyword(int(actor_id), str(keyword_editor_id))


def get_detection_level(observer_id: int, target_id: int) -> int | None:
    return get_backend().get_detection_level(int(observer_id), int(target_id))


def get_references_in_range(
    origin_id: int = PLAYER_FORM_ID,
    radius: float = 1024.0,
    max_results: int = 64,
    *,
    actors_only: bool = False,
    base_form_types: Iterable[int] | None = None,
    include_disabled: bool = False,
) -> list[NearbyRefSnapshot] | None:
    """Nearest refs within `radius` (at most 256). `base_form_types` keeps only refs whose base
    object has one of these types (46 ALCH, 32 MISC...); it filters before the cap, so use it in
    busy cells instead of filtering a big list in Python. Disabled refs (invisible: picked up
    items, quest NPCs whose quest has not started) are skipped unless `include_disabled`."""
    raw = get_backend().get_references_in_range(
        int(origin_id),
        float(radius),
        int(max_results),
        bool(actors_only),
        [int(t) for t in base_form_types or ()],
        bool(include_disabled),
    )
    if raw is None:
        return None
    return [NearbyRefSnapshot.from_dict(item) for item in raw]


def get_crosshair_ref() -> NearbyRefSnapshot | None:
    """Return the reference or actor currently targeted by the player crosshair, or None."""
    raw = get_backend().get_crosshair_ref()
    return NearbyRefSnapshot.from_dict(raw) if raw is not None else None


def get_projectiles(shooter_id: int = 0, max_results: int = 16) -> list[ProjectileSnapshot]:
    """Projectiles in flight (arrows, spell missiles...), optionally only one shooter's.

    `shooter_id=0` returns everyone's. Poll it to follow a shot: `pos` and `velocity`
    every frame, and `has_impact` / `impact_pos` / `impact_ref_id` once it hits something.
    """
    raw = get_backend().get_projectiles(int(shooter_id), int(max_results))
    return [ProjectileSnapshot.from_dict(p) for p in raw or []]


def get_camera() -> CameraSnapshot | None:
    """Return the player camera position and view direction (world space), or None.

    Use it to aim rays where the player looks, also in third person, where the
    character's own facing differs from the camera.
    """
    raw = get_backend().get_camera()
    return CameraSnapshot.from_dict(raw) if raw is not None else None


def get_graph_var_float(actor_id: int, var_name: str) -> float | None:
    return get_backend().get_graph_var_float(int(actor_id), str(var_name))


def get_graph_var_int(actor_id: int, var_name: str) -> int | None:
    return get_backend().get_graph_var_int(int(actor_id), str(var_name))


def get_graph_var_bool(actor_id: int, var_name: str) -> bool | None:
    return get_backend().get_graph_var_bool(int(actor_id), str(var_name))


def get_actor_value(form_id: int, av_name: str) -> ActorValueSnapshot | None:
    raw = get_backend().get_actor_value(int(form_id), str(av_name))
    return ActorValueSnapshot.from_dict(raw) if raw is not None else None


def get_game_language() -> str:
    """Language the game runs in, as in its INI and in lower case: "english", "russian"...

    A translated modpack may run on another one, so let the player choose as well.
    """
    ask = getattr(get_backend(), "game_language", None)
    return str(ask()).strip().lower() if callable(ask) else ""


def lookup_form(form_id: int) -> FormSnapshot | None:
    raw = get_backend().lookup_form(int(form_id))
    return FormSnapshot.from_dict(raw) if raw is not None else None


def lookup_form_by_editor_id(editor_id: str) -> FormSnapshot | None:
    raw = get_backend().lookup_form_by_editor_id(str(editor_id))
    return FormSnapshot.from_dict(raw) if raw is not None else None


def lookup_form_by_mod_and_id(plugin_name: str, local_form_id: int) -> FormSnapshot | None:
    raw = get_backend().lookup_form_by_mod_and_id(str(plugin_name), int(local_form_id))
    return FormSnapshot.from_dict(raw) if raw is not None else None


def resolve_stable_key(stable_key: str) -> FormSnapshot | None:
    raw = get_backend().lookup_form_by_stable_key(str(stable_key))
    return FormSnapshot.from_dict(raw) if raw is not None else None


def get_world() -> WorldSnapshot | None:
    raw = get_backend().get_world()
    return WorldSnapshot.from_dict(raw) if raw is not None else None


def get_inventory(form_id: int = PLAYER_FORM_ID, limit: int = 256) -> list[InventoryItem] | None:
    raw = get_backend().get_inventory(int(form_id), int(limit))
    if raw is None:
        return None
    return [InventoryItem.from_dict(item) for item in raw]


def restore_actor_value(form_id: int, av_name: str, amount: float) -> bool:
    return bool(get_backend().restore_actor_value(int(form_id), str(av_name), float(amount)))


def damage_actor_value(form_id: int, av_name: str, amount: float) -> bool:
    return bool(get_backend().damage_actor_value(int(form_id), str(av_name), float(amount)))


def mod_actor_value(form_id: int, av_name: str, amount: float) -> bool:
    return bool(get_backend().mod_actor_value(int(form_id), str(av_name), float(amount)))


def show_notification(text: str) -> bool:
    return bool(get_backend().show_notification(str(text)))


def print_console(text: str) -> bool:
    return bool(get_backend().print_console(str(text)))


def add_item(actor_id: int, item_id: int, count: int, silent: bool = True) -> bool:
    return bool(get_backend().add_item(int(actor_id), int(item_id), int(count), bool(silent)))


def remove_item(actor_id: int, item_id: int, count: int, silent: bool = True) -> bool:
    return bool(get_backend().remove_item(int(actor_id), int(item_id), int(count), bool(silent)))


def add_spell(actor_id: int, spell_id: int) -> bool:
    return bool(get_backend().add_spell(int(actor_id), int(spell_id)))


def remove_spell(actor_id: int, spell_id: int) -> bool:
    return bool(get_backend().remove_spell(int(actor_id), int(spell_id)))


def cast_spell(
    caster_id: int,
    spell_id: int,
    target_id: int = 0,
    effectiveness: float = 1.0,
    magnitude_override: float = 0.0,
) -> bool:
    return bool(
        get_backend().cast_spell(
            int(caster_id),
            int(spell_id),
            int(target_id),
            float(effectiveness),
            float(magnitude_override),
        )
    )


def dispel_spell(actor_id: int, spell_id: int, caster_id: int = 0) -> bool:
    return bool(get_backend().dispel_spell(int(actor_id), int(spell_id), int(caster_id)))


def equip_item(
    actor_id: int,
    item_id: int,
    count: int = 1,
    *,
    force: bool = False,
    silent: bool = False,
) -> bool:
    return bool(
        get_backend().equip_item(int(actor_id), int(item_id), int(count), bool(force), bool(silent))
    )


def unequip_item(
    actor_id: int,
    item_id: int,
    count: int = 1,
    *,
    force: bool = False,
    silent: bool = False,
) -> bool:
    return bool(
        get_backend().unequip_item(
            int(actor_id), int(item_id), int(count), bool(force), bool(silent)
        )
    )


def equip_spell(actor_id: int, spell_id: int, equip_slot_id: int = 0) -> bool:
    return bool(get_backend().equip_spell(int(actor_id), int(spell_id), int(equip_slot_id)))


def equip_shout(actor_id: int, shout_id: int) -> bool:
    return bool(get_backend().equip_shout(int(actor_id), int(shout_id)))


def set_graph_var_float(actor_id: int, var_name: str, value: float) -> bool:
    return bool(get_backend().set_graph_var_float(int(actor_id), str(var_name), float(value)))


def set_graph_var_int(actor_id: int, var_name: str, value: int) -> bool:
    return bool(get_backend().set_graph_var_int(int(actor_id), str(var_name), int(value)))


def set_graph_var_bool(actor_id: int, var_name: str, value: bool) -> bool:
    return bool(get_backend().set_graph_var_bool(int(actor_id), str(var_name), bool(value)))


def send_animation_event(actor_id: int, event_name: str) -> bool:
    return bool(get_backend().send_animation_event(int(actor_id), str(event_name)))


def place_at_me(
    base_form_id: int,
    *,
    anchor_id: int = PLAYER_FORM_ID,
    force_persist: bool = False,
    initially_disabled: bool = False,
) -> NearbyRefSnapshot | None:
    """Spawn `base_form_id` at `anchor_id` synchronously and return the created reference."""
    raw = get_backend().place_at_me(
        int(anchor_id), int(base_form_id), bool(force_persist), bool(initially_disabled)
    )
    return NearbyRefSnapshot.from_dict(raw) if raw is not None else None


def set_position(ref_id: int, x: float, y: float, z: float) -> bool:
    return bool(get_backend().set_position(int(ref_id), float(x), float(y), float(z)))


def set_angle(ref_id: int, x: float, y: float, z: float) -> bool:
    return bool(get_backend().set_angle(int(ref_id), float(x), float(y), float(z)))


def move_to(
    ref_id: int,
    target_ref_id: int,
    offset_x: float = 0.0,
    offset_y: float = 0.0,
    offset_z: float = 0.0,
) -> bool:
    return bool(
        get_backend().move_to(
            int(ref_id),
            int(target_ref_id),
            float(offset_x),
            float(offset_y),
            float(offset_z),
        )
    )


def translate_to(
    ref_id: int,
    x: float,
    y: float,
    z: float,
    angle_x: float = 0.0,
    angle_y: float = 0.0,
    angle_z: float = 0.0,
    speed: float = 250.0,
    max_rot_speed: float = 0.0,
) -> PapyrusFuture:
    """Smoothly move `ref_id` to world coordinates via `ObjectReference.TranslateTo`."""
    return call_papyrus_method(
        int(ref_id),
        "ObjectReference",
        "TranslateTo",
        float(x),
        float(y),
        float(z),
        float(angle_x),
        float(angle_y),
        float(angle_z),
        float(speed),
        float(max_rot_speed),
    )


def stop_translation(ref_id: int) -> PapyrusFuture:
    """Stop any running `TranslateTo` interpolation on `ref_id`."""
    return call_papyrus_method(int(ref_id), "ObjectReference", "StopTranslation")


def set_scale(ref_id: int, scale: float) -> bool:
    return bool(get_backend().set_scale(int(ref_id), float(scale)))


def set_disabled(ref_id: int, disabled: bool = True) -> bool:
    return bool(get_backend().set_disabled(int(ref_id), bool(disabled)))


def delete_reference(ref_id: int) -> bool:
    return bool(get_backend().delete_reference(int(ref_id)))


def evaluate_package(actor_id: int, *, immediate: bool = False, reset_ai: bool = False) -> bool:
    return bool(get_backend().evaluate_package(int(actor_id), bool(immediate), bool(reset_ai)))


def start_combat(actor_id: int, target_id: int) -> bool:
    return bool(get_backend().start_combat(int(actor_id), int(target_id)))


def stop_combat(actor_id: int) -> bool:
    return bool(get_backend().stop_combat(int(actor_id)))


def is_in_dialogue_with_player(actor_id: int = 0) -> bool | None:
    return get_backend().is_in_dialogue_with_player(int(actor_id))


def get_dialogue_speaker() -> NearbyRefSnapshot | None:
    """Return the NPC reference currently conversing with the player, or None."""
    raw = get_backend().get_dialogue_speaker()
    return NearbyRefSnapshot.from_dict(raw) if raw is not None else None


def get_quest(quest_id: int) -> QuestSnapshot | None:
    raw = get_backend().get_quest(int(quest_id))
    return QuestSnapshot.from_dict(raw) if raw is not None else None


def is_quest_stage_done(quest_id: int, stage: int) -> bool | None:
    return get_backend().is_quest_stage_done(int(quest_id), int(stage))


def get_quest_alias_ref(quest_id: int, alias: int | str) -> NearbyRefSnapshot | None:
    alias_id = int(alias) if isinstance(alias, int) else 0
    alias_name = "" if isinstance(alias, int) else str(alias)
    raw = get_backend().get_quest_alias_ref(int(quest_id), alias_id, alias_name)
    return NearbyRefSnapshot.from_dict(raw) if raw is not None else None


def start_quest(quest_id: int) -> bool:
    return bool(get_backend().start_quest(int(quest_id)))


def stop_quest(quest_id: int) -> bool:
    return bool(get_backend().stop_quest(int(quest_id)))


def reset_quest(quest_id: int) -> bool:
    return bool(get_backend().reset_quest(int(quest_id)))


def force_ref_into_alias(quest_id: int, alias: int | str, ref_id: int) -> bool:
    alias_id = int(alias) if isinstance(alias, int) else 0
    alias_name = "" if isinstance(alias, int) else str(alias)
    return bool(
        get_backend().force_ref_into_alias(int(quest_id), alias_id, int(ref_id), alias_name)
    )


def set_quest_stage(quest_id: int, stage: int) -> PapyrusFuture:
    """Advance `quest_id` to `stage` via Papyrus `Quest.SetStage` (runs CK fragments)."""
    return call_papyrus_method(int(quest_id), "Quest", "SetStage", int(stage))


def set_quest_objective_displayed(
    quest_id: int, objective: int, displayed: bool = True, force: bool = False
) -> PapyrusFuture:
    return call_papyrus_method(
        int(quest_id),
        "Quest",
        "SetObjectiveDisplayed",
        int(objective),
        bool(displayed),
        bool(force),
    )


def set_quest_objective_completed(
    quest_id: int, objective: int, completed: bool = True
) -> PapyrusFuture:
    return call_papyrus_method(
        int(quest_id), "Quest", "SetObjectiveCompleted", int(objective), bool(completed)
    )


def set_quest_objective_failed(quest_id: int, objective: int, failed: bool = True) -> PapyrusFuture:
    return call_papyrus_method(
        int(quest_id), "Quest", "SetObjectiveFailed", int(objective), bool(failed)
    )


def list_registered_hotkeys() -> list[HotkeyBindingInfo]:
    """Return all currently registered Python hotkey bindings and their owners."""
    return [HotkeyBindingInfo.from_dict(item) for item in get_backend().list_registered_hotkeys()]


def get_global_value(global_id: int) -> float | None:
    return get_backend().get_global_value(int(global_id))


def set_global_value(global_id: int, value: float) -> bool:
    return bool(get_backend().set_global_value(int(global_id), float(value)))


def set_game_hour(hour: float) -> bool:
    return bool(get_backend().set_game_hour(float(hour)))


def set_time_scale(scale: float) -> bool:
    return bool(get_backend().set_time_scale(float(scale)))


def get_faction_rank(actor_id: int, faction_id: int) -> int | None:
    return get_backend().get_faction_rank(int(actor_id), int(faction_id))


def set_faction_rank(actor_id: int, faction_id: int, rank: int = 0) -> bool:
    return bool(get_backend().set_faction_rank(int(actor_id), int(faction_id), int(rank)))


def remove_from_faction(actor_id: int, faction_id: int) -> bool:
    return bool(get_backend().remove_from_faction(int(actor_id), int(faction_id)))


def force_weather(weather_id: int, *, override: bool = True) -> bool:
    return bool(get_backend().force_weather(int(weather_id), bool(override)))


def release_weather_override() -> bool:
    return bool(get_backend().release_weather_override())


def set_activation_blocked(ref_id: int, blocked: bool = True) -> bool:
    return bool(get_backend().set_activation_blocked(int(ref_id), bool(blocked)))


def set_essential(actor_or_npc_id: int, essential: bool = True) -> bool:
    return bool(get_backend().set_essential(int(actor_or_npc_id), bool(essential)))


def set_protected(actor_or_npc_id: int, protected: bool = True) -> bool:
    return bool(get_backend().set_protected(int(actor_or_npc_id), bool(protected)))


def get_form_details(form_id: int) -> FormDetailsSnapshot | None:
    """Return extended metadata, keywords, weapon/armor/spell stats for `form_id`."""
    raw = get_backend().get_form_details(int(form_id))
    return FormDetailsSnapshot.from_dict(raw) if raw is not None else None


def clone_form(template_form_id: int, editor_id: str = "") -> FormSnapshot | None:
    """Clone `template_form_id` in memory at runtime (`0xFFxxxxxx` dynamic form)."""
    raw = get_backend().clone_form(int(template_form_id), str(editor_id))
    return FormSnapshot.from_dict(raw) if raw is not None else None


def set_form_name(form_id: int, name: str) -> bool:
    return bool(get_backend().set_form_name(int(form_id), str(name)))


def set_form_value(form_id: int, value: int) -> bool:
    return bool(get_backend().set_form_value(int(form_id), int(value)))


def set_form_weight(form_id: int, weight: float) -> bool:
    return bool(get_backend().set_form_weight(int(form_id), float(weight)))


def add_keyword_to_form(form_id: int, keyword: str | int) -> bool:
    kw_spec = f"0x{keyword:X}" if isinstance(keyword, int) else str(keyword)
    ok = bool(get_backend().add_keyword_to_form(int(form_id), kw_spec))
    if ok:
        from spf.behaviors import behavior_manager

        behavior_manager.invalidate_form(form_id)
    return ok


def remove_keyword_from_form(form_id: int, keyword: str | int) -> bool:
    kw_spec = f"0x{keyword:X}" if isinstance(keyword, int) else str(keyword)
    ok = bool(get_backend().remove_keyword_from_form(int(form_id), kw_spec))
    if ok:
        from spf.behaviors import behavior_manager

        behavior_manager.invalidate_form(form_id)
    return ok


def edit_weapon(
    weapon_id: int,
    *,
    damage: int | None = None,
    speed: float | None = None,
    reach: float | None = None,
    stagger: float | None = None,
    crit_damage: int | None = None,
) -> bool:
    return bool(
        get_backend().edit_weapon(
            int(weapon_id),
            int(damage) if damage is not None else None,
            float(speed) if speed is not None else None,
            float(reach) if reach is not None else None,
            float(stagger) if stagger is not None else None,
            int(crit_damage) if crit_damage is not None else None,
        )
    )


def edit_armor(armor_id: int, armor_rating: float) -> bool:
    return bool(get_backend().edit_armor(int(armor_id), float(armor_rating)))


def edit_spell(
    spell_id: int,
    *,
    cost_override: int | None = None,
    charge_time: float | None = None,
    cast_duration: float | None = None,
    range_val: float | None = None,
) -> bool:
    return bool(
        get_backend().edit_spell(
            int(spell_id),
            int(cost_override) if cost_override is not None else None,
            float(charge_time) if charge_time is not None else None,
            float(cast_duration) if cast_duration is not None else None,
            float(range_val) if range_val is not None else None,
        )
    )


def add_damage_rule(
    rule_id: str,
    *,
    target_form_id: int = 0,
    attacker_form_id: int = 0,
    target_player_only: bool = False,
    attacker_player_only: bool = False,
    multiplier: float = 1.0,
    flat_delta: float = 0.0,
    cancel: bool = False,
    duration_ms: int = 0,
    session_bound: bool = True,
    owner: str | None = None,
) -> None:
    resolved_owner = owner if owner is not None else (get_current_owner() or "")
    get_backend().combat_add_rule(
        str(rule_id),
        int(target_form_id),
        int(attacker_form_id),
        bool(target_player_only),
        bool(attacker_player_only),
        float(multiplier),
        float(flat_delta),
        bool(cancel),
        int(duration_ms),
        bool(session_bound),
        str(resolved_owner),
    )


def remove_damage_rule(rule_id: str) -> bool:
    return bool(get_backend().combat_remove_rule(str(rule_id)))


def clear_damage_rules() -> None:
    get_backend().combat_clear_rules()


def list_damage_rules() -> list[DamageRule]:
    return [DamageRule.from_dict(r) for r in get_backend().combat_list_rules()]


def dispatch_papyrus_static(script_name: str, func_name: str) -> bool:
    return bool(get_backend().dispatch_papyrus_static(str(script_name), str(func_name)))


def call_papyrus_static(script_name: str, func_name: str, *args: Any) -> PapyrusFuture:
    """Invoke a static Papyrus function with typed args and return an async PapyrusFuture."""
    call_id = uuid.uuid4().hex
    fut = PapyrusFuture(call_id=call_id, script_name=script_name, func_name=func_name)
    _track_papyrus_future(fut)
    args_json = json.dumps(list(args), ensure_ascii=False, default=json_default)
    ok = bool(
        get_backend().dispatch_papyrus_static_ex(
            str(script_name), str(func_name), args_json, call_id
        )
    )
    if not ok:
        _pending_papyrus_futures.pop(call_id, None)
        _pending_papyrus_deadlines.pop(call_id, None)
        fut.dispatched = False
        fut.resolve(ok=False, error="Failed to enqueue Papyrus static call")
    return fut


def call_papyrus_method(
    form_id: int, script_name: str, func_name: str, *args: Any
) -> PapyrusFuture:
    """Invoke an instance Papyrus method attached to `form_id` and return a PapyrusFuture."""
    call_id = uuid.uuid4().hex
    fut = PapyrusFuture(call_id=call_id, script_name=script_name, func_name=func_name)
    _track_papyrus_future(fut)
    args_json = json.dumps(list(args), ensure_ascii=False, default=json_default)
    ok = bool(
        get_backend().dispatch_papyrus_method(
            int(form_id), str(script_name), str(func_name), args_json, call_id
        )
    )
    if not ok:
        _pending_papyrus_futures.pop(call_id, None)
        _pending_papyrus_deadlines.pop(call_id, None)
        fut.dispatched = False
        fut.resolve(ok=False, error="Failed to enqueue Papyrus method call")
    return fut


def papyrus_form(form_id: int) -> dict[str, int]:
    """Wrap a Skyrim FormID as a typed Form reference for Papyrus calls and arrays."""
    return {"form_id": int(form_id)}


def papyrus_handle(vm_handle: int, class_name: str = "Form") -> dict[str, Any]:
    """Wrap a Papyrus VMHandle (`ActiveMagicEffect`, `ReferenceAlias`, ...) as a script arg."""
    return {"vm_handle": int(vm_handle), "class_name": str(class_name)}


def call_papyrus_handle_method(
    vm_handle: int, script_name: str, func_name: str, *args: Any
) -> PapyrusFuture:
    """Invoke a Papyrus method directly on a VMHandle (`ActiveMagicEffect` / `ReferenceAlias`)."""
    call_id = uuid.uuid4().hex
    fut = PapyrusFuture(call_id=call_id, script_name=script_name, func_name=func_name)
    _track_papyrus_future(fut)
    args_json = json.dumps(list(args), ensure_ascii=False, default=json_default)
    ok = bool(
        get_backend().dispatch_papyrus_method_handle(
            int(vm_handle), str(script_name), str(func_name), args_json, call_id
        )
    )
    if not ok:
        _pending_papyrus_futures.pop(call_id, None)
        _pending_papyrus_deadlines.pop(call_id, None)
        fut.dispatched = False
        fut.resolve(ok=False, error="Failed to enqueue Papyrus handle method call")
    return fut


def get_papyrus_property(
    script_name: str,
    prop_name: str,
    *,
    form_id: int = 0,
    vm_handle: int = 0,
    default: Any = None,
) -> Any:
    """Synchronously read a property value from a bound Papyrus script instance."""
    raw = get_backend().get_papyrus_property(
        int(form_id), int(vm_handle), str(script_name), str(prop_name)
    )
    if raw is None:
        return default
    try:
        return json.loads(raw)
    except json.JSONDecodeError:
        return default


def set_papyrus_property(
    script_name: str,
    prop_name: str,
    value: Any,
    *,
    form_id: int = 0,
    vm_handle: int = 0,
) -> bool:
    """Set a property value on a bound Papyrus script instance on the GameThread."""
    val_json = json.dumps(value, ensure_ascii=False)
    return bool(
        get_backend().set_papyrus_property(
            int(form_id), int(vm_handle), str(script_name), str(prop_name), val_json
        )
    )


PAPYRUS_MAX_ARRAY = 32767


def papyrus_split_chunks(items: Sequence[Any], *, chunk_size: int = 128) -> list[list[Any]]:
    """Split a sequence into slices. The default 128 matches arrays a Papyrus script can create
    itself (``new Int[128]``); natives accept up to ``PAPYRUS_MAX_ARRAY`` (32767) elements."""
    size = max(1, min(PAPYRUS_MAX_ARRAY, int(chunk_size)))
    data = list(items)
    return [data[i : i + size] for i in range(0, len(data), size)]


async def call_papyrus_chunked(
    script_name: str,
    func_name: str,
    items: Sequence[Any],
    *,
    element_type: str | None = None,
    form_id: int = 0,
    vm_handle: int = 0,
    chunk_size: int = 128,
    extra_args: tuple[Any, ...] = (),
) -> list[Any]:
    """Bypass Skyrim's 128-element Papyrus array cap by dispatching chunked calls sequentially."""
    chunks = papyrus_split_chunks(items, chunk_size=chunk_size)
    results: list[Any] = []
    for chunk in chunks:
        arg = papyrus_array(element_type, chunk) if element_type else chunk
        if vm_handle:
            res = await call_papyrus_handle_method(
                vm_handle, script_name, func_name, arg, *extra_args
            )
        elif form_id:
            res = await call_papyrus_method(form_id, script_name, func_name, arg, *extra_args)
        else:
            res = await call_papyrus_static(script_name, func_name, arg, *extra_args)
        results.append(res)
    return results


def papyrus_mailbox_write_json(channel: str, value: Any, *, chunk_size: int = 16000) -> int:
    """Write arbitrarily large JSON payloads to the C++ chunk mailbox for `SPF_Bridge`."""
    payload = json.dumps(value, ensure_ascii=False)
    step = max(256, int(chunk_size))
    backend = get_backend()
    backend.papyrus_clear_chunks(str(channel))
    count = 0
    for i in range(0, len(payload), step):
        count = int(backend.papyrus_push_chunk(str(channel), payload[i : i + step]))
    return count


def papyrus_mailbox_read_json(channel: str, *, clear: bool = False, default: Any = None) -> Any:
    """Read and reassemble a chunked JSON payload pushed from Papyrus `SPF_Bridge.PushChunk`."""
    backend = get_backend()
    chunks = backend.papyrus_get_chunks(str(channel))
    if clear:
        backend.papyrus_clear_chunks(str(channel))
    if not chunks:
        return default
    raw = "".join(str(c) for c in chunks)
    try:
        return json.loads(raw)
    except json.JSONDecodeError:
        return raw


def generate_papyrus_bridge_script(
    script_name: str,
    *,
    extends: str = "Quest",
    event_prefix: str = "spf",
    events: Sequence[str] | None = None,
) -> str:
    """Generate a ready-to-compile CK `.psc` bridge script forwarding events to `SPF_Bridge`."""
    clean_name = re.sub(r"[^A-Za-z0-9_]", "_", script_name.strip()) or "SPF_AutoBridge"
    selected = (
        tuple(events) if events is not None else _DEFAULT_PSC_EVENTS.get(extends, ("OnInit",))
    )
    lines = [
        f"Scriptname {clean_name} extends {extends}",
        "",
        "; Auto-generated by The Elder Python Scrolls (SPF).",
        "",
    ]
    for ev in selected:
        body = _PSC_EVENT_TEMPLATES.get(ev)
        if body is None:
            continue
        lines.extend(line.replace("{prefix}", event_prefix) for line in body)
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


_DEFAULT_PSC_EVENTS: dict[str, tuple[str, ...]] = {
    "Quest": ("OnInit", "OnStageSet", "OnUpdate"),
    "ObjectReference": ("OnInit", "OnActivate", "OnHit", "OnLoad"),
    "ReferenceAlias": ("OnInit", "OnActivate", "OnHit", "OnDeath"),
    "ActiveMagicEffect": ("OnEffectStart", "OnEffectFinish", "OnUpdate"),
}

_PSC_EVENT_TEMPLATES: dict[str, tuple[str, ...]] = {
    "OnInit": (
        "Event OnInit()",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_init", Self)',
        "EndEvent",
    ),
    "OnStageSet": (
        "Event OnStageSet(Int aiStageID, Int aiItemID)",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_stage", Self, '
        '"{\\"stage\\":" + aiStageID + ",\\"item\\":" + aiItemID + "}")',
        "EndEvent",
    ),
    "OnActivate": (
        "Event OnActivate(ObjectReference akActionRef)",
        "    Int actId = 0",
        "    If akActionRef != None",
        "        actId = akActionRef.GetFormID()",
        "    EndIf",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_activate", Self, '
        '"{\\"activator_id\\":" + actId + "}")',
        "EndEvent",
    ),
    "OnHit": (
        "Event OnHit(ObjectReference akAggressor, Form akSource, Projectile akProjectile, "
        "Bool abPowerAttack, Bool abSneakAttack, Bool abBashAttack, Bool abHitBlocked)",
        "    Int aggId = 0",
        "    If akAggressor != None",
        "        aggId = akAggressor.GetFormID()",
        "    EndIf",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_hit", Self, "{\\"cause_id\\":" + aggId + "}")',
        "EndEvent",
    ),
    "OnLoad": (
        "Event OnLoad()",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_load", Self)',
        "EndEvent",
    ),
    "OnDeath": (
        "Event OnDeath(Actor akKiller)",
        "    Int killerId = 0",
        "    If akKiller != None",
        "        killerId = akKiller.GetFormID()",
        "    EndIf",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_death", Self, '
        '"{\\"killer_id\\":" + killerId + "}")',
        "EndEvent",
    ),
    "OnEffectStart": (
        "Event OnEffectStart(Actor akTarget, Actor akCaster)",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_effect_start", akTarget)',
        "EndEvent",
    ),
    "OnEffectFinish": (
        "Event OnEffectFinish(Actor akTarget, Actor akCaster)",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_effect_finish", akTarget)',
        "EndEvent",
    ),
    "OnUpdate": (
        "Event OnUpdate()",
        '    SPF_Bridge.EmitEventWithForm("{prefix}_update", Self)',
        "EndEvent",
    ),
}


def papyrus_array(element_type: str, values: list[Any] | tuple[Any, ...]) -> dict[str, Any]:
    """Wrap an explicit typed array (`Int`, `Float`, `String`, `Bool`, `Form`, `Actor`, ...)."""
    return {"array_type": str(element_type), "values": list(values)}


def send_mod_event(
    event_name: str,
    str_arg: str = "",
    num_arg: float = 0.0,
    sender_form_id: int = 0,
) -> bool:
    """Broadcast an SKSE ModCallbackEvent (`SendModEvent`) for Papyrus mods and plugins."""
    return bool(
        get_backend().send_mod_event(
            str(event_name), str(str_arg), float(num_arg), int(sender_form_id)
        )
    )


def emit_event(
    name: str,
    payload: dict[str, Any] | None = None,
    *,
    source: str = "python",
) -> None:
    payload_json = json.dumps(payload or {}, ensure_ascii=False)
    get_backend().emit_synthetic_event(str(name), str(source), payload_json)


def request_reload_all() -> None:
    get_backend().request_reload_all()
