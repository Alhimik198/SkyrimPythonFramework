"""Typed immutable data snapshots and manifest models for SPF."""

from __future__ import annotations

import json
from collections.abc import Callable, Generator
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

PLAYER_FORM_ID: int = 0x14

# ActorState::ATTACK_STATE_ENUM
ATTACK_STATE_NONE: int = 0
ATTACK_STATE_BOW_DRAW: int = 8
ATTACK_STATE_BOW_ATTACHED: int = 9
ATTACK_STATE_BOW_DRAWN: int = 10
ATTACK_STATE_BOW_RELEASING: int = 11
ATTACK_STATE_BOW_RELEASED: int = 12

# ActorState::SIT_SLEEP_STATE
SIT_SLEEP_NORMAL: int = 0
SIT_SLEEP_WANT_TO_SIT: int = 1
SIT_SLEEP_WAITING_FOR_SIT: int = 2
SIT_SLEEP_SITTING: int = 3
SIT_SLEEP_WANT_TO_STAND: int = 4

# HighProcessData::HEAD_TRACK_TYPE
HEADTRACK_DEFAULT: int = 0
HEADTRACK_ACTION: int = 1
HEADTRACK_SCRIPT: int = 2
HEADTRACK_COMBAT: int = 3
HEADTRACK_DIALOGUE: int = 4

# FIGHT_REACTION
FACTION_REACTION_NEUTRAL: int = 0
FACTION_REACTION_ENEMY: int = 1
FACTION_REACTION_ALLY: int = 2
FACTION_REACTION_FRIEND: int = 3

# FaceGen expression indices of a talking face. The calm faces of `spf.MOODS` are 8 to 14.
EXPRESSION_ANGER: int = 0
EXPRESSION_FEAR: int = 1
EXPRESSION_HAPPY: int = 2
EXPRESSION_SAD: int = 3
EXPRESSION_SURPRISE: int = 4
EXPRESSION_PUZZLED: int = 5
EXPRESSION_DISGUSTED: int = 6


@dataclass(frozen=True, slots=True)
class Vec3:
    x: float
    y: float
    z: float

    @classmethod
    def from_dict(cls, data: dict[str, Any] | None) -> Vec3:
        if not data:
            return cls(0.0, 0.0, 0.0)
        return cls(
            x=float(data.get("x", 0.0)),
            y=float(data.get("y", 0.0)),
            z=float(data.get("z", 0.0)),
        )


@dataclass(frozen=True, slots=True)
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
    base_form_id: int = 0
    attack_state: int = 0
    sit_sleep_state: int = 0
    weapon_state: int = 0
    life_state: int = 0
    is_weapon_drawn: bool = False
    is_running: bool = False
    is_sprinting: bool = False
    is_swimming: bool = False
    is_guard: bool = False
    is_player_teammate: bool = False
    is_essential: bool = False
    is_protected: bool = False

    @property
    def health_pct(self) -> float:
        return (self.health / self.max_health) if self.max_health > 0.0 else 0.0

    @property
    def magicka_pct(self) -> float:
        return (self.magicka / self.max_magicka) if self.max_magicka > 0.0 else 0.0

    @property
    def stamina_pct(self) -> float:
        return (self.stamina / self.max_stamina) if self.max_stamina > 0.0 else 0.0

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorSnapshot:
        return cls(
            form_id=int(data.get("form_id", 0)),
            stable_key=str(data.get("stable_key", "")),
            name=str(data.get("name", "")),
            editor_id=str(data.get("editor_id", "")),
            level=int(data.get("level", 0)),
            is_player=bool(data.get("is_player", False)),
            is_dead=bool(data.get("is_dead", False)),
            is_in_combat=bool(data.get("is_in_combat", False)),
            is_sneaking=bool(data.get("is_sneaking", False)),
            health=float(data.get("health", 0.0)),
            max_health=float(data.get("max_health", 0.0)),
            magicka=float(data.get("magicka", 0.0)),
            max_magicka=float(data.get("max_magicka", 0.0)),
            stamina=float(data.get("stamina", 0.0)),
            max_stamina=float(data.get("max_stamina", 0.0)),
            pos=Vec3.from_dict(data.get("pos")),
            angle=Vec3.from_dict(data.get("angle")),
            cell_form_id=int(data.get("cell_form_id", 0)),
            cell_name=str(data.get("cell_name", "")),
            worldspace_form_id=int(data.get("worldspace_form_id", 0)),
            worldspace_name=str(data.get("worldspace_name", "")),
            gold_count=int(data.get("gold_count", 0)),
            base_form_id=int(data.get("base_form_id", 0)),
            attack_state=int(data.get("attack_state", 0)),
            sit_sleep_state=int(data.get("sit_sleep_state", 0)),
            weapon_state=int(data.get("weapon_state", 0)),
            life_state=int(data.get("life_state", 0)),
            is_weapon_drawn=bool(data.get("is_weapon_drawn", False)),
            is_running=bool(data.get("is_running", False)),
            is_sprinting=bool(data.get("is_sprinting", False)),
            is_swimming=bool(data.get("is_swimming", False)),
            is_guard=bool(data.get("is_guard", False)),
            is_player_teammate=bool(data.get("is_player_teammate", False)),
            is_essential=bool(data.get("is_essential", False)),
            is_protected=bool(data.get("is_protected", False)),
        )


@dataclass(frozen=True, slots=True)
class FactionRank:
    form_id: int
    editor_id: str
    name: str
    rank: int
    is_vendor: bool = False  # its members trade

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> FactionRank:
        return cls(
            form_id=int(data.get("form_id", 0)),
            editor_id=str(data.get("editor_id", "")),
            name=str(data.get("name", "")),
            rank=int(data.get("rank", 0)),
            is_vendor=bool(data.get("is_vendor", False)),
        )


@dataclass(frozen=True, slots=True)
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
    def from_dict(cls, data: dict[str, Any]) -> ActiveEffectSnapshot:
        return cls(
            base_effect_form_id=int(data.get("base_effect_form_id", 0)),
            base_effect_editor_id=str(data.get("base_effect_editor_id", "")),
            name=str(data.get("name", "")),
            spell_form_id=int(data.get("spell_form_id", 0)),
            magnitude=float(data.get("magnitude", 0.0)),
            duration=float(data.get("duration", 0.0)),
            elapsed_seconds=float(data.get("elapsed_seconds", 0.0)),
            inactive=bool(data.get("inactive", False)),
            dispelled=bool(data.get("dispelled", False)),
        )


@dataclass(frozen=True, slots=True)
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
    is_alarmed: bool = False
    is_ai_enabled: bool = True
    is_attacking: bool = False
    is_blocking: bool = False
    is_casting: bool = False
    is_ghost: bool = False
    is_in_bleedout: bool = False
    is_on_mount: bool = False
    is_over_encumbered: bool = False
    is_staggering: bool = False
    is_trespassing: bool = False
    is_movement_blocked: bool = False
    can_talk_to_player: bool = True
    crime_faction_form_id: int = 0
    crime_faction_editor_id: str = ""
    equipped_right_form_id: int = 0
    equipped_left_form_id: int = 0
    current_ammo_form_id: int = 0
    current_shout_form_id: int = 0
    mount_form_id: int = 0
    commanding_actor_form_id: int = 0
    occupied_furniture_ref_id: int = 0
    occupied_furniture_base_id: int = 0
    occupied_furniture_editor_id: str = ""
    current_location_form_id: int = 0
    current_location_name: str = ""
    is_child: bool = False
    is_in_water: bool = False
    is_swimming: bool = False

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorExtendedSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            form_id=int(data.get("form_id", 0)),
            race_form_id=int(data.get("race_form_id", 0)),
            race_editor_id=str(data.get("race_editor_id", "")),
            race_name=str(data.get("race_name", "")),
            combat_target_form_id=int(data.get("combat_target_form_id", 0)),
            current_package_form_id=int(data.get("current_package_form_id", 0)),
            current_package_editor_id=str(data.get("current_package_editor_id", "")),
            keywords=tuple(str(k) for k in data.get("keywords", ())),
            factions=tuple(FactionRank.from_dict(f) for f in data.get("factions", ())),
            active_effects=tuple(
                ActiveEffectSnapshot.from_dict(e) for e in data.get("active_effects", ())
            ),
            is_alarmed=bool(data.get("is_alarmed", False)),
            is_ai_enabled=bool(data.get("is_ai_enabled", True)),
            is_attacking=bool(data.get("is_attacking", False)),
            is_blocking=bool(data.get("is_blocking", False)),
            is_casting=bool(data.get("is_casting", False)),
            is_ghost=bool(data.get("is_ghost", False)),
            is_in_bleedout=bool(data.get("is_in_bleedout", False)),
            is_on_mount=bool(data.get("is_on_mount", False)),
            is_over_encumbered=bool(data.get("is_over_encumbered", False)),
            is_staggering=bool(data.get("is_staggering", False)),
            is_trespassing=bool(data.get("is_trespassing", False)),
            is_movement_blocked=bool(data.get("is_movement_blocked", False)),
            can_talk_to_player=bool(data.get("can_talk_to_player", True)),
            crime_faction_form_id=int(data.get("crime_faction_form_id", 0)),
            crime_faction_editor_id=str(data.get("crime_faction_editor_id", "")),
            equipped_right_form_id=int(data.get("equipped_right_form_id", 0)),
            equipped_left_form_id=int(data.get("equipped_left_form_id", 0)),
            current_ammo_form_id=int(data.get("current_ammo_form_id", 0)),
            current_shout_form_id=int(data.get("current_shout_form_id", 0)),
            mount_form_id=int(data.get("mount_form_id", 0)),
            commanding_actor_form_id=int(data.get("commanding_actor_form_id", 0)),
            occupied_furniture_ref_id=int(data.get("occupied_furniture_ref_id", 0)),
            occupied_furniture_base_id=int(data.get("occupied_furniture_base_id", 0)),
            occupied_furniture_editor_id=str(data.get("occupied_furniture_editor_id", "")),
            current_location_form_id=int(data.get("current_location_form_id", 0)),
            current_location_name=str(data.get("current_location_name", "")),
            # An older core does not tell: the races of children have it in their EditorID
            is_child=bool(
                data.get("is_child", "child" in str(data.get("race_editor_id", "")).lower())
            ),
            is_in_water=bool(data.get("is_in_water", False)),
            is_swimming=bool(data.get("is_swimming", False)),
        )


@dataclass(frozen=True, slots=True)
class ProjectileSnapshot:
    """A projectile in flight. `has_impact` -> it hit something at `impact_pos`."""

    ref_id: int
    base_id: int
    shooter_id: int
    kind: str  # missile, arrow, grenade, beam, flame, cone, barrier
    pos: Vec3
    velocity: Vec3
    living_time: float = 0.0
    distance_moved: float = 0.0
    has_impact: bool = False
    impact_pos: Vec3 | None = None
    impact_ref_id: int = 0  # 0 = landscape / no reference

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ProjectileSnapshot:
        hit = bool(data.get("has_impact", False))
        return cls(
            ref_id=int(data.get("ref_id", 0)),
            base_id=int(data.get("base_id", 0)),
            shooter_id=int(data.get("shooter_id", 0)),
            kind=str(data.get("kind", "")),
            pos=Vec3.from_dict(data.get("pos")),
            velocity=Vec3.from_dict(data.get("velocity")),
            living_time=float(data.get("living_time", 0.0)),
            distance_moved=float(data.get("distance_moved", 0.0)),
            has_impact=hit,
            impact_pos=Vec3.from_dict(data.get("impact_pos")) if hit else None,
            impact_ref_id=int(data.get("impact_ref_id", 0)),
        )


@dataclass(frozen=True, slots=True)
class CameraSnapshot:
    """Player camera in world space. `forward` is a unit vector along the view."""

    pos: Vec3
    forward: Vec3
    first_person: bool = False

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> CameraSnapshot:
        return cls(
            pos=Vec3.from_dict(data.get("pos")),
            forward=Vec3.from_dict(data.get("forward")),
            first_person=bool(data.get("first_person", False)),
        )


@dataclass(frozen=True, slots=True)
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
    base_form_id: int = 0
    base_editor_id: str = ""
    # Type of the base object (46 = ALCH, 30 = INGR, 41 = WEAP...). form_type is the reference.
    base_form_type: int = 0
    is_disabled: bool = False
    is_locked: bool = False
    is_3d_loaded: bool = False

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NearbyRefSnapshot:
        return cls(
            form_id=int(data.get("form_id", 0)),
            stable_key=str(data.get("stable_key", "")),
            name=str(data.get("name", "")),
            editor_id=str(data.get("editor_id", "")),
            form_type=int(data.get("form_type", 0)),
            is_actor=bool(data.get("is_actor", False)),
            is_dead=bool(data.get("is_dead", False)),
            distance=float(data.get("distance", 0.0)),
            pos=Vec3.from_dict(data.get("pos")),
            base_form_id=int(data.get("base_form_id", 0)),
            base_editor_id=str(data.get("base_editor_id", "")),
            base_form_type=int(data.get("base_form_type", 0)),
            is_disabled=bool(data.get("is_disabled", False)),
            is_locked=bool(data.get("is_locked", False)),
            is_3d_loaded=bool(data.get("is_3d_loaded", False)),
        )


@dataclass(frozen=True, slots=True)
class ActorValueSnapshot:
    valid: bool
    name: str
    current: float
    base: float
    permanent: float
    max: float = 0.0

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> ActorValueSnapshot:
        permanent = float(data.get("permanent", 0.0))
        return cls(
            valid=bool(data.get("valid", False)),
            name=str(data.get("name", "")),
            current=float(data.get("current", 0.0)),
            base=float(data.get("base", 0.0)),
            permanent=permanent,
            max=float(data.get("max", permanent)),
        )


@dataclass(frozen=True, slots=True)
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
    def from_dict(cls, data: dict[str, Any]) -> FormSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            form_id=int(data.get("form_id", 0)),
            local_form_id=int(data.get("local_form_id", 0)),
            plugin_name=str(data.get("plugin_name", "")),
            stable_key=str(data.get("stable_key", "")),
            form_type=int(data.get("form_type", 0)),
            editor_id=str(data.get("editor_id", "")),
            name=str(data.get("name", "")),
        )


def _opt_int(val: Any) -> int | None:
    return int(val) if val is not None else None


def _opt_float(val: Any) -> float | None:
    return float(val) if val is not None else None


def _opt_bool(val: Any) -> bool | None:
    return bool(val) if val is not None else None


@dataclass(frozen=True, slots=True)
class FormDetailsSnapshot:
    valid: bool
    form_id: int
    local_form_id: int
    plugin_name: str
    stable_key: str
    form_type: int
    editor_id: str
    name: str
    # For references: type of the base object (ALCH, WEAP...); otherwise equals form_type.
    base_form_type: int = 0
    value: int = 0
    weight: float = 0.0
    keywords: tuple[str, ...] = ()
    attack_damage: int | None = None
    weapon_speed: float | None = None
    weapon_reach: float | None = None
    weapon_stagger: float | None = None
    crit_damage: int | None = None
    armor_rating: float | None = None
    spell_cost: int | None = None
    spell_charge_time: float | None = None
    spell_cast_duration: float | None = None
    spell_range: float | None = None
    # Things to swallow: "food", "drink", "potion" or "poison". None for the rest, or an old core.
    consume_as: str | None = None
    model: str = ""  # file of the 3D model: the same for every language and load order
    # Furniture: "sit" (chairs, benches, stools, counters), "sleep" or "lean".
    furniture_use: str | None = None
    furniture_places: int | None = None  # how many can use it at once
    is_essential: bool | None = None
    is_protected: bool | None = None
    armor_slots: int | None = (
        None  # what it covers, a bit for each part: two with a common bit clash
    )

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> FormDetailsSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            form_id=int(data.get("form_id", 0)),
            local_form_id=int(data.get("local_form_id", 0)),
            plugin_name=str(data.get("plugin_name", "")),
            stable_key=str(data.get("stable_key", "")),
            form_type=int(data.get("form_type", 0)),
            base_form_type=int(data.get("base_form_type", data.get("form_type", 0))),
            editor_id=str(data.get("editor_id", "")),
            name=str(data.get("name", "")),
            value=int(data.get("value", 0)),
            weight=float(data.get("weight", 0.0)),
            keywords=tuple(str(k) for k in data.get("keywords", ())),
            attack_damage=_opt_int(data.get("attack_damage")),
            weapon_speed=_opt_float(data.get("weapon_speed")),
            weapon_reach=_opt_float(data.get("weapon_reach")),
            weapon_stagger=_opt_float(data.get("weapon_stagger")),
            crit_damage=_opt_int(data.get("crit_damage")),
            armor_rating=_opt_float(data.get("armor_rating")),
            armor_slots=_opt_int(data.get("armor_slots")),
            spell_cost=_opt_int(data.get("spell_cost")),
            spell_charge_time=_opt_float(data.get("spell_charge_time")),
            spell_cast_duration=_opt_float(data.get("spell_cast_duration")),
            spell_range=_opt_float(data.get("spell_range")),
            consume_as=None if data.get("consume_as") is None else str(data["consume_as"]),
            model=str(data.get("model", "")),
            furniture_use=(
                None if data.get("furniture_use") is None else str(data["furniture_use"])
            ),
            furniture_places=_opt_int(data.get("furniture_places")),
            is_essential=_opt_bool(data.get("is_essential")),
            is_protected=_opt_bool(data.get("is_protected")),
        )


@dataclass(frozen=True, slots=True)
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
    is_interior: bool = False
    location_form_id: int = 0
    location_name: str = ""
    cell_owner_form_id: int = 0  # faction or NPC (its base) whose place this is
    weather_kind: str = ""  # "snow", "rain", "cloudy", "clear" or "" when the game does not say

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> WorldSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            game_hour=float(data.get("game_hour", 0.0)),
            days_passed=float(data.get("days_passed", 0.0)),
            time_scale=float(data.get("time_scale", 0.0)),
            weather_form_id=int(data.get("weather_form_id", 0)),
            weather_editor_id=str(data.get("weather_editor_id", "")),
            cell_form_id=int(data.get("cell_form_id", 0)),
            cell_name=str(data.get("cell_name", "")),
            worldspace_form_id=int(data.get("worldspace_form_id", 0)),
            worldspace_name=str(data.get("worldspace_name", "")),
            is_interior=bool(data.get("is_interior", False)),
            location_form_id=int(data.get("location_form_id", 0)),
            location_name=str(data.get("location_name", "")),
            cell_owner_form_id=int(data.get("cell_owner_form_id", 0)),
            weather_kind=str(data.get("weather_kind", "")),
        )


def _placed(data: dict[str, Any], key: str) -> Vec3 | None:
    """The core sends zeros for things that no plugin has placed."""
    return Vec3.from_dict(data.get(key)) if data.get("has_start_position") else None


@dataclass(frozen=True, slots=True)
class RefDetailsSnapshot:
    valid: bool
    form_id: int
    base_form_id: int
    base_editor_id: str
    stable_key: str
    name: str
    editor_id: str
    form_type: int
    pos: Vec3
    angle: Vec3
    scale: float
    cell_form_id: int
    worldspace_form_id: int
    location_form_id: int
    location_name: str
    owner_form_id: int
    linked_ref_form_id: int
    leads_to_form_id: int  # of a door that loads another place: the door on its other side
    is_actor: bool
    is_dead: bool
    is_disabled: bool
    is_3d_loaded: bool
    is_locked: bool
    lock_level: int
    is_crime_to_activate: bool
    is_off_limits: bool
    has_quest_object: bool
    is_activation_blocked: bool
    # Where the plugin placed the reference (angles in radians); has_start_position is False for
    # runtime-created refs (dropped by the player, spawned by scripts).
    has_start_position: bool = False
    start_pos: Vec3 | None = None
    start_angle: Vec3 | None = None
    # Of a door that loads another place: where one stands after going through, always on a floor
    leads_to_pos: Vec3 | None = None

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> RefDetailsSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            form_id=int(data.get("form_id", 0)),
            base_form_id=int(data.get("base_form_id", 0)),
            base_editor_id=str(data.get("base_editor_id", "")),
            stable_key=str(data.get("stable_key", "")),
            name=str(data.get("name", "")),
            editor_id=str(data.get("editor_id", "")),
            form_type=int(data.get("form_type", 0)),
            pos=Vec3.from_dict(data.get("pos")),
            angle=Vec3.from_dict(data.get("angle")),
            scale=float(data.get("scale", 1.0)),
            cell_form_id=int(data.get("cell_form_id", 0)),
            worldspace_form_id=int(data.get("worldspace_form_id", 0)),
            location_form_id=int(data.get("location_form_id", 0)),
            location_name=str(data.get("location_name", "")),
            owner_form_id=int(data.get("owner_form_id", 0)),
            linked_ref_form_id=int(data.get("linked_ref_form_id", 0)),
            leads_to_form_id=int(data.get("leads_to_form_id", 0)),
            is_actor=bool(data.get("is_actor", False)),
            is_dead=bool(data.get("is_dead", False)),
            is_disabled=bool(data.get("is_disabled", False)),
            is_3d_loaded=bool(data.get("is_3d_loaded", False)),
            is_locked=bool(data.get("is_locked", False)),
            lock_level=int(data.get("lock_level", 0)),
            is_crime_to_activate=bool(data.get("is_crime_to_activate", False)),
            is_off_limits=bool(data.get("is_off_limits", False)),
            has_quest_object=bool(data.get("has_quest_object", False)),
            is_activation_blocked=bool(data.get("is_activation_blocked", False)),
            has_start_position=bool(data.get("has_start_position", False)),
            start_pos=_placed(data, "start_pos"),
            start_angle=_placed(data, "start_angle"),
            leads_to_pos=Vec3.from_dict(data.get("leads_to_pos"))
            if data.get("leads_to_form_id")
            else None,
        )


@dataclass(frozen=True, slots=True)
class CrimeGoldSnapshot:
    valid: bool
    faction_form_id: int
    total: int
    violent: int
    non_violent: int
    is_player_enemy: bool
    is_player_expelled: bool

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> CrimeGoldSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            faction_form_id=int(data.get("faction_form_id", 0)),
            total=int(data.get("total", 0)),
            violent=int(data.get("violent", 0)),
            non_violent=int(data.get("non_violent", 0)),
            is_player_enemy=bool(data.get("is_player_enemy", False)),
            is_player_expelled=bool(data.get("is_player_expelled", False)),
        )


@dataclass(frozen=True, slots=True)
class PlayerExtraSnapshot:
    valid: bool
    is_god_mode: bool
    is_grabbing: bool
    grabbed_ref_form_id: int
    command_actor_form_id: int

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> PlayerExtraSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            is_god_mode=bool(data.get("is_god_mode", False)),
            is_grabbing=bool(data.get("is_grabbing", False)),
            grabbed_ref_form_id=int(data.get("grabbed_ref_form_id", 0)),
            command_actor_form_id=int(data.get("command_actor_form_id", 0)),
        )


@dataclass(frozen=True, slots=True)
class InventoryItem:
    form_id: int
    stable_key: str
    name: str
    editor_id: str
    form_type: int
    count: int
    worn: bool
    is_quest: bool = False  # the game does not let it out of the bag
    is_favorite: bool = False
    value: int = 0  # of one, with its enchantment and tempering

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> InventoryItem:
        return cls(
            form_id=int(data.get("form_id", 0)),
            stable_key=str(data.get("stable_key", "")),
            name=str(data.get("name", "")),
            editor_id=str(data.get("editor_id", "")),
            form_type=int(data.get("form_type", 0)),
            count=int(data.get("count", 0)),
            worn=bool(data.get("worn", False)),
            is_quest=bool(data.get("is_quest", False)),
            is_favorite=bool(data.get("is_favorite", False)),
            value=int(data.get("value", 0)),
        )


@dataclass(frozen=True, slots=True)
class EventContext:
    name: str
    source: str
    timestamp_ms: int
    session_gen: int
    payload: dict[str, Any]

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> EventContext:
        raw_payload = data.get("payload")
        payload = raw_payload if isinstance(raw_payload, dict) else {}
        return cls(
            name=str(data.get("name", "")),
            source=str(data.get("source", "")),
            timestamp_ms=int(data.get("timestamp_ms", 0)),
            session_gen=int(data.get("session_gen", 0)),
            payload=payload,
        )


@dataclass(frozen=True, slots=True)
class DamageRule:
    id: str
    target_form_id: int = 0
    attacker_form_id: int = 0
    target_player_only: bool = False
    attacker_player_only: bool = False
    multiplier: float = 1.0
    flat_delta: float = 0.0
    cancel: bool = False
    expires_ms: int = 0
    session_bound: bool = True
    owner: str = ""

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> DamageRule:
        return cls(
            id=str(data.get("id", "")),
            target_form_id=int(data.get("target_form_id", 0)),
            attacker_form_id=int(data.get("attacker_form_id", 0)),
            target_player_only=bool(data.get("target_player_only", False)),
            attacker_player_only=bool(data.get("attacker_player_only", False)),
            multiplier=float(data.get("multiplier", 1.0)),
            flat_delta=float(data.get("flat_delta", 0.0)),
            cancel=bool(data.get("cancel", False)),
            expires_ms=int(data.get("expires_ms", 0)),
            session_bound=bool(data.get("session_bound", True)),
            owner=str(data.get("owner", "")),
        )


@dataclass(frozen=True, slots=True)
class NativeCommandSpec:
    name: str
    doc: str
    signature: dict[str, Any]

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NativeCommandSpec:
        raw_sig = data.get("signature_json", "{}")
        try:
            parsed_sig = json.loads(raw_sig) if isinstance(raw_sig, str) else {}
        except json.JSONDecodeError:
            parsed_sig = {}
        return cls(
            name=str(data.get("name", "")),
            doc=str(data.get("doc", "")),
            signature=parsed_sig if isinstance(parsed_sig, dict) else {},
        )


@dataclass(frozen=True, slots=True)
class NativePluginSpec:
    id: str
    version: str
    commands: tuple[NativeCommandSpec, ...]

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NativePluginSpec:
        return cls(
            id=str(data.get("id", "")),
            version=str(data.get("version", "0.1.0")),
            commands=tuple(NativeCommandSpec.from_dict(c) for c in data.get("commands", ())),
        )


@dataclass(frozen=True, slots=True)
class OptionalPluginStatus:
    name: str
    dll_name: str
    loaded: bool

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> OptionalPluginStatus:
        return cls(
            name=str(data.get("name", "")),
            dll_name=str(data.get("dll_name", "")),
            loaded=bool(data.get("loaded", False)),
        )


@dataclass(slots=True)
class PapyrusFuture:
    """Non-blocking handle for an async Papyrus VM static/method call result."""

    call_id: str
    script_name: str
    func_name: str
    dispatched: bool = True
    done: bool = False
    ok: bool = False
    result: Any = None
    error: str | None = None
    _callbacks: list[tuple[str | None, Callable[[PapyrusFuture], Any]]] = field(
        default_factory=list
    )

    def add_done_callback(self, callback: Callable[[PapyrusFuture], Any]) -> None:
        from spf._backend import get_current_owner

        if self.done:
            callback(self)
        else:
            self._callbacks.append((get_current_owner(), callback))

    def forget_owner(self, owner: str) -> None:
        """Drop the callbacks of a module that is gone."""
        self._callbacks = [(who, cb) for who, cb in self._callbacks if who != owner]

    def resolve(self, *, ok: bool, result: Any = None, error: str | None = None) -> None:
        if self.done:
            return
        self.done = True
        self.ok = ok
        self.result = result
        self.error = error
        callbacks = list(self._callbacks)
        self._callbacks.clear()
        from spf._backend import safe_call

        for owner, cb in callbacks:
            name = f"Callback of '{self.script_name}.{self.func_name}'"
            safe_call(lambda fn=cb: fn(self), name, owner)

    def __await__(self) -> Generator[PapyrusFuture, None, Any]:
        if not self.done:
            yield self
        if not self.ok:
            raise RuntimeError(
                self.error or f"Papyrus call '{self.script_name}.{self.func_name}' failed"
            )
        return self.result


@dataclass(frozen=True, slots=True)
class UsedMod:
    """A mod of another author a script uses: goes to the requirements when it is published."""

    name: str
    url: str = ""
    required: bool = False
    note: str = ""


@dataclass(frozen=True, slots=True)
class ModuleManifest:
    id: str
    name: str
    version: str
    entry: str
    trust_level: str = "standard"
    enabled: bool = True
    reloadable: bool = True
    description: str = ""
    dependencies: tuple[str, ...] = ()
    category: str = ""
    uses_mods: tuple[UsedMod, ...] = ()

    @classmethod
    def from_dict(cls, data: dict[str, Any], fallback_id: str = "") -> ModuleManifest:
        mod_id = str(data.get("id") or fallback_id).strip()
        if not mod_id:
            raise ValueError("Module manifest missing required 'id' field")
        raw_deps = data.get("dependencies", ())
        deps = (
            tuple(str(d).strip() for d in raw_deps if str(d).strip())
            if isinstance(raw_deps, (list, tuple))
            else ()
        )
        return cls(
            id=mod_id,
            name=str(data.get("name") or mod_id),
            version=str(data.get("version") or "0.1.0"),
            entry=str(data.get("entry") or "main.py"),
            trust_level=str(data.get("trust_level") or "standard"),
            enabled=bool(data.get("enabled", True)),
            reloadable=bool(data.get("reloadable", True)),
            description=str(data.get("description") or ""),
            dependencies=deps,
            category=str(data.get("category") or "").strip(),
            uses_mods=tuple(
                UsedMod(
                    name=str(mod["name"]),
                    url=str(mod.get("url") or ""),
                    required=bool(mod.get("required", False)),
                    note=str(mod.get("note") or ""),
                )
                for mod in data.get("uses_mods") or ()
                if isinstance(mod, dict) and mod.get("name")
            ),
        )

    @classmethod
    def from_file(cls, manifest_path: Path) -> ModuleManifest:
        raw = json.loads(manifest_path.read_text(encoding="utf-8"))
        if not isinstance(raw, dict):
            raise ValueError(f"Invalid manifest JSON object in {manifest_path}")
        return cls.from_dict(raw, fallback_id=manifest_path.parent.name)


@dataclass(frozen=True, slots=True)
class DiagnosticEntry:
    timestamp_ms: int
    level: str
    category: str
    message: str

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> DiagnosticEntry:
        return cls(
            timestamp_ms=int(data.get("timestamp_ms", 0)),
            level=str(data.get("level", "")),
            category=str(data.get("category", "")),
            message=str(data.get("message", "")),
        )


@dataclass(frozen=True, slots=True)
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
    def from_dict(cls, data: dict[str, Any]) -> PerfSnapshot:
        return cls(
            events_received=int(data.get("events_received", 0)),
            events_dropped=int(data.get("events_dropped", 0)),
            tasks_queued=int(data.get("tasks_queued", 0)),
            tasks_executed=int(data.get("tasks_executed", 0)),
            tasks_dropped=int(data.get("tasks_dropped", 0)),
            sync_queries=int(data.get("sync_queries", 0)),
            sync_query_timeouts=int(data.get("sync_query_timeouts", 0)),
            last_game_thread_drain_us=int(data.get("last_game_thread_drain_us", 0)),
            max_game_thread_drain_us=int(data.get("max_game_thread_drain_us", 0)),
            reload_count=int(data.get("reload_count", 0)),
            python_errors=int(data.get("python_errors", 0)),
            event_queue_depth=int(data.get("event_queue_depth", 0)),
            task_queue_depth=int(data.get("task_queue_depth", 0)),
        )


@dataclass(frozen=True, slots=True)
class QuestObjectiveSnapshot:
    index: int
    state: int
    state_name: str
    display_text: str

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> QuestObjectiveSnapshot:
        return cls(
            index=int(data.get("index", 0)),
            state=int(data.get("state", 0)),
            state_name=str(data.get("state_name", "")),
            display_text=str(data.get("display_text", "")),
        )


@dataclass(frozen=True, slots=True)
class QuestAliasSnapshot:
    alias_id: int
    name: str
    type: str
    ref_form_id: int

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> QuestAliasSnapshot:
        return cls(
            alias_id=int(data.get("alias_id", 0)),
            name=str(data.get("name", "")),
            type=str(data.get("type", "")),
            ref_form_id=int(data.get("ref_form_id", 0)),
        )


@dataclass(frozen=True, slots=True)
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
    def from_dict(cls, data: dict[str, Any]) -> QuestSnapshot:
        return cls(
            valid=bool(data.get("valid", False)),
            form_id=int(data.get("form_id", 0)),
            stable_key=str(data.get("stable_key", "")),
            editor_id=str(data.get("editor_id", "")),
            name=str(data.get("name", "")),
            current_stage=int(data.get("current_stage", 0)),
            is_running=bool(data.get("is_running", False)),
            is_enabled=bool(data.get("is_enabled", False)),
            is_completed=bool(data.get("is_completed", False)),
            is_active=bool(data.get("is_active", False)),
            is_starting=bool(data.get("is_starting", False)),
            is_stopping=bool(data.get("is_stopping", False)),
            is_stopped=bool(data.get("is_stopped", False)),
            executed_stages=tuple(int(s) for s in data.get("executed_stages", ())),
            objectives=tuple(
                QuestObjectiveSnapshot.from_dict(o) for o in data.get("objectives", ())
            ),
            aliases=tuple(QuestAliasSnapshot.from_dict(a) for a in data.get("aliases", ())),
        )


@dataclass(frozen=True, slots=True)
class HotkeyBindingInfo:
    combo: str
    vk: int
    shift: bool
    ctrl: bool
    alt: bool
    owner: str

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> HotkeyBindingInfo:
        return cls(
            combo=str(data.get("combo", "")),
            vk=int(data.get("vk", 0)),
            shift=bool(data.get("shift", False)),
            ctrl=bool(data.get("ctrl", False)),
            alt=bool(data.get("alt", False)),
            owner=str(data.get("owner", "")),
        )
