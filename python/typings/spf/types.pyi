from __future__ import annotations

from collections.abc import Callable, Generator
from pathlib import Path
from typing import Any

PLAYER_FORM_ID: int

class Vec3:
    x: float
    y: float
    z: float
    def __init__(self, x: float, y: float, z: float) -> None: ...
    @classmethod
    def from_dict(cls, data: dict[str, Any] | None) -> Vec3: ...

class ActorSnapshot:
    form_id: int
    stable_key: str
    name: str
    editor_id: str
    level: int
    is_player: bool
    is_dead: bool
    is_in_combat: bool
    is_sneaking: bool
    health: float
    max_health: float
    magicka: float
    max_magicka: float
    stamina: float
    max_stamina: float
    pos: Vec3
    angle: Vec3
    cell_form_id: int
    cell_name: str
    worldspace_form_id: int
    worldspace_name: str
    gold_count: int
    @property
    def health_pct(self) -> float: ...
    @property
    def magicka_pct(self) -> float: ...
    @property
    def stamina_pct(self) -> float: ...
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorSnapshot: ...

class FactionRank:
    form_id: int
    editor_id: str
    name: str
    rank: int
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> FactionRank: ...

class ActiveEffectSnapshot:
    base_effect_form_id: int
    base_effect_editor_id: str
    name: str
    spell_form_id: int
    magnitude: float
    duration: float
    elapsed_seconds: float
    inactive: bool
    dispelled: bool
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActiveEffectSnapshot: ...

class ActorExtendedSnapshot:
    valid: bool
    form_id: int
    race_form_id: int
    race_editor_id: str
    race_name: str
    combat_target_form_id: int
    current_package_form_id: int
    current_package_editor_id: str
    keywords: tuple[str, ...]
    factions: tuple[FactionRank, ...]
    active_effects: tuple[ActiveEffectSnapshot, ...]
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorExtendedSnapshot: ...

class NearbyRefSnapshot:
    form_id: int
    stable_key: str
    name: str
    editor_id: str
    form_type: int
    is_actor: bool
    is_dead: bool
    distance: float
    pos: Vec3
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NearbyRefSnapshot: ...

class ActorValueSnapshot:
    valid: bool
    name: str
    current: float
    base: float
    permanent: float
    max: float
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorValueSnapshot: ...

class FormSnapshot:
    valid: bool
    form_id: int
    local_form_id: int
    plugin_name: str
    stable_key: str
    form_type: int
    editor_id: str
    name: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> FormSnapshot: ...

class FormDetailsSnapshot:
    valid: bool
    form_id: int
    local_form_id: int
    plugin_name: str
    stable_key: str
    form_type: int
    editor_id: str
    name: str
    value: int
    weight: float
    keywords: tuple[str, ...]
    attack_damage: int | None
    weapon_speed: float | None
    weapon_reach: float | None
    weapon_stagger: float | None
    crit_damage: int | None
    armor_rating: float | None
    spell_cost: int | None
    spell_charge_time: float | None
    spell_cast_duration: float | None
    spell_range: float | None
    is_essential: bool | None
    is_protected: bool | None
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> FormDetailsSnapshot: ...

class WorldSnapshot:
    valid: bool
    game_hour: float
    days_passed: float
    time_scale: float
    weather_form_id: int
    weather_editor_id: str
    cell_form_id: int
    cell_name: str
    worldspace_form_id: int
    worldspace_name: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> WorldSnapshot: ...

class InventoryItem:
    form_id: int
    stable_key: str
    name: str
    editor_id: str
    form_type: int
    count: int
    worn: bool
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> InventoryItem: ...

class EventContext:
    name: str
    source: str
    timestamp_ms: int
    session_gen: int
    payload: dict[str, Any]
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> EventContext: ...

class DamageRule:
    id: str
    target_form_id: int
    attacker_form_id: int
    target_player_only: bool
    attacker_player_only: bool
    multiplier: float
    flat_delta: float
    cancel: bool
    expires_ms: int
    session_bound: bool
    owner: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> DamageRule: ...

class NativeCommandSpec:
    name: str
    doc: str
    signature: dict[str, Any]
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NativeCommandSpec: ...

class NativePluginSpec:
    id: str
    version: str
    commands: tuple[NativeCommandSpec, ...]
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NativePluginSpec: ...

class OptionalPluginStatus:
    name: str
    dll_name: str
    loaded: bool
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> OptionalPluginStatus: ...

class PapyrusFuture:
    call_id: str
    script_name: str
    func_name: str
    dispatched: bool
    done: bool
    ok: bool
    result: Any
    error: str | None
    def add_done_callback(self, callback: Callable[[PapyrusFuture], Any]) -> None: ...
    def resolve(self, *, ok: bool, result: Any = ..., error: str | None = ...) -> None: ...
    def __await__(self) -> Generator[PapyrusFuture, None, Any]: ...

class ModuleManifest:
    id: str
    name: str
    version: str
    entry: str
    trust_level: str
    enabled: bool
    reloadable: bool
    description: str
    dependencies: tuple[str, ...]
    @classmethod
    def from_dict(cls, data: dict[str, Any], fallback_id: str = ...) -> ModuleManifest: ...
    @classmethod
    def from_file(cls, manifest_path: Path) -> ModuleManifest: ...

class DiagnosticEntry:
    timestamp_ms: int
    level: str
    category: str
    message: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> DiagnosticEntry: ...

class PerfSnapshot:
    events_received: int
    events_dropped: int
    tasks_queued: int
    tasks_executed: int
    tasks_dropped: int
    sync_queries: int
    sync_query_timeouts: int
    last_game_thread_drain_us: int
    max_game_thread_drain_us: int
    reload_count: int
    python_errors: int
    event_queue_depth: int
    task_queue_depth: int
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> PerfSnapshot: ...

class QuestObjectiveSnapshot:
    index: int
    state: int
    state_name: str
    display_text: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> QuestObjectiveSnapshot: ...

class QuestAliasSnapshot:
    alias_id: int
    name: str
    type: str
    ref_form_id: int
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> QuestAliasSnapshot: ...

class QuestSnapshot:
    valid: bool
    form_id: int
    stable_key: str
    editor_id: str
    name: str
    current_stage: int
    is_running: bool
    is_enabled: bool
    is_completed: bool
    is_active: bool
    is_starting: bool
    is_stopping: bool
    is_stopped: bool
    executed_stages: tuple[int, ...]
    objectives: tuple[QuestObjectiveSnapshot, ...]
    aliases: tuple[QuestAliasSnapshot, ...]
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> QuestSnapshot: ...

class HotkeyBindingInfo:
    combo: str
    vk: int
    shift: bool
    ctrl: bool
    alt: bool
    owner: str
    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> HotkeyBindingInfo: ...
