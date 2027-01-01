# NPCs and the world

Everything in `spf.npc_control` is undone by `spf.release_npc(npc)` and by itself when the owner unloads or a save is loaded.

## Orders

```python
spf.travel_to(npc, target_or_point, radius=96, speed=spf.TRAVEL_WALK, stay=False, timeout=120)
spf.use_furniture(npc, chair); spf.follow_actor(npc, 0x14, 128, 256); spf.wander(npc, radius=600)
spf.use_magic(npc, spell, target); spf.use_weapon(npc, target, ranged=False, damage=False)
spf.hold_position(npc); spf.turn_to(npc, 0x14); spf.follow_with_offset(npc, 0x14, x=120, y=-150)
spf.pin_combat_target(npc, enemy); spf.block_combat(npc, 30); spf.deny_combat_actions(npc, "melee", "shout")
spf.override_actor_values(npc, {"Aggression": 0, "SpeedMult": 130}); spf.force_sneak(npc)
```

- `travel_to` and `use_furniture` end with the event `npc_travel_end`: `arrived combat stuck timeout lost dead cancelled refused`. Subscribe before the order:
  ```python
  spf.travel_to(npc, chair, timeout=40)
  ev = await spf.wait_for_event("npc_travel_end", predicate=lambda e: e.payload["actor_id"] == npc, timeout=45)
  ```
- One order at a time; a new one replaces the old. They also work on the player (`0x14`).
- A chair found free a minute ago is taken now: `await spf.is_seat_free(chair)` right before the order. In a scene `await x.sit_on(chair)` does it and returns `occupied`; `use_furniture` ends with `stuck` after 20 s.
- Start your own coroutine with `spf.spawn_task(coro)`; `asyncio.ensure_future` never runs. At night people are in bed: look at `clips(npc)` before casting them.
- `spf.get_npc_ai_state(npc)`: `.controls` (somebody already holds it), `.scene_id` (non-zero: a quest scene, orders are ignored), `.in_combat`.
- `block_combat` lasts 10 s by default.
- "Why does this NPC stand still": print `get_npc_ai_state`, `get_actor_extended(npc)` (package, race, effects), `clips(npc)`, `sit_sleep_state`, `spf.find_path(npc, goal)`, then a film.

## Scenes

One NPC and plain steps: the action `spf_npc` (`npc`, `steps` of go, sit, eat, drink, read, play, look, face, mood, wait; `then` back or free). It finds the seat, checks, brings the NPC back. Several NPCs that answer each other, or conditions: code, as below. Free seats for code: `await spf.find_seats(npc, at_table=True)`.

`async with spf.borrow_npcs(a, b) as (x, y):` takes both or raises `NpcUnavailable` with a reason, and gives everything back. Inside: `await x.go_to(...)`, `x.look_at(y)`, `await x.face(...)`, `x.mood("happy")`, `await x.perform("IdleApplaud2")`, `await x.say([topics])`, `await x.cast(spell, target)`, `await x.wait(s)` (not `spf.sleep`), `await spf.together(...)`.

A long scene or a show (minutes, several people):

- Borrowed but without an order, an NPC still follows their own day and may walk home. Give `go_to` to a waiting place at once, then wait.
- Before each part check that everybody is there (`get_actor(id)`, distance to the place), and look at the results: `go_to` may say "refused". Bring who is missing, or skip the part.
- Rehearse once at the real tempo. A shortened rehearsal hides what needs minutes: schedules, the idle camera, expired orders.
- Other living scripts walk into the picture or open a window; turn them off for the scene and on again after it.
- `player.sneak` and `player.jump` are coroutines: `await` them.
- The names in `spf_run_python` are shared by all sessions: a loop started by an older copy of your code goes on until you stop it.

## Animations

- `spf.play_animation(npc, "IdleWave")`: True = accepted. Did it play: `clips(npc)` 0.3-0.7 s later. `spf.stop_animation(npc)`: up to 4 s from the ground.
- `await spf.play_sequence(npc, [spf.AnimStep("attackStart", until="HitFrame", seconds=3)])`.
- Standing gestures throw seated people off the chair. For them: `ChairEatingStart`, `ChairDrinkingStart`, `ChairReadingStart`.
- Names added by mods: `spf.list_mod_animations("part")`, `.ready=False` means Nemesis or Pandora was not run. Replacements (OAR, DAR) are played by the vanilla name.
- Graph: `spf.get_graph_var_bool/float/int`, `set_graph_var_*`, `send_animation_event`, `spf.on_animation_event("*", actor_id=...)` to find out the names.

## Spawning

`await dummy(base, point)`, `await puppet(base, point)` of the prelude, `await clean()` at the end. A bandit such as `0x39CF6` is hostile at once: `spf.block_combat` until the moment, then `release_npc` + `spf.start_combat`. A spawned NPC may carry its weapon in the bag: `spf.equip_item`. Neutral bases near towns: guards attack a dummy of a hostile faction. Never spawn from the `base_form_id` of a living guard or bandit (`0xFF...`): it belongs to that one NPC, and after a load the game crashes. Newer SPF refuses it.

## Reading

`spf.get_player()`, `get_actor(ref)`, `get_actor_extended`, `get_actor_value(ref, "OneHanded")`, `get_ref_details` (position, owner, lock, `leads_to_form_id` of a door), `get_references_in_range(at, radius, limit, actors_only=, base_form_types=[...])` (filter by type in towns: statics fill the 256 places), `get_inventory`, `get_quest`, `get_global_value`, `get_relations`, `get_vendor`, `list_vendors`, `get_crosshair_ref`, `lookup_form`, `lookup_form_by_editor_id`, `lookup_form_by_mod_and_id`.

Load-order proof: `lookup_form_by_mod_and_id("Mod.esp", 0x800)`, never a hard-coded `0x05000800`.

## Changing

- Things: `add_item remove_item equip_item move_item drop_item`. Tempered, enchanted and named things only through `move_item`.
- Actors: `restore_/damage_/mod_actor_value`, `cast_spell`, `add_spell`, `set_essential`, `kill_actor`, `resurrect_actor`, `knock_explosion`, `set_alpha`, `set_scale`.
- World: `set_game_hour(20)` (inns fill ~20 s later), `set_time_scale`, `force_weather(id)` / `release_weather_override()`, `set_disabled`, `set_lock`, `run_console("...")`.
- Forms: `edit_weapon`, `edit_armor`, `edit_spell`, `clone_form`: the journal reverts them between saves.
- Quests: `start_quest`, `set_quest_stage`, `force_ref_into_alias`...
- Crime: a fine set by `set_crime_gold` alone may be ignored by guards near by; the alarm is raised by `steal_alarm` / `trespass_alarm` with the right owner. Any fine, even 1 gold, brings guards within seconds: `spf.set_crime_gold(<hold faction>, 0)` after tests (Whiterun: `0x267EA`).

## Building

With the mod Krypton: find the thing (`spf_build_find`, English words too, better what cannot fall), then `spf_build_place` with a place in words: `on` a table, `against` a wall, `near` a thing with `face: "target"`, or `look`. The height, the free room and the ways of people are worked out; do not compute coordinates yourself.

- One call is one step; put what belongs together into one call. `dry: true` only tells where things would stand.
- A whole set in one call: a table `against` a wall or `near` something, chairs `near: "#1"` with `count` and `face: "target"`, plates `on: "#1"` with `by: "seats"`. `#1` is the first line of the call.
- Things placed by an earlier call are `w1`, `w2`... or their printed name: "two mugs on that table" is `on: "w1"`.
- Pictures and shelves: `wall: "nearest"` (or a thing at that wall) with `height`, the middle in cm above the floor. When the answer says the front is not known, look at the picture and turn it.
- Outdoors things may sink a little into sloping ground, and rows follow it piece by piece. "Out of the row" and refusals name the reason: too steep, or what stands there. Several pieces of a fence `near` something make a row across the way to it; `row` turns it.
- Big furniture goes `against` a wall; do not fall back to `at` in the middle of a room when a wall is full, say so instead.
- After `keep` or `mod` another `project` name begins new work; `open` goes back to an old one.
- To lay a table anew, first `spf_build_change` `do: "clear"`, `on:` the table (`dry: true` lists what would go, `except` leaves some, `refs` names single things, also on a wall). Then place the new things. Undo brings the old ones back.
- `wall` takes the nearest wall with free room, up to about 4 m away. Read the distance in the answer: for another wall give a point before it.
- Look at `spf_build_done show` (before and after) and judge by eye: right numbers can still look silly.
- A refusal says what is wrong ("only 2 of 3 have room: the top is 171x86 cm, largest free place 81x56 cm, asked 57x57 cm"): look for a thing of that `size`, or change the number, the thing or the place, do not repeat.
- A circle: `around` a thing, a point or `#1`, with `count` and maybe `radius` (units, from the middle). Fronts look to the middle, logs lie with the long side to it.
- `sound: "campfire"` and `vfx: "fire"` beside `light` belong to the thing: they move, vanish and come back with it. A whole fire in one call: `[{form_id: campfire, near: "player", light: {}, sound: "campfire", vfx: "fire"}, {form_id: log, count: 4, around: "#1"}]`. Things named `...Off` are cold and need `vfx: "fire"`; others burn and crackle already. Whether an attached sound plays: `spf.get_recent_sounds`, not `get_sound_sources`.
- Light on a thing appears some seconds after placing, up to 20 s after a load.
- `keep`, `mod` and `drop` only with the player's word. While the plugin of the mod is loaded, `drop` empties the project; it is deleted after the mod is off.

## Papyrus

Anything SPF lacks is probably in an installed extender:

```python
po3 = spf.papyrus.script("PO3_SKSEFunctions"); print(await po3.IsVIP(npc))
await spf.papyrus.bind(npc, "Actor").SetExpressionModifier(12, 0.8)
print(spf.papyrus.available_extensions())
```

Pass all arguments, defaults need the `.psc`. A call takes a few frames: for single acts, not for each tick. Changes made this way do not come back by themselves.
