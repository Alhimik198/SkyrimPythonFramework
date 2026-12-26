"""Public typed Python API for GameApi v5: AI, packages, crime, factions, refs, and player."""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

from spf import _undo
from spf._backend import get_backend
from spf.api import call_papyrus_method, get_actor, papyrus_form
from spf.types import (
    HEADTRACK_SCRIPT,
    PLAYER_FORM_ID,
    CrimeGoldSnapshot,
    FormSnapshot,
    PapyrusFuture,
    PlayerExtraSnapshot,
    RefDetailsSnapshot,
)

# ---------------------------------------------------------------------------
# Synchronous Native Queries
# ---------------------------------------------------------------------------


def has_line_of_sight(observer_id: int, target_id: int = PLAYER_FORM_ID) -> bool | None:
    """Return whether `observer_id` has direct line of sight to `target_id`."""
    return get_backend().has_line_of_sight(int(observer_id), int(target_id))


def is_hostile_to_actor(actor_id: int, target_id: int = PLAYER_FORM_ID) -> bool | None:
    """Return whether `actor_id` considers `target_id` hostile."""
    return get_backend().is_hostile_to_actor(int(actor_id), int(target_id))


def get_relationship_rank(actor_id: int, target_id: int = PLAYER_FORM_ID) -> int | None:
    """Return Skyrim relationship rank between `-4` (Archnemesis) and `+4` (Lover)."""
    return get_backend().get_relationship_rank(int(actor_id), int(target_id))


def get_faction_reaction(actor_id: int, other_id: int = PLAYER_FORM_ID) -> int | None:
    """Return faction reaction enum (`0=Neutral`, `1=Enemy`, `2=Ally`, `3=Friend`)."""
    return get_backend().get_faction_reaction(int(actor_id), int(other_id))


def get_heading_angle(
    ref_id: int, target_id: int = PLAYER_FORM_ID, *, abs_angle: bool = False
) -> float | None:
    """Return heading angle (degrees) from `ref_id` to `target_id`."""
    return get_backend().get_heading_angle(int(ref_id), int(target_id), bool(abs_angle))


def get_distance(ref_a_id: int, ref_b_id: int = PLAYER_FORM_ID) -> float | None:
    """Return 3D distance in Skyrim units between two loaded references."""
    return get_backend().get_distance(int(ref_a_id), int(ref_b_id))


def has_magic_effect_with_keyword(actor_id: int, keyword_editor_id: str) -> bool | None:
    """Return whether `actor_id` has any active magic effect tagged with `keyword_editor_id`."""
    return get_backend().has_magic_effect_with_keyword(int(actor_id), str(keyword_editor_id))


def get_ref_details(ref_id: int) -> RefDetailsSnapshot | None:
    """Return extended metadata, lock state, owner, linked ref, and location for `ref_id`."""
    raw = get_backend().get_ref_details(int(ref_id))
    return RefDetailsSnapshot.from_dict(raw) if raw is not None else None


def get_form_list(list_id: int, limit: int = 512) -> list[FormSnapshot] | None:
    """Return all entries inside a `BGSListForm` as `FormSnapshot` items, or None."""
    raw = get_backend().get_form_list(int(list_id), int(limit))
    if raw is None:
        return None
    return [FormSnapshot.from_dict(item) for item in raw]


def form_list_has_form(list_id: int, form_id: int) -> bool | None:
    """Return whether `BGSListForm` `list_id` contains `form_id`."""
    return get_backend().form_list_has_form(int(list_id), int(form_id))


def get_crime_gold(faction_id: int) -> CrimeGoldSnapshot | None:
    """Return player bounty and enemy/expelled flags for `faction_id`."""
    raw = get_backend().get_crime_gold(int(faction_id))
    return CrimeGoldSnapshot.from_dict(raw) if raw is not None else None


def get_player_extra() -> PlayerExtraSnapshot | None:
    """Return player god-mode, telekinesis/grab, and follower command state."""
    raw = get_backend().get_player_extra()
    return PlayerExtraSnapshot.from_dict(raw) if raw is not None else None


# ---------------------------------------------------------------------------
# AI, Packages, Headtracking, Weapons & Movement
# ---------------------------------------------------------------------------


def initiate_flee(
    actor_id: int,
    flee_from_id: int = PLAYER_FORM_ID,
    *,
    run_once: bool = True,
    knows: bool = True,
    combat_mode: bool = False,
    flee_from_dist: float = 500.0,
    flee_to_dist: float = 1000.0,
) -> bool:
    """Make an NPC natively flee away from `flee_from_id` without requiring an ESP package."""
    return bool(
        get_backend().initiate_flee(
            int(actor_id),
            int(flee_from_id),
            bool(run_once),
            bool(knows),
            bool(combat_mode),
            float(flee_from_dist),
            float(flee_to_dist),
        )
    )


def set_run_once_package(actor_id: int, package_id: int) -> bool:
    """Assign a one-shot AI `TESPackage` natively via `AIProcess::SetRunOncePackage`."""
    return bool(get_backend().set_run_once_package(int(actor_id), int(package_id)))


def put_created_package(
    actor_id: int,
    package_id: int,
    *,
    temp_package: bool = True,
    allow_from_furniture: bool = True,
) -> bool:
    """Push an existing `TESPackage` onto `actor_id` natively (`PutCreatedPackage`)."""
    return bool(
        get_backend().put_created_package(
            int(actor_id), int(package_id), bool(temp_package), bool(allow_from_furniture)
        )
    )


TRAVEL_WALK, TRAVEL_JOG, TRAVEL_RUN, TRAVEL_FAST_WALK = 0, 1, 2, 3


def _until_unloaded(what: str, ref: int, on: bool, back: Callable[[], Any]) -> None:
    key = (what, int(ref)) if ref else (what,)
    if on:
        _undo.remember(key, back)
    else:
        _undo.forget(key)


def travel_to_ref(
    actor_id: int, target_id: int, *, radius: float = 64.0, speed: int = TRAVEL_WALK
) -> bool:
    """Send an NPC to `target_id` with a runtime-created temp Travel package.

    Unlike `Actor.PathToReference` it overrides the NPC's own schedule (sandbox, eating,
    wandering) and gets them out of furniture, until they arrive within `radius` or
    `clear_travel_package` is called. Arrival is not reported: poll the distance.
    """
    return bool(
        get_backend().travel_to_ref(int(actor_id), int(target_id), float(radius), int(speed))
    )


def clear_travel_package(actor_id: int) -> bool:
    """Drop a package from `travel_to_ref` and let the NPC return to its schedule."""
    return bool(get_backend().clear_travel_package(int(actor_id)))


def end_interrupt_package(actor_id: int, *, skip_dialogue: bool = False) -> bool:
    """Terminate an actor's active interrupt/flee package and resume normal AI."""
    return bool(get_backend().end_interrupt_package(int(actor_id), bool(skip_dialogue)))


def stop_alarm_on_actor(actor_id: int) -> bool:
    """Stop active alarm interrupt package and clear action headtracking on `actor_id`."""
    return bool(get_backend().stop_alarm_on_actor(int(actor_id)))


def set_headtrack_target(
    actor_id: int, target_ref_id: int = PLAYER_FORM_ID, track_type: int = HEADTRACK_SCRIPT
) -> bool:
    """Make `actor_id`'s head track `target_ref_id`."""
    return bool(
        get_backend().set_headtrack_target(int(actor_id), int(target_ref_id), int(track_type))
    )


def set_headtrack_position(actor_id: int, x: float, y: float, z: float) -> bool:
    """Make `actor_id`'s head look at world coordinates `(x, y, z)`."""
    return bool(get_backend().set_headtrack_position(int(actor_id), float(x), float(y), float(z)))


def clear_headtrack_target(
    actor_id: int, track_type: int = HEADTRACK_SCRIPT, *, default_hold: bool = False
) -> bool:
    """Clear an actor's active headtrack target for `track_type`."""
    return bool(
        get_backend().clear_headtrack_target(int(actor_id), int(track_type), bool(default_hold))
    )


def draw_weapon(actor_id: int, draw: bool = True) -> bool:
    """Force `actor_id` to draw (`True`) or sheathe (`False`) weapon/magic hands."""
    return bool(get_backend().draw_weapon(int(actor_id), bool(draw)))


def set_dont_move(actor_id: int, dont_move: bool = True) -> bool:
    """Freeze or unfreeze NPC locomotion (`kMovementBlocked` + `StopMoving`).

    Ends when your module is unloaded, but a save keeps it: `hold_position` is undone there too.
    """
    _until_unloaded("dont move", actor_id, dont_move, lambda: set_dont_move(actor_id, False))
    return bool(get_backend().set_dont_move(int(actor_id), bool(dont_move)))


def stop_moving(actor_id: int, delta: float = 0.0) -> bool:
    """Halt current NPC locomotion without locking future movement."""
    return bool(get_backend().stop_moving(int(actor_id), float(delta)))


def enable_ai(actor_id: int, enable: bool = True) -> bool:
    """Enable or disable full AI processing on `actor_id`. Enabled when your module is unloaded."""
    _until_unloaded("ai", actor_id, not enable, lambda: enable_ai(actor_id, True))
    return bool(get_backend().enable_ai(int(actor_id), bool(enable)))


def set_player_teammate(actor_id: int, teammate: bool = True) -> bool:
    """Toggle `kPlayerTeammate` bit on an NPC."""
    return bool(get_backend().set_player_teammate(int(actor_id), bool(teammate)))


def set_actor_behavior_flags(
    actor_id: int,
    *,
    no_bleedout_recovery: bool | None = None,
    attacking_disabled: bool | None = None,
    casting_disabled: bool | None = None,
    allow_pc_dialogue: bool | None = None,
) -> bool:
    """Selectively toggle actor combat/bleedout/dialogue restriction flags."""
    return bool(
        get_backend().set_actor_behavior_flags(
            int(actor_id),
            no_bleedout_recovery,
            attacking_disabled,
            casting_disabled,
            allow_pc_dialogue,
        )
    )


def set_alpha(actor_id: int, alpha: float = 1.0) -> bool:
    """Set actor render opacity (`0.0` .. `1.0`)."""
    return bool(get_backend().set_alpha(int(actor_id), float(alpha)))


def set_expression(actor_id: int, idx: int, value: float) -> bool:
    """Set FaceGen facial expression override (`EXPRESSION_*`, strength `0.0` .. `1.0`)."""
    return bool(get_backend().set_expression(int(actor_id), int(idx), float(value)))


def clear_expression_override(actor_id: int) -> bool:
    """Clear FaceGen facial expression override on `actor_id`."""
    return bool(get_backend().clear_expression_override(int(actor_id)))


def play_idle(actor_id: int, idle_id: int, target_ref_id: int = 0) -> bool:
    """Play a `TESIdleForm` animation on `actor_id`."""
    return bool(get_backend().play_idle(int(actor_id), int(idle_id), int(target_ref_id)))


def stop_current_idle(actor_id: int, *, force: bool = True) -> bool:
    """Interrupt the current AI idle animation on `actor_id`."""
    return bool(get_backend().stop_current_idle(int(actor_id), bool(force)))


def clear_furniture(actor_id: int) -> bool:
    """Make a sitting or sleeping NPC stand up; for a standing one, forget its furniture."""
    return bool(get_backend().clear_furniture(int(actor_id)))


def interrupt_cast(actor_id: int, *, restore_magicka: bool = False) -> bool:
    """Interrupt any spell currently being cast by `actor_id`."""
    return bool(get_backend().interrupt_cast(int(actor_id), bool(restore_magicka)))


def knock_explosion(actor_id: int, x: float, y: float, z: float, magnitude: float = 1.0) -> bool:
    """Apply an explosion impulse/ragdoll knockback from `(x, y, z)` to `actor_id`."""
    return bool(
        get_backend().knock_explosion(int(actor_id), float(x), float(y), float(z), float(magnitude))
    )


def knock_paralyze(actor_id: int) -> bool:
    """Drop a paralysed actor to the ground. Nothing happens while its Paralysis value is 0.

    For a fall the actor gets up from by itself, use `knock_explosion`.
    """
    return bool(get_backend().knock_paralyze(int(actor_id)))


def create_detection_event(
    actor_id: int,
    x: float,
    y: float,
    z: float,
    sound_level: int = 50,
    source_ref_id: int = 0,
) -> bool:
    """Create a stealth AI sound/detection stimulus at `(x, y, z)`."""
    return bool(
        get_backend().create_detection_event(
            int(actor_id),
            float(x),
            float(y),
            float(z),
            int(sound_level),
            int(source_ref_id),
        )
    )


def kill_actor(actor_id: int) -> bool:
    """Immediately kill a non-player actor."""
    return bool(get_backend().kill_actor(int(actor_id)))


def resurrect_actor(
    actor_id: int, *, reset_inventory: bool = False, attach_3d: bool = True
) -> bool:
    """Resurrect a dead non-player actor."""
    return bool(
        get_backend().resurrect_actor(int(actor_id), bool(reset_inventory), bool(attach_3d))
    )


def add_perk(actor_id: int, perk_id: int, rank: int = 0) -> bool:
    """Grant a `BGSPerk` to `actor_id`."""
    return bool(get_backend().add_perk(int(actor_id), int(perk_id), int(rank)))


def remove_perk(actor_id: int, perk_id: int) -> bool:
    """Remove a `BGSPerk` from `actor_id`."""
    return bool(get_backend().remove_perk(int(actor_id), int(perk_id)))


def add_shout(actor_id: int, shout_id: int) -> bool:
    """Add a `TESShout` to `actor_id`."""
    return bool(get_backend().add_shout(int(actor_id), int(shout_id)))


def unlock_word(actor_id: int, word_id: int) -> bool:
    """Unlock a `TESWordOfPower` on `actor_id`."""
    return bool(get_backend().unlock_word(int(actor_id), int(word_id)))


def set_default_outfit(actor_id: int, outfit_id: int, *, update_3d: bool = True) -> bool:
    """Replace an NPC's default `BGSOutfit` and optionally refresh 3D armor."""
    return bool(get_backend().set_default_outfit(int(actor_id), int(outfit_id), bool(update_3d)))


def reset_inventory(actor_id: int, *, leveled_only: bool = False) -> bool:
    """Reset `actor_id`'s container inventory to template defaults."""
    return bool(get_backend().reset_inventory(int(actor_id), bool(leveled_only)))


def end_dialogue(actor_id: int) -> bool:
    """End active dialogue session with `actor_id`."""
    return bool(get_backend().end_dialogue(int(actor_id)))


# ---------------------------------------------------------------------------
# Crime, Factions & Quests
# ---------------------------------------------------------------------------


def mod_crime_gold(faction_id: int, amount: int, *, violent: bool = False) -> bool:
    """Add/subtract player crime gold for `faction_id`."""
    return bool(get_backend().mod_crime_gold(int(faction_id), int(amount), bool(violent)))


def set_crime_gold(faction_id: int, gold: int, *, violent: bool = False) -> bool:
    """Set exact non-violent or violent crime gold for `faction_id`."""
    return bool(get_backend().set_crime_gold(int(faction_id), int(gold), bool(violent)))


def clear_all_crime_gold(faction_id: int = 0) -> bool:
    """Clear player crime gold for `faction_id` (or all factions when `0`)."""
    return bool(get_backend().clear_all_crime_gold(int(faction_id)))


def player_pay_crime_gold(
    faction_id: int, *, remove_stolen: bool = True, go_to_jail: bool = False
) -> bool:
    """Trigger native fine payment on `faction_id`."""
    return bool(
        get_backend().player_pay_crime_gold(int(faction_id), bool(remove_stolen), bool(go_to_jail))
    )


def send_player_to_jail(
    faction_id: int, *, remove_inventory: bool = True, real_jail: bool = True
) -> bool:
    """Send player to jail for `faction_id`."""
    return bool(
        get_backend().send_player_to_jail(int(faction_id), bool(remove_inventory), bool(real_jail))
    )


def set_faction_ally(
    faction_a_id: int,
    faction_b_id: int,
    *,
    self_friend: bool = False,
    other_friend: bool = False,
) -> bool:
    """Set `faction_a_id` as ally/friend to `faction_b_id`."""
    return bool(
        get_backend().set_faction_ally(
            int(faction_a_id), int(faction_b_id), bool(self_friend), bool(other_friend)
        )
    )


def set_faction_enemy(
    faction_a_id: int,
    faction_b_id: int,
    *,
    self_neutral: bool = False,
    other_neutral: bool = False,
) -> bool:
    """Set `faction_a_id` as enemy/neutral to `faction_b_id`."""
    return bool(
        get_backend().set_faction_enemy(
            int(faction_a_id), int(faction_b_id), bool(self_neutral), bool(other_neutral)
        )
    )


def _owner_form(owner_id: int) -> int:
    """The game knows owners by faction or by base form: that of an NPC given by reference."""
    actor = get_actor(int(owner_id)) if owner_id else None
    return actor.base_form_id if actor is not None else int(owner_id)


def steal_alarm(
    actor_id: int,
    thief_id: int,
    item_id: int,
    *,
    num: int = 1,
    total: int = 1,
    owner_id: int = 0,
    allow_warning: bool = True,
) -> bool:
    """Report a theft the way the game does when somebody is caught.

    `item_id` is the thing itself in the world or its base form, `actor_id` somebody near by.
    Everybody who sees the thief reacts, a fine is added by the value of the thing, and guards come
    to arrest. Guards do not ask for a fine that was only set with `set_crime_gold`.
    """
    # The game asks the thief, not the witness: it looks for those who see the crime by itself
    info = get_ref_details(int(item_id))
    is_ref = info is not None and info.valid and bool(info.base_form_id)
    ref, base = (int(item_id), info.base_form_id) if info and is_ref else (int(actor_id), item_id)
    return bool(
        get_backend().steal_alarm(
            int(thief_id),
            ref,
            int(base),
            int(num),
            int(total),
            _owner_form(owner_id),
            bool(allow_warning),
        )
    )


def trespass_alarm(
    actor_id: int,
    trespasser_id: int,
    *,
    ownership_id: int = 0,
    crime: int = -1,
) -> bool:
    """Report that `trespasser_id` is where they must not be, next to `actor_id`.

    Those who see it react, a small fine is added and guards come to arrest, as in `steal_alarm`.
    `ownership_id` is whose place it is: a faction or an NPC. Without a right one nobody reacts.
    """
    return bool(
        get_backend().trespass_alarm(
            int(trespasser_id), int(actor_id), _owner_form(ownership_id), int(crime)
        )
    )


def clear_quest_alias(
    quest_id: int,
    alias: int | str = 0,
    *,
    alias_id: int = 0,
    alias_name: str = "",
) -> bool:
    """Clear a `ReferenceAlias` on an ESP/ESM quest via native VM dispatch."""
    resolved_id = int(alias) if isinstance(alias, int) and alias != 0 else int(alias_id)
    resolved_name = str(alias) if isinstance(alias, str) and alias else str(alias_name)
    return bool(get_backend().clear_quest_alias(int(quest_id), resolved_id, resolved_name))


# ---------------------------------------------------------------------------
# World References, FormLists, Audio & Player
# ---------------------------------------------------------------------------


def activate_ref(
    ref_id: int, activator_id: int = PLAYER_FORM_ID, *, default_processing_only: bool = False
) -> bool:
    """Activate an object reference (`ActivateRef`) on behalf of `activator_id`."""
    return bool(
        get_backend().activate_ref(int(ref_id), int(activator_id), bool(default_processing_only))
    )


def set_lock(ref_id: int, locked: bool = True, lock_level: int = -1) -> bool:
    """Lock or unlock a door/container reference, optionally setting lock difficulty."""
    return bool(get_backend().set_lock(int(ref_id), bool(locked), int(lock_level)))


def set_ref_owner(ref_id: int, owner_form_id: int = 0) -> bool:
    """Set ownership (`TESNPC` or `TESFaction`, or `0` to clear) on `ref_id`."""
    return bool(get_backend().set_ref_owner(int(ref_id), int(owner_form_id)))


def set_ref_collision(ref_id: int, enabled: bool = True) -> bool:
    """Enable or disable collision on `ref_id`."""
    return bool(get_backend().set_ref_collision(int(ref_id), bool(enabled)))


def set_ref_display_name(ref_id: int, name: str, *, force: bool = True) -> bool:
    """Override the live display name of a specific world reference instance."""
    return bool(get_backend().set_ref_display_name(int(ref_id), str(name), bool(force)))


def move_to_nearest_navmesh(ref_id: int, min_offset: float = 0.0) -> bool:
    """Snap `ref_id` onto the nearest valid navmesh triangle."""
    return bool(get_backend().move_to_nearest_navmesh(int(ref_id), float(min_offset)))


def play_ref_animation(ref_id: int, from_seq: str, to_seq: str) -> bool:
    """Play a Gamebryo NiController animation sequence on `ref_id`."""
    return bool(get_backend().play_ref_animation(int(ref_id), str(from_seq), str(to_seq)))


def apply_effect_shader(ref_id: int, shader_id: int, duration: float = -1.0) -> bool:
    """Apply a visual `TESEffectShader` onto `ref_id`."""
    return bool(get_backend().apply_effect_shader(int(ref_id), int(shader_id), float(duration)))


def apply_art_object(ref_id: int, art_id: int, duration: float = -1.0) -> bool:
    """Attach a visual `BGSArtObject` effect onto `ref_id`."""
    return bool(get_backend().apply_art_object(int(ref_id), int(art_id), float(duration)))


def add_form_to_list(list_id: int, form_id: int) -> bool:
    """Append `form_id` to a `BGSListForm` at runtime if not already present."""
    return bool(get_backend().add_form_to_list(int(list_id), int(form_id)))


def play_sound(sound_form_id: int, actor_id: int = 0) -> bool:
    """Play a `BGSSoundDescriptorForm`/`TESSound` globally (`actor_id=0`) or from an actor."""
    return bool(get_backend().play_sound(int(sound_form_id), int(actor_id)))


def add_skill_experience(skill_name: str, amount: float) -> bool:
    """Award skill XP to the player (e.g. `'Archery'`, `'Sneak'`, `'Speech'`)."""
    return bool(get_backend().add_skill_experience(str(skill_name), float(amount)))


def set_god_mode(enabled: bool = True) -> bool:
    """Toggle player god mode. It ends when your module is unloaded or a save is loaded."""
    _until_unloaded("god mode", 0, enabled, lambda: get_backend().set_god_mode(False))
    return bool(get_backend().set_god_mode(bool(enabled)))


def set_player_ai_driven(enabled: bool = True) -> bool:
    """Set whether player movement is AI-driven (`SetAIDriven`). The player gets the movement back
    when your module is unloaded or a save is loaded."""
    back = get_backend().set_player_ai_driven
    _until_unloaded("player led by the AI", 0, enabled, lambda: back(False))
    return bool(get_backend().set_player_ai_driven(bool(enabled)))


# ---------------------------------------------------------------------------
# PapyrusBridge Convenience Helpers (No ESP Required)
# ---------------------------------------------------------------------------


def say_topic(
    actor_id: int,
    topic_id: int,
    *,
    speaker_id: int = 0,
    in_players_head: bool = False,
) -> PapyrusFuture:
    """Make `actor_id` speak a vanilla or ESP `TESTopic` via `ObjectReference.Say`."""
    speaker_arg = papyrus_form(speaker_id) if speaker_id else None
    return call_papyrus_method(
        int(actor_id),
        "ObjectReference",
        "Say",
        papyrus_form(topic_id),
        speaker_arg,
        bool(in_players_head),
    )


def send_assault_alarm(actor_id: int) -> PapyrusFuture:
    """Make `actor_id` trigger an assault alarm via `Actor.SendAssaultAlarm`."""
    return call_papyrus_method(int(actor_id), "Actor", "SendAssaultAlarm")


def set_relationship_rank(actor_id: int, target_id: int, rank: int) -> PapyrusFuture:
    """Set Papyrus relationship rank (`-4` .. `+4`) between `actor_id` and `target_id`."""
    return call_papyrus_method(
        int(actor_id),
        "Actor",
        "SetRelationshipRank",
        papyrus_form(target_id),
        int(rank),
    )


def set_alert(actor_id: int, alert: bool = True) -> PapyrusFuture:
    """Toggle `Actor.SetAlert(abAlerted)` via PapyrusBridge."""
    return call_papyrus_method(int(actor_id), "Actor", "SetAlert", bool(alert))


def set_look_at(
    actor_id: int, target_id: int = PLAYER_FORM_ID, *, pathing: bool = False
) -> PapyrusFuture:
    """Invoke `Actor.SetLookAt` via PapyrusBridge."""
    return call_papyrus_method(
        int(actor_id), "Actor", "SetLookAt", papyrus_form(target_id), bool(pathing)
    )


def clear_look_at(actor_id: int) -> PapyrusFuture:
    """Invoke `Actor.ClearLookAt` via PapyrusBridge."""
    return call_papyrus_method(int(actor_id), "Actor", "ClearLookAt")
