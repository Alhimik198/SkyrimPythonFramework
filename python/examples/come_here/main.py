"""Summon the NPC under the crosshair (or aim ray) to walk over on Shift+F9."""

from __future__ import annotations

import math

import spf

FOLLOW_PACKAGE_FORM_ID = 0x0004B037  # DefaultFollowPlayer (Skyrim.esm, 0 conditions)
FOLLOW_PRIORITY = 100
MAX_AIM_RANGE = 2500.0
MAX_AIM_ANGLE_DEG = 14.0
ARRIVAL_DISTANCE = 235.0
MAX_FOLLOW_SECONDS = 25.0

# npc_form_id -> (npc_name, timer_id)
_active_packages: dict[int, tuple[str, int]] = {}


def _distance_3d(a: spf.Vec3, b: spf.Vec3) -> float:
    dx = a.x - b.x
    dy = a.y - b.y
    dz = a.z - b.z
    return math.sqrt(dx * dx + dy * dy + dz * dz)


def _find_npc_by_aim_ray(player: spf.ActorSnapshot) -> spf.ActorSnapshot | None:
    """Find the closest living NPC within a narrow forward cone along player aim."""
    yaw = player.angle.z
    pitch = player.angle.x
    cos_p = math.cos(pitch)
    fx = math.sin(yaw) * cos_p
    fy = math.cos(yaw) * cos_p
    fz = -math.sin(pitch)

    eye_x = player.pos.x
    eye_y = player.pos.y
    eye_z = player.pos.z + 115.0

    refs = spf.get_references_in_range(spf.PLAYER_FORM_ID, MAX_AIM_RANGE, 64, actors_only=True)
    if not refs:
        return None

    best_id = 0
    best_score = 1e9
    for ref in refs:
        if not ref.is_actor or ref.is_dead or ref.form_id == spf.PLAYER_FORM_ID:
            continue
        dx = ref.pos.x - eye_x
        dy = ref.pos.y - eye_y
        dz = (ref.pos.z + 90.0) - eye_z
        dist = math.sqrt(dx * dx + dy * dy + dz * dz)
        if dist < 1.0:
            continue
        dot = max(-1.0, min(1.0, (dx * fx + dy * fy + dz * fz) / dist))
        ang_deg = math.degrees(math.acos(dot))
        if ang_deg <= MAX_AIM_ANGLE_DEG:
            score = ang_deg + (dist / MAX_AIM_RANGE) * 2.5
            if score < best_score:
                best_score = score
                best_id = ref.form_id

    return spf.get_actor(best_id) if best_id else None


def _evaluate_package(npc_id: int, context: str) -> None:
    """Trigger immediate native AI package re-evaluation on the target NPC."""
    if not spf.evaluate_package(npc_id, immediate=True):
        spf.log_warn(f"[come_here] Native evaluate_package enqueue failed ({context}).")


def _release_follow_package(npc_id: int, reason: str, *, notify: bool = False) -> None:
    entry = _active_packages.pop(npc_id, None)
    if entry is None:
        return
    npc_name, timer_id = entry
    spf.cancel_timer(timer_id)

    rem_fut = spf.call_papyrus_static(
        "ActorUtil",
        "RemovePackageOverride",
        spf.papyrus_form(npc_id),
        spf.papyrus_form(FOLLOW_PACKAGE_FORM_ID),
    )

    def _on_removed(f: spf.PapyrusFuture) -> None:
        spf.log_info(
            f"[come_here] ActorUtil.RemovePackageOverride({npc_name}, {reason}) -> "
            f"ok={f.ok}, result={f.result!r}, err={f.error}"
        )
        _evaluate_package(npc_id, f"release:{reason}")

    rem_fut.add_done_callback(_on_removed)

    if notify and reason == "arrived":
        spf.show_notification(spf.tr("{name} is here.").format(name=npc_name))


def _release_all(reason: str) -> None:
    for npc_id in list(_active_packages.keys()):
        _release_follow_package(npc_id, reason, notify=False)


def _summon_npc(npc: spf.ActorSnapshot, player: spf.ActorSnapshot, source: str) -> None:
    if npc.is_dead or npc.form_id == spf.PLAYER_FORM_ID:
        return
    npc_id = npc.form_id
    npc_name = npc.name or f"0x{npc_id:08X}"
    dist = _distance_3d(player.pos, npc.pos)
    if dist <= ARRIVAL_DISTANCE:
        spf.log_info(f"[come_here] {npc_name} already nearby ({dist:.0f}u)")
        spf.show_notification(spf.tr("{name} is near already.").format(name=npc_name))
        return

    old = _active_packages.pop(npc_id, None)
    if old is not None:
        spf.cancel_timer(old[1])

    spf.log_info(f"[come_here] Summoning {npc_name} (0x{npc_id:08X}) via {source}")
    spf.show_notification(spf.tr("Calling {name}...").format(name=npc_name))

    fut = spf.call_papyrus_static(
        "ActorUtil",
        "AddPackageOverride",
        spf.papyrus_form(npc_id),
        spf.papyrus_form(FOLLOW_PACKAGE_FORM_ID),
        FOLLOW_PRIORITY,
        0,
    )

    def _on_override_done(f: spf.PapyrusFuture) -> None:
        spf.log_info(
            f"[come_here] ActorUtil.AddPackageOverride({npc_name}) -> "
            f"ok={f.ok}, result={f.result!r}, err={f.error}"
        )
        if not f.ok:
            spf.show_notification(spf.tr("Could not call {name}.").format(name=npc_name))
            return

        _evaluate_package(npc_id, "summon")

        elapsed = 0.0

        def _check_arrival() -> None:
            nonlocal elapsed
            if npc_id not in _active_packages:
                return
            elapsed += 0.5
            cur_player = spf.get_player()
            actor = spf.get_actor(npc_id)
            if cur_player is None or actor is None or actor.is_dead:
                _release_follow_package(npc_id, "missing_or_dead", notify=False)
                return
            if _distance_3d(cur_player.pos, actor.pos) <= ARRIVAL_DISTANCE:
                _release_follow_package(npc_id, "arrived", notify=True)
                return
            if elapsed >= MAX_FOLLOW_SECONDS:
                _release_follow_package(npc_id, "timeout", notify=False)

        timer_id = spf.every(0.5, _check_arrival, pause_in_menus=True)
        _active_packages[npc_id] = (npc_name, timer_id)

    fut.add_done_callback(_on_override_done)


@spf.on_hotkey("F9", shift=True)
def _on_summon_hotkey(_event: spf.EventContext) -> None:
    player = spf.get_player()
    if player is None or player.is_dead:
        return

    cross = spf.get_crosshair_ref()
    if (
        cross is not None
        and cross.is_actor
        and not cross.is_dead
        and cross.form_id != spf.PLAYER_FORM_ID
    ):
        actor = spf.get_actor(cross.form_id)
        if actor is not None and not actor.is_dead:
            _summon_npc(actor, player, "crosshair")
            return

    ray_actor = _find_npc_by_aim_ray(player)
    if ray_actor is not None:
        _summon_npc(ray_actor, player, "aim")
        return

    spf.log_info("[come_here] No living NPC found under crosshair or aim ray.")
    spf.show_notification(spf.tr("Nobody under the crosshair."))


@spf.on("game_saving")
def _on_game_saving(_event: spf.EventContext) -> None:
    _release_all("game_saving")


@spf.on("game_pre_load")
def _on_game_pre_load(_event: spf.EventContext) -> None:
    _release_all("game_pre_load")


def on_load() -> None:
    spf.log_info("come_here ready: aim at an NPC and press Shift+F9")
    if spf.get_session_info().get("in_game", False):
        spf.show_notification(spf.tr("Come Here is ready: Shift+F9"))


def on_unload() -> None:
    _release_all("unload")
