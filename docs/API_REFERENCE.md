# SPF Python API — справочник

Сгенерировано из кода (`python -m tools.gen_api_reference`): сигнатуры точные, описания — первая
строка docstring. Руководство с примерами и объяснениями: [SCRIPTING_GUIDE.md](SCRIPTING_GUIDE.md).
Всё перечисленное доступно как `spf.<имя>` после `import spf`, раздел `spf.player` — как
`spf.player.<имя>`.

Версия SDK: `0.2.0`.


## `spf.acting`

- **class `BorrowedNpc`** — One NPC inside ``borrow_npcs``.
  - `cast(self, spell: 'int', target: 'int | BorrowedNpc' = 0, *, seconds: 'float' = 0.0, timeout: 'float' = 12.0) -> 'bool'` — Cast a spell or a shout once, at itself by default. True when the spell went off.
  - `check(self) -> 'None'` — Raise ``NpcInterrupted`` when any NPC of the scene can no longer act.
  - `face(self, target: 'int | Sequence[float]') -> 'None'` — Turn the whole body there. Seated NPCs stay as they are: use `look_at` for them.
  - `go_to(self, place: 'int | Sequence[float]', *, radius: 'float' = 60.0, speed: 'int' = 0, timeout: 'float' = 45.0) -> 'str'` — Walk there and stay. Returns "arrived" or why not, as `npc_travel_end` does.
  - `look_at(self, target: 'int | Vec3 | Sequence[float] | BorrowedNpc | None') -> 'None'` — Turn the head to somebody or to a point; None looks away.
  - `mood(self, name: 'str | None', strength: 'float' = 0.8) -> 'None'` — Face expression, one of `MOODS`; None is the usual face.
  - `perform(self, animation: 'str | int | tuple[str | int, ...]', *, longest: 'float' = 6.0, clip: 'str' = '') -> 'bool'` — Play an animation to its end, `longest` seconds at most. True when it really played.
  - `say(self, topics: 'int | Iterable[int]') -> 'float'` — Speak the first of `topics` this NPC has a line for. Returns its seconds, 0 for silence.
  - `sit_on(self, furniture: 'int', *, timeout: 'float' = 45.0) -> 'str'` — Walk to a chair, a bed or a workbench and use it.
  - `wait(self, seconds: 'float') -> 'None'` — Sleep, but wake with ``NpcInterrupted`` when the scene breaks.
- **class `NpcInterrupted`** — A borrowed NPC can no longer act its part: a fight, a talk with the player, a quest scene.
- **class `NpcUnavailable`** — The NPC cannot be borrowed now; `reason` says why.
- **class `borrow_npcs`** — Take NPCs for a scene: all of them or, with ``NpcUnavailable``, none.
  - `holder(actor_id: 'int') -> 'str | None'` — Id of the module that has borrowed the NPC, or None.
- `is_speaking(actor_id: 'int') -> 'bool'` — Is the NPC saying a voiced line now?

## `spf.actor_ai`

- `activate_ref(ref_id: 'int', activator_id: 'int' = 20, *, default_processing_only: 'bool' = False) -> 'bool'` — Activate an object reference (`ActivateRef`) on behalf of `activator_id`.
- `add_form_to_list(list_id: 'int', form_id: 'int') -> 'bool'` — Append `form_id` to a `BGSListForm` at runtime if not already present.
- `add_perk(actor_id: 'int', perk_id: 'int', rank: 'int' = 0) -> 'bool'` — Grant a `BGSPerk` to `actor_id`.
- `add_shout(actor_id: 'int', shout_id: 'int') -> 'bool'` — Add a `TESShout` to `actor_id`.
- `add_skill_experience(skill_name: 'str', amount: 'float') -> 'bool'` — Award skill XP to the player (e.g. `'Archery'`, `'Sneak'`, `'Speech'`).
- `apply_art_object(ref_id: 'int', art_id: 'int', duration: 'float' = -1.0) -> 'bool'` — Attach a visual `BGSArtObject` effect onto `ref_id`.
- `apply_effect_shader(ref_id: 'int', shader_id: 'int', duration: 'float' = -1.0) -> 'bool'` — Apply a visual `TESEffectShader` onto `ref_id`.
- `clear_all_crime_gold(faction_id: 'int' = 0) -> 'bool'` — Clear player crime gold for `faction_id` (or all factions when `0`).
- `clear_expression_override(actor_id: 'int') -> 'bool'` — Clear FaceGen facial expression override on `actor_id`.
- `clear_furniture(actor_id: 'int') -> 'bool'` — Make a sitting or sleeping NPC stand up; for a standing one, forget its furniture.
- `clear_headtrack_target(actor_id: 'int', track_type: 'int' = 2, *, default_hold: 'bool' = False) -> 'bool'` — Clear an actor's active headtrack target for `track_type`.
- `clear_look_at(actor_id: 'int') -> 'PapyrusFuture'` — Invoke `Actor.ClearLookAt` via PapyrusBridge.
- `clear_quest_alias(quest_id: 'int', alias: 'int | str' = 0, *, alias_id: 'int' = 0, alias_name: 'str' = '') -> 'bool'` — Clear a `ReferenceAlias` on an ESP/ESM quest via native VM dispatch.
- `create_detection_event(actor_id: 'int', x: 'float', y: 'float', z: 'float', sound_level: 'int' = 50, source_ref_id: 'int' = 0) -> 'bool'` — Create a stealth AI sound/detection stimulus at `(x, y, z)`.
- `draw_weapon(actor_id: 'int', draw: 'bool' = True) -> 'bool'` — Force `actor_id` to draw (`True`) or sheathe (`False`) weapon/magic hands.
- `enable_ai(actor_id: 'int', enable: 'bool' = True) -> 'bool'` — Enable or disable full AI processing on `actor_id`. Enabled when your module is unloaded.
- `end_dialogue(actor_id: 'int') -> 'bool'` — End active dialogue session with `actor_id`.
- `end_interrupt_package(actor_id: 'int', *, skip_dialogue: 'bool' = False) -> 'bool'` — Terminate an actor's active interrupt/flee package and resume normal AI.
- `form_list_has_form(list_id: 'int', form_id: 'int') -> 'bool | None'` — Return whether `BGSListForm` `list_id` contains `form_id`.
- `get_crime_gold(faction_id: 'int') -> 'CrimeGoldSnapshot | None'` — Return player bounty and enemy/expelled flags for `faction_id`.
- `get_distance(ref_a_id: 'int', ref_b_id: 'int' = 20) -> 'float | None'` — Return 3D distance in Skyrim units between two loaded references.
- `get_faction_reaction(actor_id: 'int', other_id: 'int' = 20) -> 'int | None'` — Return faction reaction enum (`0=Neutral`, `1=Enemy`, `2=Ally`, `3=Friend`).
- `get_form_list(list_id: 'int', limit: 'int' = 512) -> 'list[FormSnapshot] | None'` — Return all entries inside a `BGSListForm` as `FormSnapshot` items, or None.
- `get_heading_angle(ref_id: 'int', target_id: 'int' = 20, *, abs_angle: 'bool' = False) -> 'float | None'` — Return heading angle (degrees) from `ref_id` to `target_id`.
- `get_player_extra() -> 'PlayerExtraSnapshot | None'` — Return player god-mode, telekinesis/grab, and follower command state.
- `get_ref_details(ref_id: 'int') -> 'RefDetailsSnapshot | None'` — Return extended metadata, lock state, owner, linked ref, and location for `ref_id`.
- `get_relationship_rank(actor_id: 'int', target_id: 'int' = 20) -> 'int | None'` — Return Skyrim relationship rank between `-4` (Archnemesis) and `+4` (Lover).
- `has_line_of_sight(observer_id: 'int', target_id: 'int' = 20) -> 'bool | None'` — Return whether `observer_id` has direct line of sight to `target_id`.
- `has_magic_effect_with_keyword(actor_id: 'int', keyword_editor_id: 'str') -> 'bool | None'` — Return whether `actor_id` has any active magic effect tagged with `keyword_editor_id`.
- `initiate_flee(actor_id: 'int', flee_from_id: 'int' = 20, *, run_once: 'bool' = True, knows: 'bool' = True, combat_mode: 'bool' = False, flee_from_dist: 'float' = 500.0, flee_to_dist: 'float' = 1000.0) -> 'bool'` — Make an NPC natively flee away from `flee_from_id` without requiring an ESP package.
- `interrupt_cast(actor_id: 'int', *, restore_magicka: 'bool' = False) -> 'bool'` — Interrupt any spell currently being cast by `actor_id`.
- `is_hostile_to_actor(actor_id: 'int', target_id: 'int' = 20) -> 'bool | None'` — Return whether `actor_id` considers `target_id` hostile.
- `kill_actor(actor_id: 'int') -> 'bool'` — Immediately kill a non-player actor.
- `knock_explosion(actor_id: 'int', x: 'float', y: 'float', z: 'float', magnitude: 'float' = 1.0) -> 'bool'` — Apply an explosion impulse/ragdoll knockback from `(x, y, z)` to `actor_id`.
- `knock_paralyze(actor_id: 'int') -> 'bool'` — Drop a paralysed actor to the ground. Nothing happens while its Paralysis value is 0.
- `mod_crime_gold(faction_id: 'int', amount: 'int', *, violent: 'bool' = False) -> 'bool'` — Add/subtract player crime gold for `faction_id`.
- `move_to_nearest_navmesh(ref_id: 'int', min_offset: 'float' = 0.0) -> 'bool'` — Snap `ref_id` onto the nearest valid navmesh triangle.
- `play_idle(actor_id: 'int', idle_id: 'int', target_ref_id: 'int' = 0) -> 'bool'` — Play a `TESIdleForm` animation on `actor_id`.
- `play_ref_animation(ref_id: 'int', from_seq: 'str', to_seq: 'str') -> 'bool'` — Play a Gamebryo NiController animation sequence on `ref_id`.
- `play_sound(sound_form_id: 'int', actor_id: 'int' = 0) -> 'bool'` — Play a `BGSSoundDescriptorForm`/`TESSound` globally (`actor_id=0`) or from an actor.
- `player_pay_crime_gold(faction_id: 'int', *, remove_stolen: 'bool' = True, go_to_jail: 'bool' = False) -> 'bool'` — Trigger native fine payment on `faction_id`.
- `put_created_package(actor_id: 'int', package_id: 'int', *, temp_package: 'bool' = True, allow_from_furniture: 'bool' = True) -> 'bool'` — Push an existing `TESPackage` onto `actor_id` natively (`PutCreatedPackage`).
- `travel_to_ref(actor_id: 'int', target_id: 'int', *, radius: 'float' = 64.0, speed: 'int' = 0) -> 'bool'` — Send an NPC to `target_id` with a runtime-created temp Travel package.
- `clear_travel_package(actor_id: 'int') -> 'bool'` — Drop a package from `travel_to_ref` and let the NPC return to its schedule.
- `remove_perk(actor_id: 'int', perk_id: 'int') -> 'bool'` — Remove a `BGSPerk` from `actor_id`.
- `reset_inventory(actor_id: 'int', *, leveled_only: 'bool' = False) -> 'bool'` — Reset `actor_id`'s container inventory to template defaults.
- `resurrect_actor(actor_id: 'int', *, reset_inventory: 'bool' = False, attach_3d: 'bool' = True) -> 'bool'` — Resurrect a dead non-player actor.
- `say_topic(actor_id: 'int', topic_id: 'int', *, speaker_id: 'int' = 0, in_players_head: 'bool' = False) -> 'PapyrusFuture'` — Make `actor_id` speak a vanilla or ESP `TESTopic` via `ObjectReference.Say`.
- `send_assault_alarm(actor_id: 'int') -> 'PapyrusFuture'` — Make `actor_id` trigger an assault alarm via `Actor.SendAssaultAlarm`.
- `send_player_to_jail(faction_id: 'int', *, remove_inventory: 'bool' = True, real_jail: 'bool' = True) -> 'bool'` — Send player to jail for `faction_id`.
- `set_actor_behavior_flags(actor_id: 'int', *, no_bleedout_recovery: 'bool | None' = None, attacking_disabled: 'bool | None' = None, casting_disabled: 'bool | None' = None, allow_pc_dialogue: 'bool | None' = None) -> 'bool'` — Selectively toggle actor combat/bleedout/dialogue restriction flags.
- `set_alert(actor_id: 'int', alert: 'bool' = True) -> 'PapyrusFuture'` — Toggle `Actor.SetAlert(abAlerted)` via PapyrusBridge.
- `set_alpha(actor_id: 'int', alpha: 'float' = 1.0) -> 'bool'` — Set actor render opacity (`0.0` .. `1.0`).
- `set_crime_gold(faction_id: 'int', gold: 'int', *, violent: 'bool' = False) -> 'bool'` — Set exact non-violent or violent crime gold for `faction_id`.
- `set_default_outfit(actor_id: 'int', outfit_id: 'int', *, update_3d: 'bool' = True) -> 'bool'` — Replace an NPC's default `BGSOutfit` and optionally refresh 3D armor.
- `set_dont_move(actor_id: 'int', dont_move: 'bool' = True) -> 'bool'` — Freeze or unfreeze NPC locomotion (`kMovementBlocked` + `StopMoving`).
- `set_expression(actor_id: 'int', idx: 'int', value: 'float') -> 'bool'` — Set FaceGen facial expression override (`EXPRESSION_*`, strength `0.0` .. `1.0`).
- `set_faction_ally(faction_a_id: 'int', faction_b_id: 'int', *, self_friend: 'bool' = False, other_friend: 'bool' = False) -> 'bool'` — Set `faction_a_id` as ally/friend to `faction_b_id`.
- `set_faction_enemy(faction_a_id: 'int', faction_b_id: 'int', *, self_neutral: 'bool' = False, other_neutral: 'bool' = False) -> 'bool'` — Set `faction_a_id` as enemy/neutral to `faction_b_id`.
- `set_god_mode(enabled: 'bool' = True) -> 'bool'` — Toggle player god mode. It ends when your module is unloaded or a save is loaded.
- `set_headtrack_position(actor_id: 'int', x: 'float', y: 'float', z: 'float') -> 'bool'` — Make `actor_id`'s head look at world coordinates `(x, y, z)`.
- `set_headtrack_target(actor_id: 'int', target_ref_id: 'int' = 20, track_type: 'int' = 2) -> 'bool'` — Make `actor_id`'s head track `target_ref_id`.
- `set_lock(ref_id: 'int', locked: 'bool' = True, lock_level: 'int' = -1) -> 'bool'` — Lock or unlock a door/container reference, optionally setting lock difficulty.
- `set_look_at(actor_id: 'int', target_id: 'int' = 20, *, pathing: 'bool' = False) -> 'PapyrusFuture'` — Invoke `Actor.SetLookAt` via PapyrusBridge.
- `set_player_ai_driven(enabled: 'bool' = True) -> 'bool'` — Set whether player movement is AI-driven (`SetAIDriven`). The player gets the movement back when your module is unloaded or a save is loaded.
- `set_player_teammate(actor_id: 'int', teammate: 'bool' = True) -> 'bool'` — Toggle `kPlayerTeammate` bit on an NPC.
- `set_ref_collision(ref_id: 'int', enabled: 'bool' = True) -> 'bool'` — Enable or disable collision on `ref_id`.
- `set_ref_display_name(ref_id: 'int', name: 'str', *, force: 'bool' = True) -> 'bool'` — Override the live display name of a specific world reference instance.
- `set_ref_owner(ref_id: 'int', owner_form_id: 'int' = 0) -> 'bool'` — Set ownership (`TESNPC` or `TESFaction`, or `0` to clear) on `ref_id`.
- `set_relationship_rank(actor_id: 'int', target_id: 'int', rank: 'int') -> 'PapyrusFuture'` — Set Papyrus relationship rank (`-4` .. `+4`) between `actor_id` and `target_id`.
- `set_run_once_package(actor_id: 'int', package_id: 'int') -> 'bool'` — Assign a one-shot AI `TESPackage` natively via `AIProcess::SetRunOncePackage`.
- `steal_alarm(actor_id: 'int', thief_id: 'int', item_id: 'int', *, num: 'int' = 1, total: 'int' = 1, owner_id: 'int' = 0, allow_warning: 'bool' = True) -> 'bool'` — Report a theft the way the game does when somebody is caught.
- `stop_alarm_on_actor(actor_id: 'int') -> 'bool'` — Stop active alarm interrupt package and clear action headtracking on `actor_id`.
- `stop_current_idle(actor_id: 'int', *, force: 'bool' = True) -> 'bool'` — Interrupt the current AI idle animation on `actor_id`.
- `stop_moving(actor_id: 'int', delta: 'float' = 0.0) -> 'bool'` — Halt current NPC locomotion without locking future movement.
- `trespass_alarm(actor_id: 'int', trespasser_id: 'int', *, ownership_id: 'int' = 0, crime: 'int' = -1) -> 'bool'` — Report that `trespasser_id` is where they must not be, next to `actor_id`.
- `unlock_word(actor_id: 'int', word_id: 'int') -> 'bool'` — Unlock a `TESWordOfPower` on `actor_id`.

## `spf.animation`

- **class `AnimStep`** — One step of `play_sequence`.
- **class `SequenceResult`** — Outcome of `play_sequence`.
- `on_animation_command(name: 'str', *, priority: 'int' = 0, owner: 'str | None' = None, throttle_sec: 'float' = 0.0) -> 'Callable[[EventHandler], EventHandler]'` — Call a handler for the annotation `<event>.@SPF|<name>|arg|arg` in any actor's animation.
- `on_animation_event(event_names: 'str | Iterable[str]', *, actor_id: 'int | None' = None, priority: 'int' = 0, owner: 'str | None' = None, throttle_sec: 'float' = 0.0) -> 'Callable[[EventHandler], EventHandler]'` — Call a handler when an animation reaches an event, e.g. `weaponSwing` or `FootLeft`.
- `play_animation(actor_id: 'int', animation: 'str | int', target_id: 'int' = 0) -> 'bool | None'` — Play an animation event (`str`) or an idle form (FormID) and tell if the actor took it.
- `play_any_animation(actor_id: 'int', *animations: 'str | int', target_id: 'int' = 0) -> 'str | int | None'` — Play the first of several animations the actor takes; return that one, or None.
- **class `ModAnimation`** — An animation a mod adds under a name of its own, for `play_animation`.
- `list_mod_animations(search: 'str' = '', *, actors: 'str' = 'character') -> 'list[ModAnimation]'` — List the animations installed mods add under names of their own (Nemesis, Pandora, FNIS).
- `play_sequence(actor_id: 'int', steps: 'Sequence[AnimStep]', *, finish: 'str' = 'IdleStop', recover: 'str' = 'IdleForceDefaultState') -> 'SequenceResult'` — Play animations one after another on an actor; await it inside an async task.
- `stop_animation(actor_id: 'int') -> 'bool'` — End the lasting animation of an actor, whatever its kind; True if the actor obeyed.
- `wait_for_animation_event(actor_id: 'int', event_name: 'str', timeout: 'float | None' = 5.0) -> 'Awaitable[EventContext | None]'` — Suspend an async task until the actor's animation reaches an event; `None` on timeout.

## `spf.api`

- `add_damage_rule(rule_id: 'str', *, target_form_id: 'int' = 0, attacker_form_id: 'int' = 0, target_player_only: 'bool' = False, attacker_player_only: 'bool' = False, multiplier: 'float' = 1.0, flat_delta: 'float' = 0.0, cancel: 'bool' = False, duration_ms: 'int' = 0, session_bound: 'bool' = True, owner: 'str | None' = None) -> 'None'`
- `add_item(actor_id: 'int', item_id: 'int', count: 'int', silent: 'bool' = True) -> 'bool'`
- `add_keyword_to_form(form_id: 'int', keyword: 'str | int') -> 'bool'`
- `add_spell(actor_id: 'int', spell_id: 'int') -> 'bool'`
- `call_papyrus_chunked(script_name: 'str', func_name: 'str', items: 'Sequence[Any]', *, element_type: 'str | None' = None, form_id: 'int' = 0, vm_handle: 'int' = 0, chunk_size: 'int' = 128, extra_args: 'tuple[Any, ...]' = ()) -> 'list[Any]'` — Bypass Skyrim's 128-element Papyrus array cap by dispatching chunked calls sequentially.
- `call_papyrus_handle_method(vm_handle: 'int', script_name: 'str', func_name: 'str', *args: 'Any') -> 'PapyrusFuture'` — Invoke a Papyrus method directly on a VMHandle (`ActiveMagicEffect` / `ReferenceAlias`).
- `call_papyrus_method(form_id: 'int', script_name: 'str', func_name: 'str', *args: 'Any') -> 'PapyrusFuture'` — Invoke an instance Papyrus method attached to `form_id` and return a PapyrusFuture.
- `call_papyrus_static(script_name: 'str', func_name: 'str', *args: 'Any') -> 'PapyrusFuture'` — Invoke a static Papyrus function with typed args and return an async PapyrusFuture.
- `cast_spell(caster_id: 'int', spell_id: 'int', target_id: 'int' = 0, effectiveness: 'float' = 1.0, magnitude_override: 'float' = 0.0) -> 'bool'`
- `clear_damage_rules() -> 'None'`
- `clone_form(template_form_id: 'int', editor_id: 'str' = '') -> 'FormSnapshot | None'` — Clone `template_form_id` in memory at runtime (`0xFFxxxxxx` dynamic form).
- `damage_actor_value(form_id: 'int', av_name: 'str', amount: 'float') -> 'bool'`
- `delete_reference(ref_id: 'int') -> 'bool'`
- `dispatch_papyrus_static(script_name: 'str', func_name: 'str') -> 'bool'`
- `dispel_spell(actor_id: 'int', spell_id: 'int', caster_id: 'int' = 0) -> 'bool'`
- `edit_armor(armor_id: 'int', armor_rating: 'float') -> 'bool'`
- `edit_spell(spell_id: 'int', *, cost_override: 'int | None' = None, charge_time: 'float | None' = None, cast_duration: 'float | None' = None, range_val: 'float | None' = None) -> 'bool'`
- `edit_weapon(weapon_id: 'int', *, damage: 'int | None' = None, speed: 'float | None' = None, reach: 'float | None' = None, stagger: 'float | None' = None, crit_damage: 'int | None' = None) -> 'bool'`
- `emit_event(name: 'str', payload: 'dict[str, Any] | None' = None, *, source: 'str' = 'python') -> 'None'`
- `equip_item(actor_id: 'int', item_id: 'int', count: 'int' = 1, *, force: 'bool' = False, silent: 'bool' = False) -> 'bool'`
- `equip_shout(actor_id: 'int', shout_id: 'int') -> 'bool'`
- `equip_spell(actor_id: 'int', spell_id: 'int', equip_slot_id: 'int' = 0) -> 'bool'`
- `evaluate_package(actor_id: 'int', *, immediate: 'bool' = False, reset_ai: 'bool' = False) -> 'bool'`
- `force_ref_into_alias(quest_id: 'int', alias: 'int | str', ref_id: 'int') -> 'bool'`
- `force_weather(weather_id: 'int', *, override: 'bool' = True) -> 'bool'`
- `generate_papyrus_bridge_script(script_name: 'str', *, extends: 'str' = 'Quest', event_prefix: 'str' = 'spf', events: 'Sequence[str] | None' = None) -> 'str'` — Generate a ready-to-compile CK `.psc` bridge script forwarding events to `SPF_Bridge`.
- `get_actor(form_id: 'int' = 20) -> 'ActorSnapshot | None'`
- `get_actor_extended(form_id: 'int' = 20) -> 'ActorExtendedSnapshot | None'`
- `get_actor_value(form_id: 'int', av_name: 'str') -> 'ActorValueSnapshot | None'`
- `get_config() -> 'dict[str, Any]'`
- `get_form_journal() -> 'dict[str, Any]'` — Persisted form edits/clones of the current save: ``{"ops", "clones", "originals"}``.
- `get_camera() -> 'CameraSnapshot | None'` — Return the player camera position and view direction (world space), or None.
- `get_projectiles(shooter_id: 'int' = 0, max_results: 'int' = 16) -> 'list[ProjectileSnapshot]'` — Projectiles in flight (arrows, spell missiles...), optionally only one shooter's.
- `get_crosshair_ref() -> 'NearbyRefSnapshot | None'` — Return the reference or actor currently targeted by the player crosshair, or None.
- `get_detection_level(observer_id: 'int', target_id: 'int') -> 'int | None'`
- `get_dialogue_speaker() -> 'NearbyRefSnapshot | None'` — Return the NPC reference currently conversing with the player, or None.
- `get_faction_rank(actor_id: 'int', faction_id: 'int') -> 'int | None'`
- `get_form_details(form_id: 'int') -> 'FormDetailsSnapshot | None'` — Return extended metadata, keywords, weapon/armor/spell stats for `form_id`.
- `get_game_language() -> 'str'` — Language the game runs in, as in its INI and in lower case: "english", "russian"...
- `get_global_value(global_id: 'int') -> 'float | None'`
- `get_graph_var_bool(actor_id: 'int', var_name: 'str') -> 'bool | None'`
- `get_graph_var_float(actor_id: 'int', var_name: 'str') -> 'float | None'`
- `get_graph_var_int(actor_id: 'int', var_name: 'str') -> 'int | None'`
- `get_inventory(form_id: 'int' = 20, limit: 'int' = 256) -> 'list[InventoryItem] | None'`
- `get_papyrus_property(script_name: 'str', prop_name: 'str', *, form_id: 'int' = 0, vm_handle: 'int' = 0, default: 'Any' = None) -> 'Any'` — Synchronously read a property value from a bound Papyrus script instance.
- `get_paths() -> 'dict[str, str]'`
- `get_perf_snapshot() -> 'PerfSnapshot'`
- `get_player() -> 'ActorSnapshot | None'`
- `get_quest(quest_id: 'int') -> 'QuestSnapshot | None'`
- `get_quest_alias_ref(quest_id: 'int', alias: 'int | str') -> 'NearbyRefSnapshot | None'`
- `get_recent_diagnostics(limit: 'int' = 64) -> 'list[DiagnosticEntry]'`
- `get_references_in_range(origin_id: 'int' = 20, radius: 'float' = 1024.0, max_results: 'int' = 64, *, actors_only: 'bool' = False, base_form_types: 'Iterable[int] | None' = None, include_disabled: 'bool' = False) -> 'list[NearbyRefSnapshot] | None'` — Nearest refs within `radius` (at most 256). `base_form_types` keeps only refs whose base object has one of these types (46 ALCH, 32 MISC...); it filters before the cap, so use it in busy cells instead of filtering a big list in Python. Disabled refs (invisible: picked up items, quest NPCs whose quest has not started) are skipped unless `include_disabled`.
- `get_session_info() -> 'dict[str, Any]'`
- `get_world() -> 'WorldSnapshot | None'`
- `has_keyword(actor_id: 'int', keyword_editor_id: 'str') -> 'bool | None'`
- `has_perk(actor_id: 'int', perk_id: 'int') -> 'bool | None'`
- `has_spell(actor_id: 'int', spell_id: 'int') -> 'bool | None'`
- `is_game_paused() -> 'bool'`
- `is_in_dialogue_with_player(actor_id: 'int' = 0) -> 'bool | None'`
- `is_quest_stage_done(quest_id: 'int', stage: 'int') -> 'bool | None'`
- `list_damage_rules() -> 'list[DamageRule]'`
- `list_registered_hotkeys() -> 'list[HotkeyBindingInfo]'` — Return all currently registered Python hotkey bindings and their owners.
- `log_debug(message: 'str') -> 'None'`
- `log_error(message: 'str') -> 'None'`
- `log_info(message: 'str') -> 'None'`
- `log_warn(message: 'str') -> 'None'`
- `lookup_form(form_id: 'int') -> 'FormSnapshot | None'`
- `lookup_form_by_editor_id(editor_id: 'str') -> 'FormSnapshot | None'`
- `lookup_form_by_mod_and_id(plugin_name: 'str', local_form_id: 'int') -> 'FormSnapshot | None'`
- `mod_actor_value(form_id: 'int', av_name: 'str', amount: 'float') -> 'bool'`
- `move_to(ref_id: 'int', target_ref_id: 'int', offset_x: 'float' = 0.0, offset_y: 'float' = 0.0, offset_z: 'float' = 0.0) -> 'bool'`
- `papyrus_array(element_type: 'str', values: 'list[Any] | tuple[Any, ...]') -> 'dict[str, Any]'` — Wrap an explicit typed array (`Int`, `Float`, `String`, `Bool`, `Form`, `Actor`, ...).
- `papyrus_form(form_id: 'int') -> 'dict[str, int]'` — Wrap a Skyrim FormID as a typed Form reference for Papyrus calls and arrays.
- `papyrus_handle(vm_handle: 'int', class_name: 'str' = 'Form') -> 'dict[str, Any]'` — Wrap a Papyrus VMHandle (`ActiveMagicEffect`, `ReferenceAlias`, ...) as a script arg.
- `papyrus_mailbox_read_json(channel: 'str', *, clear: 'bool' = False, default: 'Any' = None) -> 'Any'` — Read and reassemble a chunked JSON payload pushed from Papyrus `SPF_Bridge.PushChunk`.
- `papyrus_mailbox_write_json(channel: 'str', value: 'Any', *, chunk_size: 'int' = 16000) -> 'int'` — Write arbitrarily large JSON payloads to the C++ chunk mailbox for `SPF_Bridge`.
- `papyrus_split_chunks(items: 'Sequence[Any]', *, chunk_size: 'int' = 128) -> 'list[list[Any]]'` — Split a sequence into slices. The default 128 matches arrays a Papyrus script can create itself (``new Int[128]``); natives accept up to ``PAPYRUS_MAX_ARRAY`` (32767) elements.
- `place_at_me(base_form_id: 'int', *, anchor_id: 'int' = 20, force_persist: 'bool' = False, initially_disabled: 'bool' = False) -> 'NearbyRefSnapshot | None'` — Spawn `base_form_id` at `anchor_id` synchronously and return the created reference.
- `print_console(text: 'str') -> 'bool'`
- `release_weather_override() -> 'bool'`
- `remove_damage_rule(rule_id: 'str') -> 'bool'`
- `remove_from_faction(actor_id: 'int', faction_id: 'int') -> 'bool'`
- `remove_item(actor_id: 'int', item_id: 'int', count: 'int', silent: 'bool' = True) -> 'bool'`
- `remove_keyword_from_form(form_id: 'int', keyword: 'str | int') -> 'bool'`
- `remove_spell(actor_id: 'int', spell_id: 'int') -> 'bool'`
- `request_reload_all() -> 'None'`
- `reset_quest(quest_id: 'int') -> 'bool'`
- `resolve_stable_key(stable_key: 'str') -> 'FormSnapshot | None'`
- `restore_actor_value(form_id: 'int', av_name: 'str', amount: 'float') -> 'bool'`
- `send_animation_event(actor_id: 'int', event_name: 'str') -> 'bool'`
- `send_mod_event(event_name: 'str', str_arg: 'str' = '', num_arg: 'float' = 0.0, sender_form_id: 'int' = 0) -> 'bool'` — Broadcast an SKSE ModCallbackEvent (`SendModEvent`) for Papyrus mods and plugins.
- `set_activation_blocked(ref_id: 'int', blocked: 'bool' = True) -> 'bool'`
- `set_angle(ref_id: 'int', x: 'float', y: 'float', z: 'float') -> 'bool'`
- `set_disabled(ref_id: 'int', disabled: 'bool' = True) -> 'bool'`
- `set_essential(actor_or_npc_id: 'int', essential: 'bool' = True) -> 'bool'`
- `set_faction_rank(actor_id: 'int', faction_id: 'int', rank: 'int' = 0) -> 'bool'`
- `set_form_name(form_id: 'int', name: 'str') -> 'bool'`
- `set_form_value(form_id: 'int', value: 'int') -> 'bool'`
- `set_form_weight(form_id: 'int', weight: 'float') -> 'bool'`
- `set_game_hour(hour: 'float') -> 'bool'`
- `set_global_value(global_id: 'int', value: 'float') -> 'bool'`
- `set_graph_var_bool(actor_id: 'int', var_name: 'str', value: 'bool') -> 'bool'`
- `set_graph_var_float(actor_id: 'int', var_name: 'str', value: 'float') -> 'bool'`
- `set_graph_var_int(actor_id: 'int', var_name: 'str', value: 'int') -> 'bool'`
- `set_papyrus_property(script_name: 'str', prop_name: 'str', value: 'Any', *, form_id: 'int' = 0, vm_handle: 'int' = 0) -> 'bool'` — Set a property value on a bound Papyrus script instance on the GameThread.
- `set_position(ref_id: 'int', x: 'float', y: 'float', z: 'float') -> 'bool'`
- `set_protected(actor_or_npc_id: 'int', protected: 'bool' = True) -> 'bool'`
- `set_quest_objective_completed(quest_id: 'int', objective: 'int', completed: 'bool' = True) -> 'PapyrusFuture'`
- `set_quest_objective_displayed(quest_id: 'int', objective: 'int', displayed: 'bool' = True, force: 'bool' = False) -> 'PapyrusFuture'`
- `set_quest_objective_failed(quest_id: 'int', objective: 'int', failed: 'bool' = True) -> 'PapyrusFuture'`
- `set_quest_stage(quest_id: 'int', stage: 'int') -> 'PapyrusFuture'` — Advance `quest_id` to `stage` via Papyrus `Quest.SetStage` (runs CK fragments).
- `set_scale(ref_id: 'int', scale: 'float') -> 'bool'`
- `set_time_scale(scale: 'float') -> 'bool'`
- `show_notification(text: 'str') -> 'bool'`
- `start_combat(actor_id: 'int', target_id: 'int') -> 'bool'`
- `start_quest(quest_id: 'int') -> 'bool'`
- `stop_combat(actor_id: 'int') -> 'bool'`
- `stop_quest(quest_id: 'int') -> 'bool'`
- `stop_translation(ref_id: 'int') -> 'PapyrusFuture'` — Stop any running `TranslateTo` interpolation on `ref_id`.
- `translate_to(ref_id: 'int', x: 'float', y: 'float', z: 'float', angle_x: 'float' = 0.0, angle_y: 'float' = 0.0, angle_z: 'float' = 0.0, speed: 'float' = 250.0, max_rot_speed: 'float' = 0.0) -> 'PapyrusFuture'` — Smoothly move `ref_id` to world coordinates via `ObjectReference.TranslateTo`.
- `unequip_item(actor_id: 'int', item_id: 'int', count: 'int' = 1, *, force: 'bool' = False, silent: 'bool' = False) -> 'bool'`

## `spf.batch`

- **class `Batch`** — Collect reads, then execute them in a single game-thread task.
  - `add(self, op: 'str', *args: 'Any', **kwargs: 'Any') -> 'BatchResult[Any]'`
  - `run(self) -> 'list[Any]'`
- **class `BatchResult`** — Placeholder filled when the batch runs. Read ``.value`` after :meth:`Batch.run`.
- `read_many(ops: 'Iterable[Sequence[Any]]') -> 'list[Any]'` — Functional form: ``read_many([("get_actor", 0x14), ("get_distance", ref)])``.

## `spf.behaviors`

- **class `BehaviorManager`** — Matches live Skyrim events to FormBehavior classes with minimal IPC and owner cleanup.
  - `clear_all(self) -> 'None'`
  - `clear_instance_cache(self) -> 'None'`
  - `clear_owner(self, owner: 'str') -> 'int'`
  - `invalidate_form(self, form_id: 'int') -> 'None'` — Forget cached metadata (keywords/type) of a form after it was edited.
  - `register(self, behavior_cls: 'type[FormBehavior]', *, behavior_id: 'str | None' = None, form_ids: 'Sequence[int] | None' = None, stable_keys: 'Sequence[str] | None' = None, editor_ids: 'Sequence[str] | None' = None, keywords: 'Sequence[str] | None' = None, form_types: 'Sequence[int] | None' = None, predicate: 'Callable[[int, EventContext], bool] | None' = None, tick_interval: 'float | None' = None, pause_in_menus: 'bool' = True, owner: 'str | None' = None) -> 'int'`
  - `registration_count(self) -> 'int'`
- **class `BehaviorState`** — Save-bound per-instance state container backed by `ScopedStorage` via stable_key.
  - `clear(self) -> 'None'`
  - `delete(self, key: 'str') -> 'bool'`
  - `get(self, key: 'str', default: 'Any' = None) -> 'Any'`
  - `set(self, key: 'str', value: 'Any') -> 'Any'`
  - `to_dict(self) -> 'dict[str, Any]'`
  - `update(self, mapping: 'dict[str, Any]') -> 'None'`
- **class `FormBehavior`** — Base class for Python scripts virtually attached to Skyrim Forms without CK ESP edits.
  - `on_activate(self, activator_id: 'int', event: 'EventContext') -> 'Any'`
  - `on_attach(self) -> 'Any'`
  - `on_cell_attach(self, attached: 'bool', event: 'EventContext') -> 'Any'`
  - `on_combat_state(self, target_id: 'int', state: 'str', event: 'EventContext') -> 'Any'`
  - `on_crosshair_focus(self, focused: 'bool', event: 'EventContext') -> 'Any'`
  - `on_death(self, killer_id: 'int', event: 'EventContext') -> 'Any'`
  - `on_equip(self, actor_id: 'int', equipped: 'bool', event: 'EventContext') -> 'Any'`
  - `on_hit(self, cause_id: 'int', source_id: 'int', event: 'EventContext') -> 'Any'`
  - `on_lock_changed(self, event: 'EventContext') -> 'Any'`
  - `on_magic_effect(self, caster_id: 'int', effect_id: 'int', event: 'EventContext') -> 'Any'`
  - `on_object_loaded(self, loaded: 'bool', event: 'EventContext') -> 'Any'`
  - `on_tick(self) -> 'Any'`
- `behavior_manager` — экземпляр `BehaviorManager` (глобальный синглтон)
- `bind_behavior(*, behavior_id: 'str | None' = None, form_ids: 'Sequence[int] | None' = None, stable_keys: 'Sequence[str] | None' = None, editor_ids: 'Sequence[str] | None' = None, keywords: 'Sequence[str] | None' = None, form_types: 'Sequence[int] | None' = None, predicate: 'Callable[[int, EventContext], bool] | None' = None, tick_interval: 'float | None' = None, pause_in_menus: 'bool' = True, owner: 'str | None' = None) -> 'Callable[[type[B]], type[B]]'` — Decorator virtually attaching a `FormBehavior` subclass to matching Skyrim forms.

## `spf.body`

- `reach_for(actor_id: 'int', point: 'Sequence[float] | Vec3', at_moment: 'Callable[[], Any] | None' = None, *, hand: 'str' = '') -> 'bool'` — Stretch out an arm to a point in the world, seated or standing, over any animation.

## `spf.body_drag`

- **class `BodyDrag`** — How the dragging goes. `ended` is "" or why it is over: "released", "actor", "body" (dead, gone or not loaded) or "far". `gap`: units between the limb and the place it should be at. `freed`: how often the body was caught and went through an obstacle; `passing`: it does now.
- `drag_body(npc: 'int | BorrowedNpc', body_id: 'int', place: 'int | Sequence[float] | Vec3', *, limb: 'str' = '', arm: 'bool' = True, radius: 'float' = 90.0, timeout: 'float' = 90.0) -> 'str'` — Let an NPC walk to a dead body, take it and drag it to a place. Returns how it ended:
- `get_body_drag(actor_id: 'int') -> 'BodyDrag | None'` — The dragging of this NPC, also the last one that is over; None when there was none.
- `start_body_drag(actor_id: 'int', body_id: 'int', limb: 'str' = '', *, arm: 'bool' = True) -> 'bool'` — Take a dead body by the nearer foot, which looks most natural, or by a "hand": it follows wherever the NPC walks, until `stop_body_drag`. The NPC must stand beside it. Persons only, for both. `arm`: the NPC holds the limb with the right hand; without it the arm just swings.
- `stop_body_drag(actor_id: 'int') -> 'None'` — Let go of the body: it stays where it is.

## `spf.catalog`

- **class `PlaceableObject`** — A form that can stand in the world. `low` and `high` are its corners around the origin.
- `find_objects(words: 'str' = '', *, kind: 'str' = '', max_size: 'float' = 0.0, like: 'int' = 0, near: 'int' = 20, limit: 'int' = 10) -> 'list[PlaceableObject]'` — Things to build with, the best first; what already stands around `near` goes before.
- `get_object(form_id: 'int') -> 'PlaceableObject | None'` — One of them by the FormID of its base form, or None. Its model is loaded to measure it.

## `spf.events`

- **class `EventBus`** — In-process pub/sub event bus with filters, throttling, profiling, and owner cleanup.
  - `active_event_names(self) -> 'list[str]'`
  - `clear_all(self) -> 'None'`
  - `clear_owner(self, owner: 'str') -> 'int'`
  - `dispatch(self, event: 'EventContext', *, now: 'float | None' = None) -> 'int'`
  - `handler_stats(self) -> 'list[dict[str, Any]]'`
  - `recent_events(self, limit: 'int' = 64) -> 'list[EventContext]'`
  - `subscribe(self, event_name: 'str', callback: 'EventHandler', *, priority: 'int' = 0, once: 'bool' = False, owner: 'str | None' = None, predicate: 'EventPredicate | None' = None, throttle_sec: 'float' = 0.0) -> 'int'`
  - `subscriber_count(self, event_name: 'str | None' = None) -> 'int'`
  - `unsubscribe(self, callback_or_id: 'EventHandler | int') -> 'int'`
- `bus` — экземпляр `EventBus` (глобальный синглтон)
- `off(callback_or_id: 'EventHandler | int') -> 'int'` — Unregister a handler callback or subscription ID from the global EventBus. The key of an `on_hotkey` handler goes back to the game.
- `on(event_name: 'str', *, priority: 'int' = 0, once: 'bool' = False, owner: 'str | None' = None, predicate: 'EventPredicate | None' = None, throttle_sec: 'float' = 0.0) -> 'Callable[[EventHandler], EventHandler]'` — Decorator registering a handler function on the global SPF EventBus.
- `on_hotkey(key: 'str | int', *, shift: 'bool' = False, ctrl: 'bool' = False, alt: 'bool' = False, throttle_sec: 'float' = 0.25, priority: 'int' = 0, owner: 'str | None' = None) -> 'Callable[[EventHandler], EventHandler]'` — Register and subscribe to a global Skyrim DirectInput hotkey combo.
- `on_mod_event(event_name: 'str', *, priority: 'int' = 0, once: 'bool' = False, owner: 'str | None' = None, throttle_sec: 'float' = 0.0) -> 'Callable[[EventHandler], EventHandler]'` — Subscribe to an SKSE ModCallbackEvent matching `event_name` (case-insensitive).
- `resolve_key_vk(key: 'str | int') -> 'int'` — Resolve a key name (e.g. 'F6', 'K') or Win32 virtual-key code to VK int.

## `spf.exports`

- `papyrus_callable(name: 'str | None' = None) -> 'Callable[[Callable[..., Any]], Callable[..., Any]]'` — Register a function callable from Papyrus via ``SPF_Bridge.CallPython*``.

## `spf.extenders`

- `ask_text(text: 'str' = '') -> 'str | None'` — Let the player type a line; `text` stands there already. None for Esc or an empty line.
- `choose(options: 'Sequence[str]') -> 'int | None'` — Pick from a scrolling list. Returns the number from 0, or None for Esc.
- `conditions_met(form_id: 'int', subject_id: 'int', target_id: 'int') -> 'bool | None'` — Do the conditions of a spell, potion, enchantment or magic effect hold for these two now?
- `launch_arrow(actor_id: 'int', ammo_id: 'int', weapon_id: 'int', target_id: 'int' = 0, *, node: 'str' = '') -> 'bool'` — Let an arrow fly from an actor at once, without a bow in hand and without the gesture.
- `launch_spell(actor_id: 'int', spell_id: 'int', source: 'int' = 2) -> 'bool'` — Let the projectile of a spell fly. `source`: 0 left hand, 1 right hand, 2 neither.
- `set_can_be_detected(actor_id: 'int', can: 'bool' = True) -> 'bool'` — Whether others notice this actor, the player too. Off: nobody does, whatever they do.
- `set_can_detect(actor_id: 'int', can: 'bool' = True) -> 'bool'` — Whether an NPC notices anybody at all. Off: they are blind and deaf until it is on again.

## `spf.facts`

- **class `Relation`** — A bond between two people. `base_form_id` is the base form of the other one.
- **class `Vendor`** — What a merchant trades with: the chest with the goods and the hours of the shop.
  - `is_open(self, hour: 'float') -> 'bool'`
- `get_combat_allies(actor_id: 'int') -> 'list[int]'` — Those who fight on the side of this actor now. Empty outside of a fight.
- `get_game_setting(name: 'str') -> 'bool | float | str | None'` — A setting of the game (GMST), like "fJumpHeightMin". `None` when there is none.
- `get_ground_height(x: 'float', y: 'float', z: 'float' = 0.0) -> 'float | None'` — Height of the land outdoors at a point, or `None` indoors and where nothing is loaded.
- `get_ini_setting(name: 'str') -> 'bool | float | str | None'` — A setting of Skyrim.ini or SkyrimPrefs.ini with its section: "sLanguage:General".
- `get_relations(actor_id: 'int') -> 'list[Relation] | None'` — Family, friends and foes of an NPC as the plugins have them. `None`: no answer.
- `get_vendor(actor_id: 'int') -> 'Vendor | None'` — The shop of an NPC, or `None` when they do not trade.
- `list_vendors() -> 'list[Vendor]'` — All shops of the game, loaded or not. Read it once: it goes through every faction.
- `vendor_takes(faction_form_id: 'int', item_id: 'int') -> 'bool'` — Whether a merchant of this faction trades in such things: a smith does not take potions.
- `load_game(name: 'str') -> 'bool'` — Load a save by name, without ".ess". Works in the game, not in the main menu.
- `run_console(command: 'str', target_id: 'int' = 0) -> 'bool'` — Run a command of the console, for `target_id` if given. True means it was given to the game, which does not tell whether it understood.
- `save_game(name: 'str') -> 'bool'` — Write a save with this name.
- `set_game_setting(name: 'str', value: 'bool | float') -> 'bool'` — Change a number or a switch of the game, for everybody and in every save. The old value comes back when your module is unloaded.

## `spf.insight`

- **class `Lamp`** — A placed light. `is_on`: it shines now. `shadow`: "omni", "hemisphere", "spot" or "".
- **class `Links`** — Everything a reference is tied to, 64 of a sort at most.
- **class `NavmeshFacts`** — The navmesh around a point. `doors`, `waters` and `ledges` are middles of triangles, `covers` edges to hide behind. `unlinked_edges` lead to meshes that are not loaded, usually at the rim of the loaded area; in the middle of it they are a fault.
- **class `Origin`** — Which plugins make a thing what it is: the first one places it, the last one wins.
- **class `SoundSource`** — A thing with a sound of its own: a fire, a waterfall, a sound marker.
- **class `Thing`** — A form or a reference, with the plugin it comes from.
- **class `Tie`** — The other end of a link. `keyword` of a linked reference, `delay` of an activation.
- **class `View`** — What an actor has of another one: see `get_view`.
- `describe_navmesh(center: 'Place' = 20, radius: 'float' = 1000.0) -> 'NavmeshFacts | None'` — What is special in the navmesh around a reference or a point: doors, cover, water, ledges.
- `describe_way(start: 'Place', goal: 'Place') -> 'str'` — In words: whether one can walk from one place to another, and if not, where the way ends.
- `find_watchers(target_id: 'int' = 20, radius: 'float' = 2500.0, *, limit: 'int' = 12) -> 'list[View] | None'` — `get_view` of everybody alive around an actor, those who notice it first.
- `get_lights(center: 'Place' = 20, radius: 'float' = 1500.0) -> 'list[Lamp] | None'` — Placed lights of the loaded area around a reference or a point, nearest first.
- `get_links(ref_id: 'int') -> 'Links | None'` — What a reference depends on and what depends on it: enable parent, linked references, activate parents, the other side of a door, scripts, aliases of quests. None: no such reference.
- `get_origin(form_id: 'int') -> 'Origin | None'` — Which plugin a reference or a form comes from, which ones change it and which one wins.
- `get_sound_sources(center: 'Place' = 20, radius: 'float' = 1500.0) -> 'list[SoundSource] | None'` — Things of the loaded area that have a sound of their own, nearest first.
- `get_view(observer_id: 'int', target_id: 'int' = 20) -> 'View | None'` — What an actor sees and notices of another one, and what is in the way.

## `spf.items`

- `drop_item(item_id: 'int', count: 'int' = 1, actor_id: 'int' = 20) -> 'int'` — Drop items on the ground, as from the menu of the bag. Returns the FormID of what lies there.
- `move_item(from_id: 'int', to_id: 'int', item_id: 'int', count: 'int' = 1) -> 'int'` — Move items between people, bodies and chests. Returns how many went.

## `spf.mechanics`

- **class `Mechanic`** — Base class for modular Skyrim mechanics with scoped events, timers, and storage.
  - `activate(self) -> 'None'`
  - `after(self, delay_seconds: 'float', callback: 'TimerCallback', *, pause_in_menus: 'bool' = True) -> 'int'`
  - `clear_cooldown(self, key: 'str') -> 'None'`
  - `cooldown(self, key: 'str', duration_seconds: 'float', *, now: 'float | None' = None) -> 'bool'` — Return True and start cooldown if ready; False if still cooling down.
  - `deactivate(self) -> 'None'`
  - `every(self, interval_seconds: 'float', callback: 'TimerCallback', *, pause_in_menus: 'bool' = True) -> 'int'`
  - `on(self, event_name: 'str', handler: 'EventHandler', *, priority: 'int' = 0) -> 'int'`
  - `on_disable(self) -> 'None'` — Override to clean up custom resources when disabled or reloaded.
  - `on_enable(self) -> 'None'` — Override to subscribe to events or initialize mechanic state.
  - `on_tick(self) -> 'None'` — Override to run periodic logic when `tick_interval` is set.
- **class `MechanicRegistry`** — Tracks registered Mechanic instances keyed by owning SPF module.
  - `deactivate_all(self) -> 'None'`
  - `deactivate_owner(self, owner: 'str') -> 'int'`
  - `get(self, mechanic_id: 'str') -> 'Mechanic | None'`
  - `list_mechanics(self) -> 'list[dict[str, Any]]'`
  - `register(self, mechanic: 'Mechanic', *, auto_activate: 'bool' = True) -> 'Mechanic'`
- **class `StackCounter`** — Bounded stack counter with optional monotonic decay duration.
  - `add(self, amount: 'int' = 1, *, now: 'float | None' = None) -> 'int'`
  - `clear(self) -> 'None'`
  - `consume(self, amount: 'int' = 1, *, now: 'float | None' = None) -> 'bool'`
  - `count(self, *, now: 'float | None' = None) -> 'int'`
- **class `StateMachine`** — Deterministic finite state machine for multi-phase gameplay mechanics.
  - `add_transition(self, event: 'str', source: 'str', target: 'str', *, guard: 'Callable[[Any], bool] | None' = None, action: 'Callable[[Any], None] | None' = None) -> 'None'`
  - `can_trigger(self, event: 'str', payload: 'Any' = None) -> 'bool'`
  - `trigger(self, event: 'str', payload: 'Any' = None) -> 'bool'`
- `mechanic(mechanic_id: 'str | None' = None) -> 'Callable[[type[Mechanic]], type[Mechanic]]'` — Class decorator to instantiate and register a Mechanic subclass immediately.
- `register_mechanic(mechanic: 'Mechanic', *, auto_activate: 'bool' = True) -> 'Mechanic'` — Register and optionally activate a Mechanic instance under the current module owner.
- `registry` — экземпляр `MechanicRegistry` (глобальный синглтон)

## `spf.module_texts`

- `tr(text: 'str', owner: 'str | None' = None) -> 'str'` — The text in the player's language, from `lang/<code>.json` of the calling script.

## `spf.narrator`

- **class `Voice`** — A voice of Windows, or of a program that the player has added (its id begins "program:").
- `narrate(text: 'str', who: 'str' = '', *, voice: 'str | bool' = True, volume: 'float' = 1.0, rate: 'int' = 0, sound: 'str | PathLike[str] | None' = None, seconds: 'float' = 0.0, quiet: 'bool' = False, color: 'str' = '#D9A441', wait: 'bool' = True) -> 'bool'` — Say a line in the name of `who`, who need not be in the world: aloud and as a subtitle.
- `quiet_npcs(seconds: 'float' = 60.0) -> 'bool'` — Take the voices and the subtitles of all NPCs away for a while; 0 gives them back.
- `stop_narration() -> 'None'` — End the line that is being said.
- `voices() -> 'list[Voice]'` — The voices of this computer. More of them: Windows settings, Time and language, Speech.

## `spf.npc_control`

- **class `NpcAiState`** — What an NPC's AI is doing now, and which controls SPF holds on it.
  - `from_dict(data: 'dict[str, Any]') -> 'NpcAiState'`
- `block_combat(actor_id: 'int', seconds: 'float' = 10.0, *, stop_current: 'bool' = True) -> 'bool'` — Refuse every combat start of an NPC for `seconds`; by default also end its current fight.
- `deny_combat_actions(actor_id: 'int', *actions: 'str') -> 'bool'` — Forbid combat actions: melee, ranged, spell, shout, block, potion, flight.
- `follow_with_offset(actor_id: 'int', target_id: 'int', x: 'float' = 0.0, y: 'float' = -150.0, z: 'float' = 0.0, *, catch_up_radius: 'float' = 20.0, follow_radius: 'float' = 5.0) -> 'bool'` — Keep a loaded NPC at an offset from a target (Papyrus `KeepOffsetFromActor`).
- `follow_actor(actor_id: 'int', target_id: 'int', min_distance: 'float' = 128.0, max_distance: 'float' = 256.0) -> 'bool'` — Make an NPC follow an actor the way followers do, until released (`"package"`).
- `force_sneak(actor_id: 'int') -> 'bool'` — Make an NPC sneak, in and out of combat, until released (`"sneak"`).
- `travel_to(actor_id: 'int', destination: 'int | Vec3 | Sequence[float]', radius: 'float' = 96.0, speed: 'int' = 0, *, stay: 'bool' = False, stop_on_combat: 'bool' = True, timeout: 'float' = 0.0) -> 'bool'` — Send an NPC to a reference, a cell or a point `(x, y, z)`; ends with `npc_travel_end`.
- `turn_to(actor_id: 'int', target: 'int | Sequence[float]') -> 'bool'` — Turn a loaded NPC to face a reference or a point, then hold the position.
- `use_furniture(actor_id: 'int', furniture_id: 'int', *, stop_on_combat: 'bool' = True, timeout: 'float' = 0.0) -> 'bool'` — Make an NPC walk to a chair, bed or workbench and use it until released (`"package"`).
- `use_magic(actor_id: 'int', spell_id: 'int', target_id: 'int' = 0, seconds: 'float' = 0.0) -> 'bool'` — Let an NPC cast a spell with its hands, again and again until released (`"package"`).
- `use_weapon(actor_id: 'int', target_id: 'int', *, ranged: 'bool' = False, damage: 'bool' = False, pause: 'float' = 1.0) -> 'bool'` — Let an NPC strike or shoot at a target until released (`"package"`), without a fight.
- `wander(actor_id: 'int', around: 'int | Sequence[float] | None' = None, radius: 'float' = 512.0) -> 'bool'` — Let an NPC live around a place (walk, sit, eat, talk) until released (`"package"`).
- `get_npc_ai_state(actor_id: 'int') -> 'NpcAiState | None'` — Return the current package, combat targets, sneaking and active SPF controls of an NPC.
- `get_npc_packages(actor_id: 'int') -> 'list[FormSnapshot] | None'` — Return the AI package list of the NPC's base record, highest priority first.
- `hold_position(actor_id: 'int') -> 'bool'` — Make a loaded NPC stand still, without freezing its AI, until released (`"movement"`).
- `insert_npc_package(actor_id: 'int', package_id: 'int', index: 'int' = 0) -> 'bool'` — Insert a package into the base NPC's list, or move it there; `index=-1` appends.
- `npc_control_support() -> 'tuple[str, ...]'` — Return the control names that work on the running game version.
- `override_actor_values(actor_id: 'int', values: 'Mapping[str, float]') -> 'bool'` — Set actor values, e.g. `{"Aggression": 0, "SpeedMult": 130}`, until released (`"values"`).
- `override_package(actor_id: 'int', package_id: 'int') -> 'bool'` — Make this one NPC run `package_id` ahead of its own list, until released (`"package"`).
- `pin_combat_target(actor_id: 'int', target_id: 'int') -> 'bool'` — Make an NPC fight `target_id` and keep choosing it while it is a valid combat target.
- `release_npc(actor_id: 'int', *controls: 'str', force: 'bool' = False) -> 'bool'` — Put back the named controls of an NPC, or all of them when none is named.
- `remove_npc_package(actor_id: 'int', package_id: 'int') -> 'bool'` — Remove a package from the base NPC's list.
- `set_npc_home(actor_id: 'int', ref_id: 'int') -> 'bool'` — Move the "editor location" that home packages (sandbox, sleep) use to a reference's place.
- `set_npc_packages(actor_id: 'int', package_ids: 'Iterable[int]') -> 'bool'` — Replace the base NPC's package list (index 0 runs first); affects every copy of the NPC.
- `set_voice_type(actor_id: 'int', voice_type_id: 'int') -> 'bool'` — Change the voice type of the base NPC; affects every copy of the NPC.

## `spf.observe`

- **class `AnimClip`** — One animation file that plays on an actor now. Several play at once and are blended.
- **class `NavPath`** — A way over the navmesh. When `reachable` is False, `points` lead to the nearest place.
- **class `RayHit`** — Where a ray ended. Not `hit`: the way is free, `pos` is its end.
- `cast_ray(start: 'int | Sequence[float] | Vec3', end: 'int | Sequence[float] | Vec3', what: 'str | int' = 'sight') -> 'RayHit | None'` — What a straight way meets first; see `cast_rays`.
- `cast_rays(rays: 'Iterable[tuple[int | Sequence[float] | Vec3, int | Sequence[float] | Vec3]]', what: 'str | int' = 'sight') -> 'list[RayHit] | None'` — What each straight way (start, end) meets first. All in one frame, so many cost as one.
- **class `SoundSnapshot`** — A sound of the world: `name` and `category` may be empty when the game keeps no names.
- `get_gaze(actor_id: 'int') -> 'Vec3 | None'` — Direction the actor's face points to, as a vector of length 1, or None when not loaded.
- `find_path(start: 'int | Sequence[float] | Vec3', goal: 'int | Sequence[float] | Vec3') -> 'NavPath | None'` — Look for a way over the navmesh of the loaded area between two references or points.
- `get_active_clips(actor_id: 'int') -> 'list[AnimClip] | None'` — Animation files that play on a loaded actor now, or None when the actor is not loaded.
- `get_navmesh(center: 'int | Sequence[float] | Vec3' = 20, radius: 'float' = 1500.0) -> 'list[tuple[Vec3, Vec3, Vec3]] | None'` — Walkable triangles of the loaded area around a reference or a point (6000 at most).
- `get_node_positions(ref_id: 'int', names: 'Iterable[str] | None' = None) -> 'dict[str, Vec3] | None'` — World positions of parts of a loaded model, or None when it is not loaded.
- `get_recent_sounds(seconds: 'float' = 5.0, radius: 'float' = 0.0) -> 'list[SoundSnapshot] | None'` — Sounds of the world that play now or started in the last `seconds`, oldest first.
- `keep_film(seconds: 'float' = 60.0) -> 'None'` — Record the game for so many seconds from now (600 at most), so that `take_film` can look back. 0 stops it. While the AI assistant works, it records by itself.
- `take_film(name: 'str' = '', seconds: 'float' = 5.0, frames: 'int' = 6, *, ahead: 'bool' = False, zoom: 'float' = 1.0, max_width: 'int' = 1440) -> 'Path | None'` — Several moments of the game on one JPEG, each with its time in seconds; None when it failed.
- `take_screenshot(name: 'str' = '', max_width: 'int' = 1280, *, window: 'bool' = False) -> 'Path | None'` — Save what is on the game's screen as a JPEG and return its path, or None when it failed.

## `spf.overlaps`

- **class `Overlap`** — Two things in each other, by the shapes they collide with.
- `body_overlaps(place: 'int | Sequence[float] | Vec3', yaw: 'float' = 0.0, pose: 'str' = 'stand', *, min_depth: 'float' = 2.0, ignore: 'Iterable[int]' = ()) -> 'list[Overlap] | None'` — What would be in the body of a person at a place, and how deep; poses as in `body_fits`.
- `find_overlaps(ref_id: 'int', min_depth: 'float' = 2.0) -> 'list[Overlap] | None'` — What a thing is in, the deepest first. Exact shapes, not rays, so nothing thin slips through.
- `highlight(refs: 'int | Iterable[int]', color: 'str | Sequence[float]' = 'yellow', seconds: 'float' = 10.0) -> 'bool'` — Paint things in a colour for some time (ten minutes at most); it goes out by itself.
- `highlight_off() -> 'None'` — Put out all colours and frames now, also those of other scripts.
- `overlaps_near(place: 'int | Sequence[float] | Vec3', radius: 'float' = 300.0, *, min_depth: 'float' = 7.0, min_share: 'float' = 0.34) -> 'list[Overlap] | None'` — Which things around a place are in each other so much that somebody put them there wrongly.
- `show_overlaps(found: 'Iterable[Overlap]', seconds: 'float' = 15.0) -> 'None'` — Show overlaps on the screen: the things in yellow and blue, and where they meet a red frame with the depth. The frames are seen through walls and are on pictures and films too.

## `spf.papyrus`

- `KNOWN_EXTENSIONS = {'SKSE64': ('SKSE', 'StringUtil', 'Input', 'UI', 'ModEvent', 'Math', 'NetImmerse'), "powerofthree's Papyrus Extender": ('PO3_SKSEFunctions', 'PO3_Events_Form', 'PO3_Events_Alias'), 'PapyrusUtil': ('PapyrusUtil', 'StorageUtil', 'JsonUtil', 'MiscUtil', 'ActorUtil', 'ObjectUtil'), 'JContainers': ('JValue', 'JArray', 'JMap', 'JFormMap', 'JIntMap', 'JDB', 'JFormDB', 'JString'), 'ConsoleUtil': ('ConsoleUtil',), 'RaceMenu / NiOverride': ('NiOverride', 'CharGen', 'NetImmerse'), 'MfgFix': ('MfgConsoleFunc',), 'Dynamic Persistent Forms': ('DPF_Functions',), 'Papyrus Ini Manipulator': ('PapyrusIniManipulator',), 'UIExtensions': ('UIExtensions',), "powerofthree's Tweaks": ('PO3_Tweaks',), 'SPF': ('SPF_Bridge',)}`
- **class `PapyrusFunction`** — PapyrusFunction(name: 'str', return_type: 'str' = 'None', params: 'tuple[PapyrusParam, ...]' = (), is_global: 'bool' = False, is_native: 'bool' = False)
  - `fill_defaults(self, args: 'Sequence[Any]', kwargs: 'dict[str, Any] | None' = None) -> 'list[Any]'` — Bind positional + keyword args to the signature, appending Papyrus defaults.
- **class `PapyrusParam`** — PapyrusParam(name: 'str', type: 'str', default: 'Any' = None, has_default: 'bool' = False)
- **class `PapyrusScript`** — PapyrusScript(name: 'str', parent: 'str | None' = None, functions: 'dict[str, PapyrusFunction]' = <factory>, properties: 'dict[str, str]' = <factory>, source: 'str' = 'vm')
  - `from_vm_json(data: 'dict[str, Any]') -> 'PapyrusScript'`
  - `get(self, func_name: 'str') -> 'PapyrusFunction | None'`
- **class `ObjectProxy`** — Attribute access → member Papyrus method call on a bound form (``Actor``, ``Quest``...).
- **class `ScriptProxy`** — Attribute access → global (static) Papyrus function call returning a PapyrusFuture.
- `available_extensions() -> 'dict[str, list[str]]'` — Which :data:`KNOWN_EXTENSIONS` are installed (script classes resolvable in the VM).
- `bind(form_id: 'int', script_name: 'str' = 'Form') -> 'ObjectProxy'` — Proxy for member functions of the ``script_name`` script attached to ``form_id``.
- `describe(script_name: 'str', *, refresh: 'bool' = False) -> 'PapyrusScript | None'` — Describe a script from the live Papyrus VM (loads the ``.pex`` if necessary).
- `event_key(event_name: 'str') -> 'str'` — EventBus key for a Papyrus event: ``papyrus:<lowercase name>``.
- `find_psc(script_name: 'str', search_dirs: 'Iterable[Path] | None' = None) -> 'Path | None'`
- `on_event(event_name: 'str', *, form_id: 'int | None' = None, priority: 'int' = 0, once: 'bool' = False, owner: 'str | None' = None, throttle_sec: 'float' = 0.0) -> 'Callable[[Callable[..., Any]], Callable[..., Any]]'` — Handle a Papyrus event observed in the VM, without ESP or receiver script.
- `generate_bindings(script_names: 'Iterable[str]', out_dir: 'str | Path', *, search_dirs: 'Iterable[Path] | None' = None, only_global: 'bool' = True, use_vm_fallback: 'bool' = True) -> 'dict[str, Path]'` — Generate ``<out_dir>/<script>.py`` bindings.
- `generate_module_source(scr: 'PapyrusScript', *, only_global: 'bool' = True) -> 'str'` — Emit a typed Python module wrapping the functions of ``scr``.
- `list_scripts() -> 'list[str]'` — Names of every script type currently loaded in the Papyrus VM.
- `parse_psc(text: 'str') -> 'PapyrusScript'` — Parse Papyrus source (``.psc``) into a :class:`PapyrusScript` with default values.
- `script(script_name: 'str') -> 'ScriptProxy'` — Proxy for global functions of ``script_name`` (e.g. ``PO3_SKSEFunctions``, ``Game``).
- `source_dirs() -> 'list[Path]'` — Directories searched for ``.psc`` sources (both SSE layouts + SPF bundled sources).

## `spf.player`

- **class `Around`** — What `look_around` found, nearest first. `print` it to read it.
  - `of(self, kind: 'str') -> 'list[Seen]'` — Only one kind: "person", "door", "container", "seat", "plant", "item", "other".
- **class `Happening`** — One thing that happened near the player. `form_id` is who or what it is about.
- **class `Heard`** — A sound, from `listen`. `source_id` is who stands where it sounds, 0 when nobody does.
- `KEYS = {'forward': 'Forward', 'back': 'Back', 'left': 'Strafe Left', 'right': 'Strafe Right', 'jump': 'Jump', 'sprint': 'Sprint', 'sneak': 'Sneak', 'activate': 'Activate', 'attack': 'Right Attack/Block', 'block': 'Left Attack/Block', 'shout': 'Shout', 'draw': 'Ready Weapon'}`
- **class `Mark`** — A thing on the player's screen. `x` and `y` go from 0 to 1 from the top left corner.
- **class `Me`** — The player's own state, from `about_me`. `print` it to read it.
- **class `MenuItem`** — A line of an item menu. `owner_id` tells whose it is: the player's or the other side's.
- **class `Seen`** — Something near the player. `side` counts from where the player faces, "ahead" to "behind".
- **class `Strike`** — How a blow at a thing ended. True when it got there.
- **class `Talk`** — A talk with an NPC, from `talk_to`. `heard` keeps what the NPC has said.
  - `leave(self) -> 'None'`
  - `listen(self, *, skip: 'bool' = False, timeout: 'float' = 60.0) -> 'list[str]'` — Wait until the NPC has finished, and return what it said. `skip` cuts it short.
  - `say(self, topic: 'int | str', *, skip: 'bool' = False) -> 'list[str] | None'` — Say a line and return the answer, or None when there is no such line.
- **class `Topic`** — A line the player may say. `index` is its place in the list.
- **class `Touch`** — What the player's body is against, from `touching`. `print` it to read it.
- **class `UiState`** — Windows of the game now. `message` is None when no message box waits for an answer.
  - `is_open(self, menu: 'str') -> 'bool'`
- **class `Walk`** — How a walk ended. True when the player arrived.
- **class `Watch`** — Remembers what happens around the player, from `watch`.
  - `alarm(self, since: 'float' = 0.0) -> 'Happening | None'` — The last urgent thing that came later than `since` (`time.monotonic()`), or None.
  - `read(self) -> 'list[Happening]'` — What happened since the last `read`, oldest first.
  - `stop(self) -> 'None'`
- `about_me() -> 'Me | None'` — Where the player is, how it feels and what it holds.
- `ahead(distance: 'float' = 1000.0, what: 'str' = 'sight') -> 'RayHit | None'` — The first thing in the middle of the view, as `spf.cast_ray` tells it. None: no answer.
- `answer(button: 'int | str' = 0) -> 'bool'` — Press a button of the open message box, by number from 0 or by a part of its text.
- `appear(place: 'Place', *, room: 'float' = 90.0, timeout: 'float' = 30.0) -> 'bool'` — Teleport the player next to a reference or a point, onto a free place with room around.
- `attack(target: 'Place | None' = None, *, times: 'int' = 1, power: 'bool' = False) -> 'bool'` — Swing the weapon in the right hand, at a target if given. Draws it first.
- `block(seconds: 'float' = 1.0) -> 'bool'` — Hold the block. True when the character did raise it.
- `blocked(target: 'Place') -> 'RayHit | None'` — What stops the player on the straight way to a target on the same ground, or None.
- `buy(item: 'int | str', count: 'int' = 1) -> 'bool'` — Buy an item in the open trade window, by FormID or by a part of its name.
- `call_menu(menu: 'str', method: 'str', *args: 'float | str | bool') -> 'bool'` — Call what a button of an open menu calls in the game, such as "CloseMenu".
- `choose_topic(topic: 'int | str') -> 'bool'` — Say a line of the open talk, by number from 0 or by a part of its text.
- `close_menus(timeout: 'float' = 5.0) -> 'bool'` — Close whatever pauses the game or takes the keys. A message box gets its first button.
- `drop(item_id: 'int', count: 'int' = 1) -> 'bool'` — Drop an item from the player's inventory to the ground.
- `fight(target: 'int | str', *, ranged: 'bool' = False, timeout: 'float' = 60.0) -> 'bool'` — Fight an actor until it is dead (then True): keep close to it, or shoot when `ranged`.
- `find(name: 'str', radius: 'float' = 8000.0) -> 'int'` — FormID of the nearest thing with this name or a part of it, or 0. People come first.
- `focus(target: 'int | str', *, glide: 'float' = 0.1) -> 'Iterator[bool]'` — Keep the view on a reference inside the block, then return to what was held before it.
- `free_spots(near: 'Place', count: 'int' = 1, *, reach: 'float' = 600.0, room: 'float' = 90.0, apart: 'float' = 150.0) -> 'list[Vec3]'` — Places on the ground with nothing within `room` on all sides, nearest to `near` first.
- `get_menu_items(menu: 'str' = 'InventoryMenu') -> 'list[MenuItem] | None'` — Items of the open "InventoryMenu", "ContainerMenu", "BarterMenu" or "GiftMenu".
- `get_menu_value(menu: 'str', path: 'str') -> 'float | str | bool | None'` — A variable of an open menu's own script, e.g. "_root.Menu_mc._visible".
- `get_ui() -> 'UiState | None'` — Open menus, the message box, the talk and the subtitles, or None when the game is loading.
- `go(target: 'Place', *, reach: 'float' = 120.0, sprint: 'bool' = True, timeout: 'float' = 90.0, keys: 'bool' = False, shake_off: 'bool' = False) -> 'Walk'` — Walk to a reference or a point over the navmesh, following a target that moves.
- `go_through(door: 'int | str', *, sprint: 'bool' = True, timeout: 'float' = 60.0, keys: 'bool' = False, shake_off: 'bool' = False) -> 'Walk'` — Walk to a door, open it and wait until the player stands on the other side.
- `holding(control: 'str | int') -> 'Iterator[None]'` — Hold a key inside the block. It is released however the block ends.
- `invoke_menu(menu: 'str', path: 'str', *args: 'float | str | bool') -> 'Any'` — Call a function of an open menu's own script and return its number, text or flag.
- `jump() -> 'bool'`
- `keep_looking(target: 'int | str', seconds: 'float' = 0.0, *, glide: 'float' = 0.1) -> 'bool'` — Keep the view on a reference while it and the player move, for `seconds` (0 = until `stop_looking`, ten minutes at most). It lets go when the target is unloaded.
- `key_of(control: 'str | int') -> 'int'` — Code of the key bound to a control now (`KEYS` or the game's own name), or 0.
- `listen(seconds: 'float' = 5.0, radius: 'float' = 2500.0) -> 'list[Heard] | None'` — What was heard around the player in the last `seconds`: the sort of sound, who makes it and on which side. Nearest first; the player's own sounds are left out.
- `look(yaw: 'float', pitch: 'float' = 0.0, *, glide: 'float' = 0.0) -> 'bool'` — Turn the player and the view; radians, `pitch` > 0 looks down.
- `look_around(radius: 'float' = 1500.0, *, limit: 'int' = 12) -> 'Around | None'` — What a person would notice: people, doors, containers, seats, plants and things nearby.
- `look_at(target: 'Place') -> 'bool'` — Turn the view to a reference (its face, if it has one) or a point.
- `looking_at() -> 'int'` — FormID of what `keep_looking` holds, or 0.
- `loot(ref: 'int | str', *, timeout: 'float' = 60.0) -> 'bool'` — Walk to a container or a body and open it as the player does. Then `take`.
- `marks(radius: 'float' = 2000.0, *, limit: 'int' = 30, hidden: 'bool' = False) -> 'list[Mark]'` — People and things on the screen with their places on it, nearest first.
- `open_barter(merchant: 'int') -> 'bool'` — Show the trade window of an NPC that is a merchant.
- `open_container(ref: 'int') -> 'bool'` — Show what a container, a body or an NPC carries, from any distance. Nothing is stolen.
- `press(control: 'str | int', seconds: 'float' = 0.0) -> 'bool'` — Press a key, by control or by key code. False when no key is bound to the control.
- `put(item: 'int | str', count: 'int' = 1) -> 'bool'` — Put an item of the player into the open container.
- `select_menu_item(menu: 'str', index: 'int') -> 'bool'` — Put the cursor of an item menu on a line, by its `index`.
- `sell(item: 'int | str', count: 'int' = 1) -> 'bool'` — Sell an item in the open trade window, by FormID or by a part of its name.
- `set_first_person(first: 'bool' = True) -> 'bool'`
- `set_game_speed(multiplier: 'float' = 1.0) -> 'bool'` — Speed of the whole game, 1 = normal. The player's keys and scripts do not speed up. It is normal again when your module is unloaded or a save is loaded.
- `set_menu_value(menu: 'str', path: 'str', value: 'float | str | bool') -> 'bool'`
- `shoot(target: 'Place | None' = None, *, draw_time: 'float' = 1.6) -> 'bool'` — Draw the bow in hand (or load a crossbow), aim and let go. Aims straight at the target.
- `shout(seconds: 'float' = 1.2) -> 'bool'` — Use the equipped shout or power. Held longer, the shout has more words.
- `show_menu(name: 'str', show: 'bool' = True) -> 'bool'` — Open or close a menu by its name in the game: "InventoryMenu", "MapMenu", "Journal Menu".
- `sneak(on: 'bool' = True) -> 'bool'` — Start or stop sneaking. True when the player is as asked.
- `stop_looking() -> 'None'` — Let go of what `keep_looking` holds. The view stays where it is.
- `strike(target: 'int | str', *, times: 'int' = 1, power: 'bool' = False, weapon: 'int' = 0, teleport: 'bool' = False, first_person: 'bool' = True, timeout: 'float' = 60.0) -> 'Strike'` — Come up to a thing, or to a person who stands still, and strike it with the right hand.
- `take(item: 'int | str', count: 'int' = 1) -> 'bool'` — Take an item out of the open container, by FormID or by a part of its name.
- `talk_to(npc: 'int | str', *, skip: 'bool' = False, timeout: 'float' = 60.0) -> 'Talk | None'` — Walk to an NPC and start a talk. None when it did not begin: an NPC may only greet.
- `touching(reach: 'float' = 45.0) -> 'Touch | None'` — What the player stands on and what is within `reach` ahead, behind and at the sides.
- `until(condition: 'Callable[[], Any]', timeout: 'float' = 5.0, *, every: 'float' = 0.05) -> 'Any'` — Wait until `condition()` gives something true and return it; the last value on `timeout`.
- `use(ref: 'int | str', *, timeout: 'float' = 60.0) -> 'Walk'` — Walk to a thing and activate it: a lever, a chair, a book, an item lying around.
- `use_item(item_id: 'int') -> 'bool'` — Eat, drink, read or put on an item the player carries.
- `watch(near: 'float' = 350.0, *, limit: 'int' = 200) -> 'Watch'` — Start remembering what happens around the player: who spoke, came near, struck or died, what was taken or given, where the player got to. `read()` it now and then, `stop()` it at the end.

## `spf.plugins`

- `generate_plugin_stubs(output_dir: 'Path') -> 'list[Path]'` — Generate external IDE `.pyi` stub files from registered C++ plugin schemas.
- `invoke_plugin_command(plugin_id: 'str', command_name: 'str', args: 'dict[str, Any] | None' = None) -> 'dict[str, Any]'`
- `list_native_plugins() -> 'list[NativePluginSpec]'`
- `probe_optional_skyrim_plugins() -> 'list[OptionalPluginStatus]'`

## `spf.question`

- `ask(text: 'str', options: 'Sequence[str]', *, cancel: 'int | None' = None) -> 'int | None'` — Show a message box with buttons and wait. Returns the number of the button, from 0.

## `spf.reservations`

- `places_of(place_id: 'int') -> 'int'` — How many NPCs can use a thing at once: 1 for a chair, 2 or more for a bench.
- `reserve_place(place_id: 'int', npc_id: 'int', seconds: 'float | None' = 60.0, *, places: 'int | None' = None) -> 'bool'` — Promise a place to an NPC. False when it is promised to others already.
- `reserved_for(place_id: 'int') -> 'tuple[int, ...]'` — The NPCs that are promised this place now.
- `unreserve_place(place_id: 'int', npc_id: 'int' = 0) -> 'None'` — Take back the promise to an NPC, or to all when none is named. Only those of this module.

## `spf.scene`

- **class `Change`** — One difference. `kind`: "new", "gone", "moved", "turned" or "state".
- **class `Changes`** — Differences between two scenes; false when there are none. `print` them to read them.
  - `of(self, kind: 'str') -> 'list[Change]'`
- **class `Scene`** — Everything around a point at one moment, from `take_scene`.
  - `changes(self, later: 'Scene | None' = None, *, moved: 'float' = 4.0) -> 'Changes'` — What is different in `later`, by default now. `moved`: shorter ways do not count.
- **class `SceneThing`** — One thing or person of a scene.
- `take_scene(around: 'int' = 20, radius: 'float' = 1500.0) -> 'Scene | None'` — Remember what is around a person or a thing now, to compare with later.

## `spf.seats`

- `find_seats(near: 'int', radius: 'float' = 1500.0, *, limit: 'int' = 4, at_table: 'bool' = False) -> 'list[int]'` — Free chairs, benches and stools around a person or a thing, the nearest first.
- `is_seat_free(furniture_id: 'int', for_npc: 'int' = 0) -> 'bool | None'` — Whether somebody else can still use a piece of furniture. None when the game did not answer.
- `users_of(furniture_id: 'int') -> 'list[int]'` — Who sits, lies or works on a piece of furniture now, without those on their way to it.

## `spf.sentry`

- **class `Alarm`** — Something that looks broken. `kind`: "falls", "no floor", "walks on the spot", "frozen" or "standstill". `form_id` is who it is about, 0 for the game itself.
- **class `Sentry`** — Watches the people around the player, from `post_sentry`.
  - `read(self) -> 'list[Alarm]'` — Alarms since the last `read`, oldest first. The same one is not repeated for 30 s.
  - `stop(self) -> 'None'`
- `post_sentry(radius: 'float' = 2500.0, *, people: 'int' = 24) -> 'Sentry'` — Watch the nearest `people` around the player for what looks broken: somebody falls out of the world, stands over nothing, walks on the spot or is frozen; the game stands still.

## `spf.sound_files`

- `find_sound_files(sounds: 'Iterable[SoundSnapshot]', *, data: 'str | Path' = 'Data') -> 'list[str]'` — The file of each sound from `get_recent_sounds`, as `sound\fx\...`; "" when not known.

## `spf.space`

- **class `Fault`** — Why a body does not fit: which part of it, what is wrong, and what is in the way.
- **class `SpaceThing`** — What the rays of a survey met: `ref_id` 0 is the ground or a thing without a reference.
- **class `Survey`** — A map seen from above. `heights[row][column]`: first row is the farthest ahead, first column the leftmost; above the middle; None is a hole deeper than the map looks.
  - `text(self) -> 'str'` — The map to read: `.` level, a number the height, `##` a wall, `::` what is
- `body_fits(place: 'int | Sequence[float] | Vec3', yaw: 'float' = 0.0, pose: 'str' = 'stand', *, ignore: 'Sequence[int]' = ()) -> 'list[Fault] | None'` — What keeps a person from being in a place; an empty list: they fit.
- `survey(center: 'int | Sequence[float] | Vec3', radius: 'float' = 160.0, *, step: 'float' = 16.0, yaw: 'float' = 0.0, up: 'float' = 110.0, down: 'float' = 200.0, limit: 'int' = 12) -> 'Survey | None'` — Feel a place with rays: heights, walls, drops and what stands there.

## `spf.stolen`

- **class `StolenItem`** — `owner_form_id` is an NPC (its base form) or a faction; `value` is the price of one.
- `get_stolen_items(holder_id: 'int' = 20) -> 'list[StolenItem] | None'` — What somebody carries that is not theirs, worn or in the bag.
- `give_back_stolen(owner_form_id: 'int', to_id: 'int', holder_id: 'int' = 20) -> 'list[StolenItem] | None'` — Move everything of one owner to `to_id`; what is worn is taken off. Returns what went.

## `spf.storage`

- **class `ScopedStorage`** — Namespaced JSON storage backed by C++ StorageEngine (`save:<id>` or `global:<id>`).
  - `delete(self, key: 'str') -> 'bool'`
  - `get(self, key: 'str', default: 'Any' = None) -> 'Any'`
  - `get_schema_version(self) -> 'int'`
  - `keys(self) -> 'list[str]'`
  - `migrate(self, target_version: 'int', migrations: 'dict[int, MigrationFn] | None' = None) -> 'int'` — Apply sequential step migrations up to `target_version` and persist version.
  - `save_global(self) -> 'bool'`
  - `set(self, key: 'str', value: 'Any') -> 'bool'`
- `get_global_storage(module_id: 'str | None' = None) -> 'ScopedStorage'` — Return cross-save persistent storage (`global:<module_id>`) backed by global.json.
- `get_save_storage(module_id: 'str | None' = None) -> 'ScopedStorage'` — Return save-slot storage (`save:<module_id>`) persisted via SKSE cosave.

## `spf.subtitles`

- `show_subtitle(speaker_id: 'int | str', text: 'str', seconds: 'float' = 0.0) -> 'bool'` — Show what an NPC says as a subtitle, under their name. Shown even with subtitles off.

## `spf.tasks`

- **class `AsyncTask`** — Handle for a coroutine scheduled on the SPF worker TaskRunner.
  - `add_done_callback(self, callback: 'Callable[[AsyncTask], Any]') -> 'None'`
  - `cancel(self) -> 'bool'`
- **class `TaskRunner`** — Drives async coroutines via TimerScheduler, EventBus, and PapyrusFuture callbacks.
  - `clear_all(self) -> 'None'`
  - `clear_owner(self, owner: 'str') -> 'int'`
  - `clear_session_tasks(self) -> 'int'`
  - `count(self) -> 'int'`
  - `spawn(self, coro: 'Coroutine[Any, Any, Any]', *, owner: 'str | None' = None, name: 'str' = '', session_bound: 'bool' = True) -> 'AsyncTask'`
- `async_task(*, owner: 'str | None' = None, name: 'str' = '', session_bound: 'bool' = True) -> 'Callable[[Callable[P, Coroutine[Any, Any, T]]], Callable[P, AsyncTask]]'` — Decorator converting an `async def` function into an auto-spawned AsyncTask factory.
- `together(*coros: 'Coroutine[Any, Any, Any]') -> 'list[Any]'` — Run coroutines at the same time and wait for all of them; returns their results in order.
- `sleep(seconds: 'float', *, pause_in_menus: 'bool' = True) -> 'Awaitable[None]'` — Pause the current async task without blocking the SPF worker thread.
- `spawn_task(coro: 'Coroutine[Any, Any, Any]', *, owner: 'str | None' = None, name: 'str' = '', session_bound: 'bool' = True) -> 'AsyncTask'` — Spawn a coroutine onto SPF's cooperative non-blocking TaskRunner.
- `task_runner` — экземпляр `TaskRunner` (глобальный синглтон)
- `wait_for_event(event_name: 'str', *, predicate: 'EventPredicate | None' = None, timeout: 'float | None' = None, pause_in_menus: 'bool' = True) -> 'Awaitable[EventContext | None]'` — Suspend the current async task until `event_name` fires or `timeout` elapses.

## `spf.timers`

- **class `TimerScheduler`** — Manages one-shot and repeating timers driven by the runtime loop clock.
  - `after(self, delay_seconds: 'float', callback: 'TimerCallback', *, owner: 'str | None' = None, pause_in_menus: 'bool' = True, now: 'float | None' = None) -> 'int'`
  - `cancel(self, timer_id: 'int') -> 'bool'`
  - `clear_all(self) -> 'None'`
  - `clear_owner(self, owner: 'str') -> 'int'`
  - `count(self) -> 'int'`
  - `every(self, interval_seconds: 'float', callback: 'TimerCallback', *, owner: 'str | None' = None, pause_in_menus: 'bool' = True, now: 'float | None' = None) -> 'int'`
  - `seconds_until_next(self, now: 'float | None' = None, *, paused: 'bool' = False) -> 'float | None'` — Seconds until the earliest timer that can fire, or None when nothing is armed.
  - `tick(self, now: 'float | None' = None, *, paused: 'bool' = False) -> 'int'`
- `after(delay_seconds: 'float', callback: 'TimerCallback', *, owner: 'str | None' = None, pause_in_menus: 'bool' = True) -> 'int'` — Schedule a one-shot callback after `delay_seconds`.
- `cancel_timer(timer_id: 'int') -> 'bool'` — Cancel a previously scheduled timer by ID.
- `every(interval_seconds: 'float', callback: 'TimerCallback', *, owner: 'str | None' = None, pause_in_menus: 'bool' = True) -> 'int'` — Schedule a repeating callback every `interval_seconds`.
- `scheduler` — экземпляр `TimerScheduler` (глобальный синглтон)

## `spf.types`

- `ATTACK_STATE_NONE = 0`
- `ATTACK_STATE_BOW_DRAW = 8`
- `ATTACK_STATE_BOW_ATTACHED = 9`
- `ATTACK_STATE_BOW_DRAWN = 10`
- `ATTACK_STATE_BOW_RELEASING = 11`
- `ATTACK_STATE_BOW_RELEASED = 12`
- `EXPRESSION_ANGER = 0`
- `EXPRESSION_DISGUSTED = 6`
- `EXPRESSION_FEAR = 1`
- `EXPRESSION_HAPPY = 2`
- `EXPRESSION_PUZZLED = 5`
- `EXPRESSION_SAD = 3`
- `EXPRESSION_SURPRISE = 4`
- `FACTION_REACTION_ALLY = 2`
- `FACTION_REACTION_ENEMY = 1`
- `FACTION_REACTION_FRIEND = 3`
- `FACTION_REACTION_NEUTRAL = 0`
- `HEADTRACK_ACTION = 1`
- `HEADTRACK_COMBAT = 3`
- `HEADTRACK_DEFAULT = 0`
- `HEADTRACK_DIALOGUE = 4`
- `HEADTRACK_SCRIPT = 2`
- `PLAYER_FORM_ID = 20`
- `SIT_SLEEP_NORMAL = 0`
- `SIT_SLEEP_SITTING = 3`
- `SIT_SLEEP_WAITING_FOR_SIT = 2`
- `SIT_SLEEP_WANT_TO_SIT = 1`
- `SIT_SLEEP_WANT_TO_STAND = 4`
- **class `ActiveEffectSnapshot`** — ActiveEffectSnapshot(base_effect_form_id: 'int', base_effect_editor_id: 'str', name: 'str', spell_form_id: 'int', magnitude: 'float', duration: 'float', elapsed_seconds: 'float', inactive: 'bool', dispelled: 'bool')
  - `from_dict(data: 'dict[str, Any]') -> 'ActiveEffectSnapshot'`
- **class `ActorExtendedSnapshot`** — ActorExtendedSnapshot(valid: 'bool', form_id: 'int', race_form_id: 'int', race_editor_id: 'str', race_name: 'str', combat_target_form_id: 'int', current_package_form_id: 'int', current_package_editor_id: 'str', keywords: 'tuple[str, ...]', factions: 'tuple[FactionRank, ...]', active_effects: 'tuple[ActiveEffectSnapshot, ...]', is_alarmed: 'bool' = False, is_ai_enabled: 'bool' = True, is_attacking: 'bool' = False, is_blocking: 'bool' = False, is_casting: 'bool' = False, is_ghost: 'bool' = False, is_in_bleedout: 'bool' = False, is_on_mount: 'bool' = False, is_over_encumbered: 'bool' = False, is_staggering: 'bool' = False, is_trespassing: 'bool' = False, is_movement_blocked: 'bool' = False, can_talk_to_player: 'bool' = True, crime_faction_form_id: 'int' = 0, crime_faction_editor_id: 'str' = '', equipped_right_form_id: 'int' = 0, equipped_left_form_id: 'int' = 0, current_ammo_form_id: 'int' = 0, current_shout_form_id: 'int' = 0, mount_form_id: 'int' = 0, commanding_actor_form_id: 'int' = 0, occupied_furniture_ref_id: 'int' = 0, occupied_furniture_base_id: 'int' = 0, occupied_furniture_editor_id: 'str' = '', current_location_form_id: 'int' = 0, current_location_name: 'str' = '', is_child: 'bool' = False, is_in_water: 'bool' = False, is_swimming: 'bool' = False)
  - `from_dict(data: 'dict[str, Any]') -> 'ActorExtendedSnapshot'`
- **class `ActorSnapshot`** — ActorSnapshot(form_id: 'int', stable_key: 'str', name: 'str', editor_id: 'str', level: 'int', is_player: 'bool', is_dead: 'bool', is_in_combat: 'bool', is_sneaking: 'bool', health: 'float', max_health: 'float', magicka: 'float', max_magicka: 'float', stamina: 'float', max_stamina: 'float', pos: 'Vec3', angle: 'Vec3', cell_form_id: 'int', cell_name: 'str', worldspace_form_id: 'int', worldspace_name: 'str', gold_count: 'int', base_form_id: 'int' = 0, attack_state: 'int' = 0, sit_sleep_state: 'int' = 0, weapon_state: 'int' = 0, life_state: 'int' = 0, is_weapon_drawn: 'bool' = False, is_running: 'bool' = False, is_sprinting: 'bool' = False, is_swimming: 'bool' = False, is_guard: 'bool' = False, is_player_teammate: 'bool' = False, is_essential: 'bool' = False, is_protected: 'bool' = False)
  - `from_dict(data: 'dict[str, Any]') -> 'ActorSnapshot'`
- **class `ActorValueSnapshot`** — ActorValueSnapshot(valid: 'bool', name: 'str', current: 'float', base: 'float', permanent: 'float', max: 'float' = 0.0)
  - `from_dict(data: 'dict[str, Any]') -> 'ActorValueSnapshot'`
- **class `CrimeGoldSnapshot`** — CrimeGoldSnapshot(valid: 'bool', faction_form_id: 'int', total: 'int', violent: 'int', non_violent: 'int', is_player_enemy: 'bool', is_player_expelled: 'bool')
  - `from_dict(data: 'dict[str, Any]') -> 'CrimeGoldSnapshot'`
- **class `DamageRule`** — DamageRule(id: 'str', target_form_id: 'int' = 0, attacker_form_id: 'int' = 0, target_player_only: 'bool' = False, attacker_player_only: 'bool' = False, multiplier: 'float' = 1.0, flat_delta: 'float' = 0.0, cancel: 'bool' = False, expires_ms: 'int' = 0, session_bound: 'bool' = True, owner: 'str' = '')
  - `from_dict(data: 'dict[str, Any]') -> 'DamageRule'`
- **class `DiagnosticEntry`** — DiagnosticEntry(timestamp_ms: 'int', level: 'str', category: 'str', message: 'str')
  - `from_dict(data: 'dict[str, Any]') -> 'DiagnosticEntry'`
- **class `EventContext`** — EventContext(name: 'str', source: 'str', timestamp_ms: 'int', session_gen: 'int', payload: 'dict[str, Any]')
  - `from_dict(data: 'dict[str, Any]') -> 'EventContext'`
- **class `FactionRank`** — FactionRank(form_id: 'int', editor_id: 'str', name: 'str', rank: 'int', is_vendor: 'bool' = False)
  - `from_dict(data: 'dict[str, Any]') -> 'FactionRank'`
- **class `FormDetailsSnapshot`** — FormDetailsSnapshot(valid: 'bool', form_id: 'int', local_form_id: 'int', plugin_name: 'str', stable_key: 'str', form_type: 'int', editor_id: 'str', name: 'str', base_form_type: 'int' = 0, value: 'int' = 0, weight: 'float' = 0.0, keywords: 'tuple[str, ...]' = (), attack_damage: 'int | None' = None, weapon_speed: 'float | None' = None, weapon_reach: 'float | None' = None, weapon_stagger: 'float | None' = None, crit_damage: 'int | None' = None, armor_rating: 'float | None' = None, spell_cost: 'int | None' = None, spell_charge_time: 'float | None' = None, spell_cast_duration: 'float | None' = None, spell_range: 'float | None' = None, consume_as: 'str | None' = None, model: 'str' = '', furniture_use: 'str | None' = None, furniture_places: 'int | None' = None, is_essential: 'bool | None' = None, is_protected: 'bool | None' = None, armor_slots: 'int | None' = None)
  - `from_dict(data: 'dict[str, Any]') -> 'FormDetailsSnapshot'`
- **class `FormSnapshot`** — FormSnapshot(valid: 'bool', form_id: 'int', local_form_id: 'int', plugin_name: 'str', stable_key: 'str', form_type: 'int', editor_id: 'str', name: 'str')
  - `from_dict(data: 'dict[str, Any]') -> 'FormSnapshot'`
- **class `HotkeyBindingInfo`** — HotkeyBindingInfo(combo: 'str', vk: 'int', shift: 'bool', ctrl: 'bool', alt: 'bool', owner: 'str')
  - `from_dict(data: 'dict[str, Any]') -> 'HotkeyBindingInfo'`
- **class `InventoryItem`** — InventoryItem(form_id: 'int', stable_key: 'str', name: 'str', editor_id: 'str', form_type: 'int', count: 'int', worn: 'bool', is_quest: 'bool' = False, is_favorite: 'bool' = False, value: 'int' = 0)
  - `from_dict(data: 'dict[str, Any]') -> 'InventoryItem'`
- **class `ModuleManifest`** — ModuleManifest(id: 'str', name: 'str', version: 'str', entry: 'str', trust_level: 'str' = 'standard', enabled: 'bool' = True, reloadable: 'bool' = True, description: 'str' = '', dependencies: 'tuple[str, ...]' = (), category: 'str' = '', uses_mods: 'tuple[UsedMod, ...]' = ())
  - `from_dict(data: 'dict[str, Any]', fallback_id: 'str' = '') -> 'ModuleManifest'`
  - `from_file(manifest_path: 'Path') -> 'ModuleManifest'`
- **class `UsedMod`** — A mod of another author a script uses: goes to the requirements when it is published.
- **class `NativeCommandSpec`** — NativeCommandSpec(name: 'str', doc: 'str', signature: 'dict[str, Any]')
  - `from_dict(data: 'dict[str, Any]') -> 'NativeCommandSpec'`
- **class `NativePluginSpec`** — NativePluginSpec(id: 'str', version: 'str', commands: 'tuple[NativeCommandSpec, ...]')
  - `from_dict(data: 'dict[str, Any]') -> 'NativePluginSpec'`
- **class `CameraSnapshot`** — Player camera in world space. `forward` is a unit vector along the view.
  - `from_dict(data: 'dict[str, Any]') -> 'CameraSnapshot'`
- **class `ProjectileSnapshot`** — A projectile in flight. `has_impact` -> it hit something at `impact_pos`.
  - `from_dict(data: 'dict[str, Any]') -> 'ProjectileSnapshot'`
- **class `NearbyRefSnapshot`** — NearbyRefSnapshot(form_id: 'int', stable_key: 'str', name: 'str', editor_id: 'str', form_type: 'int', is_actor: 'bool', is_dead: 'bool', distance: 'float', pos: 'Vec3', base_form_id: 'int' = 0, base_editor_id: 'str' = '', base_form_type: 'int' = 0, is_disabled: 'bool' = False, is_locked: 'bool' = False, is_3d_loaded: 'bool' = False)
  - `from_dict(data: 'dict[str, Any]') -> 'NearbyRefSnapshot'`
- **class `OptionalPluginStatus`** — OptionalPluginStatus(name: 'str', dll_name: 'str', loaded: 'bool')
  - `from_dict(data: 'dict[str, Any]') -> 'OptionalPluginStatus'`
- **class `PapyrusFuture`** — Non-blocking handle for an async Papyrus VM static/method call result.
  - `add_done_callback(self, callback: 'Callable[[PapyrusFuture], Any]') -> 'None'`
  - `forget_owner(self, owner: 'str') -> 'None'` — Drop the callbacks of a module that is gone.
  - `resolve(self, *, ok: 'bool', result: 'Any' = None, error: 'str | None' = None) -> 'None'`
- **class `PerfSnapshot`** — PerfSnapshot(events_received: 'int', events_dropped: 'int', tasks_queued: 'int', tasks_executed: 'int', tasks_dropped: 'int', sync_queries: 'int', sync_query_timeouts: 'int', last_game_thread_drain_us: 'int', max_game_thread_drain_us: 'int', reload_count: 'int', python_errors: 'int', event_queue_depth: 'int', task_queue_depth: 'int')
  - `from_dict(data: 'dict[str, Any]') -> 'PerfSnapshot'`
- **class `PlayerExtraSnapshot`** — PlayerExtraSnapshot(valid: 'bool', is_god_mode: 'bool', is_grabbing: 'bool', grabbed_ref_form_id: 'int', command_actor_form_id: 'int')
  - `from_dict(data: 'dict[str, Any]') -> 'PlayerExtraSnapshot'`
- **class `QuestAliasSnapshot`** — QuestAliasSnapshot(alias_id: 'int', name: 'str', type: 'str', ref_form_id: 'int')
  - `from_dict(data: 'dict[str, Any]') -> 'QuestAliasSnapshot'`
- **class `QuestObjectiveSnapshot`** — QuestObjectiveSnapshot(index: 'int', state: 'int', state_name: 'str', display_text: 'str')
  - `from_dict(data: 'dict[str, Any]') -> 'QuestObjectiveSnapshot'`
- **class `QuestSnapshot`** — QuestSnapshot(valid: 'bool', form_id: 'int', stable_key: 'str', editor_id: 'str', name: 'str', current_stage: 'int', is_running: 'bool', is_enabled: 'bool', is_completed: 'bool', is_active: 'bool', is_starting: 'bool', is_stopping: 'bool', is_stopped: 'bool', executed_stages: 'tuple[int, ...]', objectives: 'tuple[QuestObjectiveSnapshot, ...]', aliases: 'tuple[QuestAliasSnapshot, ...]')
  - `from_dict(data: 'dict[str, Any]') -> 'QuestSnapshot'`
- **class `RefDetailsSnapshot`** — RefDetailsSnapshot(valid: 'bool', form_id: 'int', base_form_id: 'int', base_editor_id: 'str', stable_key: 'str', name: 'str', editor_id: 'str', form_type: 'int', pos: 'Vec3', angle: 'Vec3', scale: 'float', cell_form_id: 'int', worldspace_form_id: 'int', location_form_id: 'int', location_name: 'str', owner_form_id: 'int', linked_ref_form_id: 'int', leads_to_form_id: 'int', is_actor: 'bool', is_dead: 'bool', is_disabled: 'bool', is_3d_loaded: 'bool', is_locked: 'bool', lock_level: 'int', is_crime_to_activate: 'bool', is_off_limits: 'bool', has_quest_object: 'bool', is_activation_blocked: 'bool', has_start_position: 'bool' = False, start_pos: 'Vec3 | None' = None, start_angle: 'Vec3 | None' = None, leads_to_pos: 'Vec3 | None' = None)
  - `from_dict(data: 'dict[str, Any]') -> 'RefDetailsSnapshot'`
- **class `Vec3`** — Vec3(x: 'float', y: 'float', z: 'float')
  - `from_dict(data: 'dict[str, Any] | None') -> 'Vec3'`
- **class `WorldSnapshot`** — WorldSnapshot(valid: 'bool', game_hour: 'float', days_passed: 'float', time_scale: 'float', weather_form_id: 'int', weather_editor_id: 'str', cell_form_id: 'int', cell_name: 'str', worldspace_form_id: 'int', worldspace_name: 'str', is_interior: 'bool' = False, location_form_id: 'int' = 0, location_name: 'str' = '', cell_owner_form_id: 'int' = 0, weather_kind: 'str' = '')
  - `from_dict(data: 'dict[str, Any]') -> 'WorldSnapshot'`
- `BODY_NODES = {'head': 'NPC Head [Head]', 'chest': 'NPC Spine2 [Spn2]', 'pelvis': 'NPC Pelvis [Pelv]', 'left_hand': 'NPC L Hand [LHnd]', 'right_hand': 'NPC R Hand [RHnd]', 'left_foot': 'NPC L Foot [Lft ]', 'right_foot': 'NPC R Foot [Rft ]'}`
- `RAY_LAYERS = {'sight': 41, 'item': 40, 'body': 30, 'camera': 39, 'projectile': 6}`
- `MOODS = {'anger': 8, 'fear': 9, 'happy': 10, 'sad': 11, 'surprise': 12, 'puzzled': 13, 'disgusted': 14}`
- `TRAVEL_WALK = 0`
- `TRAVEL_JOG = 1`
- `TRAVEL_RUN = 2`
- `TRAVEL_FAST_WALK = 3`

## `spf.ui`

- **class `HudPanel`** — Click-through always-visible HUD widget overlay rendered independently of Shift+F5.
- **class `McmPage`** — Settings page on the card of the script in the Control Center.
- **class `UiManager`** — Routes ImGui `ui_action` events back to Python surfaces and cleans up on hot-reload.
  - `clear_all(self) -> 'None'`
  - `clear_owner(self, owner: 'str') -> 'int'`
  - `list_surfaces(self) -> 'list[dict[str, Any]]'`
  - `reset_page(self, surface_id: 'str') -> 'None'` — The button "Back to defaults" of the Control Center.
- **class `UiSurface`** — Declarative ImGui surface synchronized with C++ `CustomUiManager`.
  - `bind_storage(self, storage: 'ScopedStorage', *, prefix: 'str' = '') -> 'UiSurface'` — Bind `ScopedStorage` to persist and restore widget states automatically.
  - `button(self, widget_id: 'str', label: 'str', *, width: 'float' = 0.0, height: 'float' = 0.0, on_click: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `checkbox(self, widget_id: 'str', label: 'str', value: 'bool' = False, *, on_change: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `clear_widgets(self) -> 'UiSurface'`
  - `collapsing_header(self, label: 'str', *, default_open: 'bool' = True, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `colored_text(self, text: 'str', color: 'Sequence[float]' = (1.0, 1.0, 1.0, 1.0), *, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `combo(self, widget_id: 'str', label: 'str', options: 'Sequence[str]', index: 'int' = 0, *, width: 'float' = 0.0, on_change: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `destroy(self) -> 'bool'`
  - `get_widget_value(self, widget_id: 'str', default: 'Any' = None) -> 'Any'`
  - `hide(self) -> 'bool'`
  - `input_text(self, widget_id: 'str', label: 'str', value: 'str' = '', *, width: 'float' = 0.0, on_change: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `progress_bar(self, fraction: 'float', *, overlay_text: 'str' = '', width: 'float' = 0.0, height: 'float' = 0.0, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `render(self) -> 'bool'`
  - `reset(self) -> 'UiSurface'` — Put every setting back to the value the script gave it, as if the player had done it.
  - `same_line(self, *, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `separator(self, *, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `set_widget_value(self, widget_id: 'str', value: 'Any') -> 'bool'`
  - `show(self) -> 'bool'`
  - `slider_float(self, widget_id: 'str', label: 'str', value: 'float', min_val: 'float', max_val: 'float', *, fmt: 'str' = '%.2f', width: 'float' = 0.0, on_change: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `slider_int(self, widget_id: 'str', label: 'str', value: 'int', min_val: 'int', max_val: 'int', *, width: 'float' = 0.0, on_change: 'UiActionCallback | None' = None) -> 'UiSurface'`
  - `spacing(self, *, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `text(self, text: 'str', *, widget_id: 'str | None' = None) -> 'UiSurface'`
  - `to_dict(self) -> 'dict[str, Any]'`
  - `update(self) -> 'bool'` — Push the current declarative widget layout to the ImGui C++ layer.
- **class `UiWindow`** — Interactive standalone ImGui window toggleable independently from Control Center.
- `on_ui_action(*, surface_id: 'str | None' = None, widget_id: 'str | None' = None, priority: 'int' = 0, owner: 'str | None' = None) -> 'Callable[[EventHandler], EventHandler]'` — Decorator subscribing to interactive ImGui `ui_action` events.
- `ui_manager` — экземпляр `UiManager` (глобальный синглтон)

## `spf.witnesses`

- **class `Onlooker`** — An adult who is awake and minds their own life. `law` is the crime faction of their hold.
  - `looks_towards(self, pos: 'Vec3 | Sequence[float]', angle: 'float' = 100.0) -> 'bool'` — Whether the place is before them, within `angle` degrees to either side.
  - `owns(self, owner_form_id: 'int') -> 'bool'` — Whether a thing of this owner, an NPC or a faction, is theirs.
- `guards_near(law: 'int', radius: 'float' = 2500.0) -> 'list[Onlooker]'` — Guards of this hold (`law` is its crime faction) around the player, the nearest first.
- `onlookers(radius: 'float' = 2000.0, *, center: 'int' = 20) -> 'list[Onlooker] | None'` — People around `center` who could notice something, the nearest first.
- `who_sees_place(people: 'Sequence[Onlooker]', pos: 'Vec3 | Sequence[float]', *, within: 'float' = 600.0) -> 'list[Onlooker]'` — Those of `people` who have the place before their eyes, even when nothing stands there.
