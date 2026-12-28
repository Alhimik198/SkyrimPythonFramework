# Observing: how to prove what happened

Compare **three sources**: what a query says, which events came, what is seen. A `True` alone proves nothing.

## Before and after, in words

```python
async with trial(0x14, 1200) as t:      # prelude.py; around the player or a FormID
    ...                                 # act, and wait until it has ended
print(t)                                # gone / new / moved / turned / died..., and alarms
```

Take this first: it costs a few lines where two pictures cost thousands of tokens. Alarms (`falls`, `no floor`, `walks on the spot`, `frozen`, `standstill`) are reasons to look, not proofs. Without the helper: `spf.take_scene`, `spf.post_sentry`.

## Pictures

- `spf_look`: numbers on people and things. `await spf.take_screenshot("name", 0, window=True)`: full size, with windows of mods; `window=False` leaves out everything drawn over the game by plugins. Exclusive full screen gives no window picture.
- Files go to `SPF_Screenshots` beside the SKSE logs. The same name replaces the picture; nothing deletes them.
- `await shot("name")` hides the assistant's own sign first: for pictures meant for people.
- Many views: take them all in one request, then look at one contact sheet (`sheet.py` of skyrim-mod-testing).
- Dark scene: `spf.set_game_hour(12)`, not a guess.

## Films

`spf_film target=<npc> zoom=2 seconds=3 frames=9`, or `await spf.take_film("name", 3, 9, ahead=True, zoom=2)` with `pl.keep_looking(npc)`. Up to 12 moments, each with its time. Without `ahead`: the past, 6 s at most, only while recording.

## Events

```python
with record("actor_hit", "actor_action") as got:      # prelude.py
    ...                                               # act, wait
print([(name, p.get("target_id")) for name, p in got])
```

Subscribe before the act. In a script the decorator `@spf.on("actor_hit")` does it; `spf.on` is not a plain function. Useful ones: `actor_hit combat_state actor_death actor_equip container_changed magic_effect_apply spell_cast menu_open_close mod_event actor_activate quest_stage actor_action furniture_use location_changed open_close npc_line npc_travel_end projectile_impact skill_up key_down game_loaded game_saving`. Fields: `spf_help` "event reference".

`mod_event` shows ModEvents of other plugins; `papyrus:<event>` those of the VM.

## Bodies, space, sounds

- `clips(npc)`, `spf.get_node_positions(npc, ["head", "WEAPON"])`, `spf.get_gaze(npc)`, `sit_sleep_state` (0 = standing).
- `spf.cast_ray(start, end, "sight"|"item"|"body"|"projectile")`: `.ref_id .pos .distance .normal`, false when free. `cast_rays` does many in a frame. Collision layer 57 is a body of the mod Precision.
- `spf.survey(point, 128, yaw=yaw)`, `print(s.text())`: a plan from above as text, exact where pictures are dark or the camera cannot get. Take it with a picture: the plan tells what and where, the picture how it looks. `step=8` for one spot (radius 64), 16 for a room. `::` is what cannot be reached from the middle: the inside of a wall or another room. It is the shape bodies collide with.
- `spf.body_fits(point, yaw, "stand"|"sit"|"lean_back"|"lean_on")`: `[]` when a person fits, else what is in which part of the body or which foot has nothing under it; None: no answer. `"sit"` takes the middle of the seat's surface, the others the floor. Check every marker of a mod with it, then look at the plan of those with faults.
- `spf.body_overlaps(point, yaw, pose)`: what is inside such a body and how deep, by real shapes instead of rays; it does not check support, so use it together with `body_fits`. `spf.find_overlaps(ref)` for one thing, `spf.overlaps_near(point, 300)` for things sunk into others or standing twice.
- `spf.show_overlaps(found, 20)`, then a picture: things in yellow and blue, red frames where they meet, seen through walls. `spf.highlight(refs, "red", 10)` when a picture must show which thing you mean.
- `spf.find_path`, `spf.get_navmesh(center, radius)`, `spf.get_ground_height(x, y)` (None indoors).
- Behind the picture, as text (`print` it; the action `spf_inspect` gives the same):
  - `spf.get_origin(ref)`: plugins in load order, the last wins; base form; swapped by Base Object Swapper or not. Take it first when a thing is wrong or in a wrong place: it names the mod to look into.
  - `spf.get_links(ref)`: a thing that is not there often hangs on an enable parent. Also linked references, activate parents, the other side of a door, scripts, aliases.
  - `spf.describe_navmesh(place, 1000)`, `spf.describe_way(a, b)`: where the way breaks and what stands there.
  - `spf.get_view(npc)`, `spf.find_watchers(0x14)`: cone, distance, what hides the player, detection. `notices` is the game's decision.
  - `spf.get_lights(place, 1500)`, `spf.get_sound_sources(place)`; `await spf.find_sound_files(spf.get_recent_sounds(8) or [])` names the files.
- `spf.get_recent_sounds(seconds, radius)`: the first call only begins to listen.
- `has_line_of_sight` and detection flip from second to second: poll for 1-2 s, the first answer about a pair is often "no".

## Numbers

- Take the median of several tries, and a control without the change.
- Before explaining a number check that the thing moved at all, stood free and was not in a menu, a fight or a scene.
- Frame times: `frames(5)`. See measuring.md of skyrim-mod-testing.
