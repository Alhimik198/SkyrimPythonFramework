"""API Smoke Test: in-game verification of fixed GameApi/FormJournal mutations.

Press Shift+F9 in game (module is disabled by default; enable in Control Center -> Modules).
Picks the nearest living, non-player, non-essential, 3D-loaded NPC and runs sequential
checks, logging BEFORE and AFTER snapshots to ``SkyrimPythonFramework.log`` via
``spf.log_info`` and restoring the NPC's original state at each step.
"""

from __future__ import annotations

import spf

_TAG = "[api_smoke_test]"
_GOLD_FORM_ID = 0x0000000F
_STEP_DELAY_S = 0.2
_running = False


def _pick_target_npc() -> tuple[spf.NearbyRefSnapshot, spf.ActorSnapshot] | None:
    refs = spf.get_references_in_range(spf.PLAYER_FORM_ID, 2048.0, 64, actors_only=True) or []
    for ref in sorted(refs, key=lambda r: r.distance):
        if ref.form_id in (0, spf.PLAYER_FORM_ID) or ref.is_dead or not ref.is_3d_loaded:
            continue
        actor = spf.get_actor(ref.form_id)
        if actor is None or actor.is_player or actor.is_dead or actor.is_essential:
            continue
        return ref, actor
    return None


def _log(msg: str) -> None:
    spf.log_info(f"{_TAG} {msg}")


async def _pause(seconds: float = _STEP_DELAY_S) -> None:
    await spf.sleep(seconds)


async def _check_actor_values(npc_id: int) -> None:
    before = spf.get_actor_value(npc_id, "Stamina")
    _log(f"1.mod_actor_value BEFORE: {before}")
    ok_add = spf.mod_actor_value(npc_id, "Stamina", 50.0)
    await _pause()
    after = spf.get_actor_value(npc_id, "Stamina")
    ok_sub = spf.mod_actor_value(npc_id, "Stamina", -50.0)
    await _pause()
    restored = spf.get_actor_value(npc_id, "Stamina")
    _log(
        f"1.mod_actor_value AFTER (+50 ok={ok_add}): {after} | "
        f"RESTORED (-50 ok={ok_sub}): {restored}"
    )

    hp_before = spf.get_actor_value(npc_id, "Health")
    ok_dmg = spf.damage_actor_value(npc_id, "Health", 15.0)
    await _pause()
    hp_dmg = spf.get_actor_value(npc_id, "Health")
    ok_res = spf.restore_actor_value(npc_id, "Health", 15.0)
    await _pause()
    hp_after = spf.get_actor_value(npc_id, "Health")
    _log(
        f"2.damage/restore Health BEFORE: {hp_before} -> DMG(ok={ok_dmg}): {hp_dmg} "
        f"-> RESTORED(ok={ok_res}): {hp_after}"
    )


async def _check_inventory_and_equip(npc_id: int) -> None:
    def _player_gold() -> int:
        inv = spf.get_inventory(spf.PLAYER_FORM_ID, 512) or []
        return sum(item.count for item in inv if item.form_id == _GOLD_FORM_ID)

    gold_before = _player_gold()
    spf.add_item(spf.PLAYER_FORM_ID, _GOLD_FORM_ID, 5, silent=False)
    await _pause()
    gold_mid = _player_gold()
    spf.remove_item(spf.PLAYER_FORM_ID, _GOLD_FORM_ID, 5, silent=False)
    await _pause()
    gold_after = _player_gold()
    _log(
        f"3.add/remove Gold(silent=False) player: before={gold_before}, "
        f"+5={gold_mid}, after={gold_after}"
    )

    sword = spf.lookup_form_by_editor_id("IronSword")
    if sword is not None:
        spf.add_item(npc_id, sword.form_id, 1, silent=True)
        await _pause()
        mid_cnt = sum(
            it.count for it in (spf.get_inventory(npc_id, 256) or []) if it.form_id == sword.form_id
        )
        spf.remove_item(npc_id, sword.form_id, 1, silent=True)
        await _pause()
        end_cnt = sum(
            it.count for it in (spf.get_inventory(npc_id, 256) or []) if it.form_id == sword.form_id
        )
        _log(f"3b.add/remove IronSword NPC: after_add={mid_cnt}, after_remove={end_cnt}")

    dagger = spf.lookup_form_by_editor_id("IronDagger")
    if dagger is None:
        _log("4.equip/unequip SKIPPED: IronDagger not found")
        return
    ext_before = spf.get_actor_extended(npc_id)
    ok_eq = spf.equip_item(npc_id, dagger.form_id, 1, force=True, silent=True)
    await _pause()
    ext_eq = spf.get_actor_extended(npc_id)
    ok_un = spf.unequip_item(npc_id, dagger.form_id, 1, force=True, silent=True)
    await _pause()
    ext_un = spf.get_actor_extended(npc_id)
    spf.remove_item(npc_id, dagger.form_id, 1, silent=True)
    await _pause()
    r0 = ext_before.equipped_right_form_id if ext_before else 0
    r1 = ext_eq.equipped_right_form_id if ext_eq else 0
    r2 = ext_un.equipped_right_form_id if ext_un else 0
    _log(
        f"4.equip/unequip(force=True) BEFORE right={r0:#x}, "
        f"EQ(ok={ok_eq}) right={r1:#x}, UNEQ(ok={ok_un}) right={r2:#x}"
    )


async def _check_magic_and_perks(npc_id: int) -> None:
    spell = spf.lookup_form_by_editor_id("Oakflesh") or spf.lookup_form_by_editor_id("Healing")
    if spell is not None:
        sid = spell.form_id
        had_before = spf.has_spell(npc_id, sid)
        spf.add_spell(npc_id, sid)
        await _pause()
        has_after = spf.has_spell(npc_id, sid)
        spf.cast_spell(npc_id, sid, npc_id)
        await _pause(0.35)
        ext_cast = spf.get_actor_extended(npc_id)
        n_fx_cast = len(ext_cast.active_effects) if ext_cast else -1
        # Unresolved explicit caster_id must NOT act as wildcard and dispel Oakflesh.
        spf.dispel_spell(npc_id, sid, 0xDEADBEEF)
        await _pause()
        ext_bad_caster = spf.get_actor_extended(npc_id)
        n_fx_bad = len(ext_bad_caster.active_effects) if ext_bad_caster else -1
        spf.dispel_spell(npc_id, sid, npc_id)
        await _pause()
        ext_disp = spf.get_actor_extended(npc_id)
        n_fx_disp = len(ext_disp.active_effects) if ext_disp else -1
        spf.remove_spell(npc_id, sid)
        await _pause()
        has_removed = spf.has_spell(npc_id, sid)
        _log(
            f"5.spell({spell.editor_id}) had_before={had_before} -> added={has_after} "
            f"-> fx_cast={n_fx_cast} -> fx_bad_caster={n_fx_bad} -> fx_dispelled={n_fx_disp} "
            f"-> removed_has={has_removed}"
        )
    else:
        _log("5.spell SKIPPED: Oakflesh/Healing not found")

    perk = spf.lookup_form_by_editor_id("LightFoot") or spf.lookup_form_by_editor_id("Stealth00")
    if perk is not None:
        pid = perk.form_id
        had_before = spf.has_perk(npc_id, pid)
        spf.add_perk(npc_id, pid, 1)
        await _pause()
        has_after = spf.has_perk(npc_id, pid)
        spf.remove_perk(npc_id, pid)
        await _pause()
        has_removed = spf.has_perk(npc_id, pid)
        _log(
            f"6.NPC perk({perk.editor_id}) BEFORE={had_before} -> AFTER_ADD={has_after} "
            f"-> AFTER_REMOVE={has_removed}"
        )
    else:
        _log("6.NPC perk SKIPPED: LightFoot/Stealth00 not found")


async def _check_flags_and_state(npc_id: int) -> None:
    orig = spf.get_actor(npc_id)
    orig_ess = orig.is_essential if orig else False
    orig_prot = orig.is_protected if orig else False
    spf.set_essential(npc_id, True)
    await _pause()
    s1 = spf.get_actor(npc_id)
    spf.set_protected(npc_id, True)
    await _pause()
    s2 = spf.get_actor(npc_id)
    spf.set_essential(npc_id, orig_ess)
    spf.set_protected(npc_id, orig_prot)
    await _pause()
    _log(
        f"7.essential/protected orig=({orig_ess},{orig_prot}) -> "
        f"set_ess(True)=({s1.is_essential if s1 else None},{s1.is_protected if s1 else None}) -> "
        f"set_prot(True)=({s2.is_essential if s2 else None},{s2.is_protected if s2 else None})"
    )

    spf.set_dont_move(npc_id, True)
    await _pause()
    dm_actor = spf.get_actor(npc_id)
    dm_ext = spf.get_actor_extended(npc_id)
    spf.set_dont_move(npc_id, False)
    await _pause()
    dm_rest = spf.get_actor(npc_id)
    dm_rest_ext = spf.get_actor_extended(npc_id)
    _log(
        f"8.set_dont_move(True) life={dm_actor.life_state if dm_actor else None} (6=kRestrained) "
        f"blocked={dm_ext.is_movement_blocked if dm_ext else None} | "
        f"RESTORED life={dm_rest.life_state if dm_rest else None} "
        f"blocked={dm_rest_ext.is_movement_blocked if dm_rest_ext else None}"
    )

    orig_tm = orig.is_player_teammate if orig else False
    spf.set_player_teammate(npc_id, not orig_tm)
    await _pause()
    tm_mid = spf.get_actor(npc_id)
    spf.set_player_teammate(npc_id, orig_tm)
    await _pause()
    tm_end = spf.get_actor(npc_id)
    _log(
        f"9.set_player_teammate orig={orig_tm} -> "
        f"toggled={tm_mid.is_player_teammate if tm_mid else None} -> "
        f"restored={tm_end.is_player_teammate if tm_end else None}"
    )

    ok_a1 = spf.set_alpha(npc_id, 0.35)
    await _pause(0.6)
    ok_a2 = spf.set_alpha(npc_id, 1.0)
    await _pause()
    _log(f"10.set_alpha(0.35 hold 0.6s, restore 1.0): ok_dim={ok_a1}, ok_restore={ok_a2}")


async def _check_transforms_and_world(npc_id: int) -> None:
    orig = spf.get_actor(npc_id)
    if orig is None:
        _log("11.transforms SKIPPED: get_actor returned None")
        return
    ox, oy, oz = orig.pos.x, orig.pos.y, orig.pos.z
    ax, ay, az = orig.angle.x, orig.angle.y, orig.angle.z

    spf.set_angle(npc_id, ax, ay, az + 1.0)
    await _pause()
    after_ang = spf.get_actor(npc_id)
    spf.set_position(npc_id, ox, oy, oz + 10.0)
    await _pause()
    after_pos = spf.get_actor(npc_id)
    spf.move_to(npc_id, spf.PLAYER_FORM_ID, 120.0, 0.0, 0.0)
    await _pause(0.3)
    after_move = spf.get_actor(npc_id)
    spf.set_position(npc_id, ox, oy, oz)
    spf.set_angle(npc_id, ax, ay, az)
    await _pause()
    move_str = f"({after_move.pos.x:.1f},{after_move.pos.y:.1f})" if after_move else "None"
    _log(
        f"11.transforms orig_z={oz:.1f}, ang_z={az:.2f} -> "
        f"set_angle_z={after_ang.angle.z if after_ang else None} -> "
        f"set_pos_z={after_pos.pos.z if after_pos else None} -> "
        f"move_to={move_str}"
    )

    det_before = spf.get_ref_details(npc_id)
    orig_blk = det_before.is_activation_blocked if det_before else False
    spf.set_activation_blocked(npc_id, not orig_blk)
    await _pause()
    det_mid = spf.get_ref_details(npc_id)
    spf.set_activation_blocked(npc_id, orig_blk)
    await _pause()
    blk_mid = det_mid.is_activation_blocked if det_mid else None
    _log(f"12.set_activation_blocked orig={orig_blk} -> toggled={blk_mid}")

    ok_c0 = spf.set_ref_collision(npc_id, False)
    await _pause()
    ok_c1 = spf.set_ref_collision(npc_id, True)
    await _pause()
    _log(f"13.set_ref_collision False->True: ok_off={ok_c0}, ok_on={ok_c1}")


async def _check_audio_xp_clones_and_death(npc_id: int) -> None:
    snd = spf.lookup_form_by_editor_id("UIItemGoldUp") or spf.lookup_form_by_editor_id("MAGFail")
    ok_snd = spf.play_sound(snd.form_id, 0) if snd is not None else False
    await _pause()
    _log(f"14.play_sound TESSound global ({snd.editor_id if snd else 'missing'}): ok={ok_snd}")

    bad_xp_ok = spf.add_skill_experience("Health", 10.0)
    _log(f"15.add_skill_experience('Health', 10.0) returned={bad_xp_ok} (expect False)")

    for ed_id in ("IronSword", "IronArrow", "SpellTomeFlames"):
        base = spf.lookup_form_by_editor_id(ed_id)
        if base is None:
            _log(f"16.clone_form({ed_id}) SKIPPED: template missing")
            continue
        clone = spf.clone_form(base.form_id)
        details = spf.get_form_details(clone.form_id) if clone is not None else None
        _log(
            f"16.clone_form({ed_id}) -> id={clone.form_id if clone else 0:#x}, "
            f"name={details.name if details else None!r}, "
            f"val={details.value if details else None}, "
            f"wt={details.weight if details else None}, "
            f"dmg={details.attack_damage if details else None}, "
            f"kw={len(details.keywords) if details else 0}"
        )

    before_k = spf.get_actor(npc_id)
    spf.kill_actor(npc_id)
    await _pause(0.8)
    dead_snap = spf.get_actor(npc_id)
    spf.resurrect_actor(npc_id, reset_inventory=False, attach_3d=True)
    await _pause(0.5)
    alive_snap = spf.get_actor(npc_id)
    _log(
        f"17.kill/resurrect BEFORE dead={before_k.is_dead if before_k else None} -> "
        f"KILLED(dead={dead_snap.is_dead if dead_snap else None}, "
        f"life={dead_snap.life_state if dead_snap else None}) -> "
        f"RESURRECTED(dead={alive_snap.is_dead if alive_snap else None}, "
        f"life={alive_snap.life_state if alive_snap else None})"
    )


async def _run_smoke_test() -> None:
    global _running
    try:
        picked = _pick_target_npc()
        if picked is None:
            _log("No living non-essential 3D-loaded NPC within 2048 units.")
            spf.show_notification("api_smoke_test: no suitable nearby NPC")
            return
        ref, actor = picked
        _log(f"START target={actor.name!r} (0x{ref.form_id:08X}, dist={ref.distance:.1f})")
        spf.show_notification(f"api_smoke_test: running on {actor.name}")

        for fn in (
            _check_actor_values,
            _check_inventory_and_equip,
            _check_magic_and_perks,
            _check_flags_and_state,
            _check_transforms_and_world,
            _check_audio_xp_clones_and_death,
        ):
            try:
                await fn(ref.form_id)
            except Exception as exc:  # noqa: BLE001 - continue remaining checks after a step failure
                _log(f"{fn.__name__} ERROR: {exc!r}")

        spf.show_notification("api_smoke_test: complete (see SkyrimPythonFramework.log)")
    finally:
        _running = False
        _log("DONE")


@spf.on_hotkey("F9", shift=True)
def _trigger(_ev: spf.EventContext) -> None:
    global _running
    if _running:
        _log("already running; ignoring Shift+F9")
        return
    _running = True
    spf.spawn_task(_run_smoke_test())


def on_load() -> None:
    _log("ready: Shift+F9")
