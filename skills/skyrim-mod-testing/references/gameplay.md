# AI, animations, items, quests

- **Peaceful place, right hour, right people.** NPCs with a schedule, in a quest scene or in a fight do not show the mod's work. Inns in the evening, markets by day, `spf.get_npc_ai_state(npc).scene_id == 0`.
- **Two different places at least**, e.g. a town with stone and stairs, and a village with wood and a slope. What was tuned in one breaks in the other.
- **Raise the odds in memory only**: chance 1, cooldown short, range large. Then check once with the defaults: that is what players get.
- **Watch, do not only count.** For each case of the feature: who, where, distance to the target, `sit_sleep_state` or `clips()`, one picture from the side (`view(point, back=190, side=0.6, facing=yaw, name="case1")`), then a contact sheet. Judge: feet on the ground, no clipping, facing the right way, sensible place.
- A hunting loop finds rare cases while you do nothing:
  ```python
  SEEN = {}
  async def hunt(find, seconds):            # find() -> [(key, point, ref)]
      for _ in range(seconds):
          await nap(1)
          for key, point, ref in find():
              if key not in SEEN:
                  await nap(3); SEEN[key] = state(ref)
                  await view(point, back=190, name=f"case{len(SEEN)}"); print(key, SEEN[key], clips(ref)[:3])
  ```
  `find` is yours: take the places from the mod's data and match people to them, for example
  ```python
  def find(limit=60):                       # marks: [(id, (x, y, z))] from the mod's export or log
      who = [(r.form_id, (r.pos.x, r.pos.y, r.pos.z)) for r in spf.get_references_in_range(0x14, 3500, 60, actors_only=True) or []]
      return [(k, p, r) for k, p in marks for r, q in who if math.dist(p, q) < limit]
  ```
  Print the export's structure once before using it; option names are in the mod's INI or its source.
- **Did the mod do it, or the game?** NPCs sit, lean and wander by themselves. Tie each case to the mod's own counter, id or log line.
- **Combat:** open ground, spawned enemies, `brave()`, events `actor_hit`, `pre_health_damage`, `actor_action`. Compare damage with the mod off, same weapon, same target, several blows, same difficulty.
- **Animations:** `play_animation`, then `clips()` for the file name, then `spf_film` with `zoom`. T-pose or no motion: Nemesis/Pandora not run, or the wrong skeleton. Try first person, sitting, weapon drawn.
- **Items, perks, spells, recipes:** `lookup_form_by_mod_and_id`, `get_form_details`, give, use, compare actor values before and after; leveled lists by `place_at_me` or a container reset many times.
- **Quests, Papyrus:** `get_quest` for stage and aliases, `papyrus:<event>`, `get_papyrus_property`; script errors in `Documents\My Games\Skyrim Special Edition\Logs\Script\Papyrus.0.log` (needs `bEnableLogging=1`). Go through the stages by play at least once: `setstage` skips fragments that matter.
- **Saves:** save in the middle of the effect, load, look; remove the mod on a copy of the save, load.
- **Leftovers:** after the feature is switched off, are NPCs free, values back, objects gone?
