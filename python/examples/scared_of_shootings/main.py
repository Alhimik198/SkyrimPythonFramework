"""Pure-Python, ESP-free port of 'Scared of Shootings' powered by SPF GameApi v5."""

from __future__ import annotations

import time
from dataclasses import dataclass

import spf

TOPIC_PLAYER_IN_IRON_SIGHTS: int = 0x0003F501  # Vanilla Skyrim.esm dialogue topic (PIRN)
RESTRAIN_FURNITURE_BASE_IDS: frozenset[int] = frozenset(
    {
        0x000C4820,  # ShackleWallMarker
        0x000A19DF,  # BoundCaptiveMarker
        0x00045D99,  # WebFurnitureMarker
        0x000D8738,  # Wounded01FloorMarker
        0x000D873D,  # Wounded02FloorMarker
        0x00107EFA,  # Wounded02FloorMarkerJorrvaskr
        0x000D873E,  # Wounded03FloorMarker
    }
)

TICK_INTERVAL_SEC: float = 0.25
SAY_COOLDOWN_SEC: float = 3.0
FLEE_GRACE_SEC: float = 2.5


@dataclass(slots=True)
class _ActiveReaction:
    actor_id: int
    actor_name: str
    aim_elapsed: float = 0.0
    reaction: str = ""
    drew_weapon: bool = False
    last_say_ts: float = -1e9
    alarm_sent: bool = False
    flee_grace_elapsed: float = 0.0


_storage = spf.get_global_storage("scared_of_shootings")
_mcm: spf.McmPage | None = None
_timer_id: int = 0
_active: _ActiveReaction | None = None
_now_fn = time.monotonic


def _cfg_bool(key: str, default: bool) -> bool:
    if _mcm is not None:
        return bool(_mcm.get_widget_value(key, default))
    return bool(_storage.get(key, default))


def _cfg_int(key: str, default: int) -> int:
    if _mcm is not None:
        return int(_mcm.get_widget_value(key, default))
    return int(_storage.get(key, default))


def _cfg_float(key: str, default: float) -> float:
    if _mcm is not None:
        return float(_mcm.get_widget_value(key, default))
    return float(_storage.get(key, default))


def decide_reaction(
    *,
    confidence: int,
    count: int,
    can_move: bool,
    npc_level: int,
    player_level: int,
    alarm_seconds: int = 10,
) -> str:
    """Compute NPC reaction (`say`, `warn`, `flee`, `alarm`) matching original Confidence tiers."""
    if not can_move:
        return "say"
    if count >= alarm_seconds:
        return "alarm"
    if confidence <= 0:
        return "flee" if count >= 1 else "say"
    if confidence == 1:
        return "flee" if count >= 2 else "say"
    if confidence == 2:
        if count >= 6:
            return "flee" if npc_level < player_level else "warn"
        return "say"
    return "warn" if count >= 6 else "say"


def _can_npc_move(npc: spf.ActorSnapshot) -> bool:
    """Replicate getCanMove: restrained/wounded furniture locks NPCs in place."""
    if npc.sit_sleep_state == spf.SIT_SLEEP_NORMAL:
        return True
    ext = spf.get_actor_extended(npc.form_id)
    return not (ext is not None and ext.occupied_furniture_base_id in RESTRAIN_FURNITURE_BASE_IDS)


def _is_valid_aim_target(
    npc: spf.ActorSnapshot, *, max_relationship_rank: int
) -> bool:
    """Validate NPC eligibility identically to scaredOfShootingsShootMgefScript."""
    if npc.is_dead or npc.is_in_combat or npc.is_player_teammate:
        return False
    if not spf.has_keyword(npc.form_id, "ActorTypeNPC"):
        return False
    if not spf.has_line_of_sight(npc.form_id, spf.PLAYER_FORM_ID):
        return False
    detection = spf.get_detection_level(npc.form_id, spf.PLAYER_FORM_ID)
    if detection is None or detection <= 0:
        return False
    rel_rank = spf.get_relationship_rank(npc.form_id, spf.PLAYER_FORM_ID)
    if rel_rank is None or rel_rank >= max_relationship_rank:
        return False
    return not spf.is_hostile_to_actor(npc.form_id, spf.PLAYER_FORM_ID)


def _find_targeted_npc(player: spf.ActorSnapshot) -> spf.ActorSnapshot | None:
    """Return the living NPC currently under player crosshair while bow is fully drawn."""
    if player.is_dead or player.is_in_combat:
        return None
    if player.attack_state != spf.ATTACK_STATE_BOW_DRAWN:
        return None
    cross = spf.get_crosshair_ref()
    if (
        cross is None
        or not cross.is_actor
        or cross.is_dead
        or cross.form_id in (0, spf.PLAYER_FORM_ID)
    ):
        return None
    return spf.get_actor(cross.form_id)


def _stop_active_reaction(reason: str = "") -> None:
    """Release headtracking, movement block, expression, drawn weapon, and flee package."""
    global _active
    state = _active
    _active = None
    if state is None:
        return

    aid = state.actor_id
    spf.set_dont_move(aid, False)
    spf.clear_headtrack_target(aid, spf.HEADTRACK_SCRIPT)
    spf.clear_expression_override(aid)

    cur = spf.get_actor(aid)
    if cur is not None and not cur.is_dead and not cur.is_in_combat:
        if state.drew_weapon:
            spf.draw_weapon(aid, False)
        if state.reaction == "flee":
            spf.end_interrupt_package(aid, skip_dialogue=False)
            spf.evaluate_package(aid, immediate=True)

    if reason:
        spf.log_debug(
            f"[scared_of_shootings] Stopped reaction ({state.reaction or 'none'}) "
            f"on {state.actor_name}: {reason}"
        )


def _notify_debug(text: str) -> None:
    if _cfg_bool("debug_notifications", False):
        spf.show_notification(f"[SoS] {text}")


def _speak_warning_if_ready(state: _ActiveReaction, now: float) -> None:
    if now - state.last_say_ts >= SAY_COOLDOWN_SEC:
        spf.say_topic(state.actor_id, TOPIC_PLAYER_IN_IRON_SIGHTS)
        state.last_say_ts = now


def _apply_reaction(
    state: _ActiveReaction,
    npc: spf.ActorSnapshot,
    reaction: str,
    *,
    can_move: bool,
    now: float,
) -> None:
    aid = state.actor_id
    changed = reaction != state.reaction
    use_expr = _cfg_bool("use_expressions", True)
    flee_dist = max(250.0, _cfg_float("flee_distance", 500.0))

    if reaction == "say":
        if changed:
            if can_move:
                spf.set_dont_move(aid, True)
            if state.drew_weapon and not npc.is_in_combat:
                spf.draw_weapon(aid, False)
                state.drew_weapon = False
            spf.set_headtrack_target(aid, spf.PLAYER_FORM_ID, spf.HEADTRACK_SCRIPT)
            if use_expr:
                spf.set_expression(aid, spf.EXPRESSION_FEAR, 0.7)
            _notify_debug(f"{state.actor_name}: Say")
        _speak_warning_if_ready(state, now)

    elif reaction == "warn":
        if changed:
            if can_move:
                spf.set_dont_move(aid, True)
            if not npc.is_weapon_drawn and not state.drew_weapon:
                spf.draw_weapon(aid, True)
                state.drew_weapon = True
            spf.set_headtrack_target(aid, spf.PLAYER_FORM_ID, spf.HEADTRACK_SCRIPT)
            if use_expr:
                spf.set_expression(aid, spf.EXPRESSION_ANGER, 0.8)
            _notify_debug(f"{state.actor_name}: Warn")
        _speak_warning_if_ready(state, now)

    elif reaction == "flee":
        if changed:
            spf.set_dont_move(aid, False)
            spf.clear_headtrack_target(aid, spf.HEADTRACK_SCRIPT)
            if state.drew_weapon and not npc.is_in_combat:
                spf.draw_weapon(aid, False)
                state.drew_weapon = False
            if use_expr:
                spf.set_expression(aid, spf.EXPRESSION_FEAR, 1.0)
            spf.initiate_flee(
                aid,
                spf.PLAYER_FORM_ID,
                run_once=True,
                knows=True,
                combat_mode=False,
                flee_from_dist=flee_dist,
                flee_to_dist=flee_dist * 2.0,
            )
            _notify_debug(f"{state.actor_name}: Flee")

    elif reaction == "alarm" and changed:
        spf.set_dont_move(aid, False)
        spf.clear_headtrack_target(aid, spf.HEADTRACK_SCRIPT)
        spf.clear_expression_override(aid)
        if not state.alarm_sent:
            spf.send_assault_alarm(aid)
            state.alarm_sent = True
        _notify_debug(f"{state.actor_name}: Assault Alarm")

    state.reaction = reaction


def tick(dt_sec: float = TICK_INTERVAL_SEC) -> None:
    """Evaluate crosshair bow aiming against NPCs and drive reactions."""
    global _active

    if not _cfg_bool("enabled", True):
        if _active is not None:
            _stop_active_reaction("disabled")
        return

    player = spf.get_player()
    if player is None:
        _stop_active_reaction("no_player")
        return

    npc = _find_targeted_npc(player)
    if npc is None:
        if (
            _active is not None
            and _active.reaction == "flee"
            and not player.is_dead
            and not player.is_in_combat
            and player.attack_state == spf.ATTACK_STATE_BOW_DRAWN
        ):
            _active.flee_grace_elapsed += dt_sec
            if _active.flee_grace_elapsed < FLEE_GRACE_SEC:
                return
            _stop_active_reaction("flee_grace_expired")
            return
        _stop_active_reaction("no_bow_target")
        return

    max_rel = _cfg_int("max_relationship_rank", 2)
    if not _is_valid_aim_target(npc, max_relationship_rank=max_rel):
        _stop_active_reaction("target_invalid")
        return

    if _active is None or _active.actor_id != npc.form_id:
        _stop_active_reaction("target_switched")
        npc_name = npc.name or f"0x{npc.form_id:08X}"
        _active = _ActiveReaction(actor_id=npc.form_id, actor_name=npc_name)
    else:
        _active.aim_elapsed += dt_sec
        _active.flee_grace_elapsed = 0.0

    conf_av = spf.get_actor_value(npc.form_id, "Confidence")
    confidence = int(conf_av.current) if conf_av is not None else 2
    can_move = _can_npc_move(npc)
    alarm_sec = max(3, _cfg_int("alarm_seconds", 10))
    count = int(_active.aim_elapsed)

    reaction = decide_reaction(
        confidence=confidence,
        count=count,
        can_move=can_move,
        npc_level=npc.level,
        player_level=player.level,
        alarm_seconds=alarm_sec,
    )
    _apply_reaction(_active, npc, reaction, can_move=can_move, now=_now_fn())


def _on_enabled_changed(val: object) -> None:
    if not bool(val):
        _stop_active_reaction("mcm_disabled")


@spf.on("actor_action")
def _on_actor_action(ev: spf.EventContext) -> None:
    if not ev.payload.get("actor_is_player"):
        return
    if ev.payload.get("action_name") in ("bow_release", "begin_sheathe"):
        _stop_active_reaction(str(ev.payload.get("action_name", "")))


@spf.on("game_saving")
@spf.on("game_pre_load")
def _on_lifecycle_cleanup(_ev: spf.EventContext) -> None:
    _stop_active_reaction("lifecycle")


def on_load() -> None:
    global _mcm, _timer_id
    _mcm = (
        spf.McmPage("scared_of_shootings", title="Scared of Shootings")
        .bind_storage(_storage)
        .collapsing_header("General")
        .checkbox("enabled", "Enable NPC Bow Aim Reactions", True, on_change=_on_enabled_changed)
        .checkbox("use_expressions", "Apply Facial Expressions", True)
        .checkbox("debug_notifications", "Show Reaction Notifications", False)
        .collapsing_header("Thresholds & Distances")
        .slider_int("alarm_seconds", "Seconds Before Assault Alarm", 10, 3, 30)
        .slider_float("flee_distance", "Flee Distance (units)", 500.0, 250.0, 1500.0)
        .slider_int("max_relationship_rank", "Ignore Relationship Rank >=", 2, 0, 4)
    )
    _mcm.update()
    _timer_id = spf.every(TICK_INTERVAL_SEC, lambda: tick(TICK_INTERVAL_SEC), pause_in_menus=True)
    spf.log_info("[scared_of_shootings] Loaded pure-Python module (ESP-free).")


def on_unload() -> None:
    global _timer_id
    if _timer_id:
        spf.cancel_timer(_timer_id)
        _timer_id = 0
    _stop_active_reaction("unload")
