# Changelog


## Unreleased
- **People drag the dead** (experimental): `await spf.drag_body(npc, body, place)`. The NPC takes the body by a hand or a foot and walks, the body trails behind; when it is caught, it goes through the obstacle for a moment. `start_body_drag`, `get_body_drag` and `stop_body_drag` for walks of your own.
- `get_ref_details(door).leads_to_pos`: where one stands after going through a load door, always on a floor.
- `place_at_me` with the base of a living guard or bandit (`0xFF...`, made by the game for that one NPC) returns `None`, or takes the NPC it was made from when the game remembers it. Before, the spawned one could crash the game when a save was loaded.
- `reach_for` moves the arm: before, the bones were turned at a moment when the game took no notice.
- **Witnesses:** `spf.onlookers`, `spf.who_sees_place`, `spf.guards_near`: who is around, whose a thing is, who sees the player or an empty place on a table.
- **Clones outlive a restart of the game by default:** `[Forms] persistent_clones` is on in a new `SkyrimPythonFramework.ini`. If you keep your old one, change the line there.
- **`deploy.bat`**: one command builds SPF, packs the archive for players and puts the same files into a mod folder.
- **The archive holds no scripts.** Auto Heal and Starter Spells are in `examples/` of the repository; `--with-examples` puts them in.
- The examples speak English; Come Here and Clone Lab have a Russian translation.
- **All documents come with the mod.** A release, a deploy into a mod folder and the post-build deploy of CMake bring the same set: guides, technical documents, both READMEs. `python -m tools.package_release --docs-only DIR` copies only them.
- A deploy into a mod folder keeps the `SkyrimPythonFramework.ini` that is there; `--overwrite-ini` replaces it.
- New document: [the activity dispatcher](ACTIVITY_DISPATCHER_EN.md), how things to do find their people.
- **Setup by your AI.** `AI_SETUP.md`: give it to Claude Code, Codex or Cursor, and it checks what is missing, installs SPF, connects itself, installs the skills and tests the connection.
- `spf.show_subtitle`: a line leaves the screen when its time is over, and a second line of the same speaker replaces the first. Before, the first one stayed.
- `spf.show_subtitle("Voice", "...")`: any name instead of an NPC. `HudPanel(font_size=...)`: larger or smaller letters.
- **Lines said aloud.** `await spf.narrate("...", who="Claude")` shows a subtitle and says it with a voice of Windows that reads the language of the text: no network, nothing to install. Under a menu the line becomes a plate. `spf.voices()` lists the voices, `sound=` plays a wav file of yours, `spf.stop_narration()` ends the line.
- `spf.quiet_npcs(seconds)`: NPCs without voices and subtitles for a while; the player's settings come back by themselves.
- **AI Assistant:** `spf_say` can write in the corner, as a subtitle, or say it aloud (`way`). The voice, its volume and a switch are on the tab.
- **Talk to your AI.** Hold `]`, speak, let go: the words become text and go to the AI, in any language, and it is told to answer in the same one, aloud. Recognition runs on this computer with Whisper, which one button of the AI Assistant tab downloads: a quick one for any computer (68 MB) or an accurate one for NVIDIA cards (1.2 GB). The key is changed on the Settings tab; `]`, `[`, `;` and other such keys can now be chosen for every hotkey.
- **Subtitles and windows of the game are touched at a safe moment.** Before, `show_subtitle`, `narrate` and the calls of `spf.player` that work with menus could write into the HUD while another thread of the game was reading it, which could crash or hang the game later.
- A script written by the AI (`spf_script`) starts once. Before, it was started again three seconds later, in the middle of what it was doing.
- `player.go` with a small `reach` counts as arrived when nobody could stand nearer, up to 50 units, instead of "no way".
- **Voices of your own program.** A generator of speech in `%LOCALAPPDATA%\TheElderPythonScrolls\voices\<name>` with a `voices.json` puts its voices into the list of the AI Assistant tab and `spf.voices()`. While it is not ready, or fails, a voice of Windows speaks. SPF brings no such program.
- **Is an NPC busy?** `get_npc_ai_state(npc).activity` and `.busy`: SPF reads what the package does and tells everyday life (sandbox, sitting, guarding) from business (escort, errand, talk). `borrow_npcs(npc, idle_only=True)` leaves the busy alone.
- **Journeys tell sooner and more.** `npc_travel_end` has two new results: `blocked` (3 seconds instead of 20; `blocker_id` names the person in the way) and `overruled` (another package won over the order; `package` tells which and from what plugin). `go_to` waits for a person in the way and tries once more.
- **Promised places.** `reserve_place`, `unreserve_place`, `reserved_for`, `places_of`: two scripts, or two NPCs of one script, no longer walk to the same chair. `is_seat_free`, `find_seats` and `sit_on` respect it.
- **A forgotten requirement is told.** When a script loads, SPF compares its code with `uses_mods` and warns in the module log about a mod it uses but does not name: Papyrus extenders, functions of `spf` that need them, plugin files.
- AI Assistant: while the game is loading for long, or after it was closed, the AI gets "Skyrim is loading" or "not running" again instead of `No module named '_ctypes'`: two files of Python were missing in its folder.

## [0.2.0] - 2026-12-29 — The Elder Python Scrolls
- **Skills with one button.** "Install the skills" on the AI Assistant tab puts them where Claude Code, Codex and Cursor look for them, and updates them later; a zip for Claude Desktop is beside it.
- **Documents in the archive** (`SKSE\Plugins\SkyrimPythonFramework\docs`), a new README in English and Russian, and a short page about Papyrus with an example to compile: `PAPYRUS_EN.md`.
- The archive has two examples, both off and without hotkeys: Auto Heal and Starter Spells. The others stay in the repository.
- **Write to the AI without leaving the game.** Shift+F6 opens a small window: write, press Enter, and the AI gets the line with its next answer. The window shows what was read and what the AI says, and its red button ends everything the AI is doing at once. The AI walks on while you write. The key is changed on the Settings tab, the window is turned off on the AI Assistant tab. `spf_wait` ends when the player writes; scripts get the event `player_wrote`.
- **AI Assistant: building by words.** "Put a candle and two mugs on the counter", "two barrels at the wall", "a stool at the fire, facing it". `spf_build_find` looks for things with their sizes, `spf_build_place` finds level and free places that block no way or door, `spf_build_change` moves, turns, replaces and undoes a whole step, `spf_build_done` shows before and after on one picture, saves the work as a Krypton project or a mod of its own, or takes it all away. A table, chairs around it and a plate before each go into one call. Pictures and shelves hang on walls, fences follow a slope, and things placed before are named `w1`, `w2`. Several works can be kept and opened again. Needs the mod Krypton 1.16. Scripts get `spf.find_objects` and `spf.get_object`.
- **Building by words: circles, sounds, effects.** Things stand `around` a fire or a table with their fronts to the middle; `sound` and `vfx` go with a thing like `light`, so "a burning, crackling campfire with logs around it" is one call and one undo. Refusals tell the size of the table top or wall, the largest free place and what was asked. `light: {}` gives the usual light, as described.
- **Building by words: laying a table anew.** `spf_build_change clear` hides what the game has on a table, a counter or a shelf (`on`), or named things (`refs`); `except` leaves some, `dry` only tells. Quest things, full containers, doors and what the player dropped or placed stay, and the answer says so. Undo and drop bring all back, a kept project or a mod keeps it hidden. A thing for the `wall` stays near what was named, covers no decoration when there is another place, and tells when the wall is far. Things of one step that stand far apart get pictures of their own. `find_objects` puts things over 10 m last unless they were asked for. The last free place on a full table is used, also when it is tight. `drop` takes away a work that was kept or exported only when its `project` is named, and a refused first step of a new project leaves no other work open. Things the player has added to its project, or not saved yet, are neither deleted with a work nor taken into its mod.
- A click in the menu of SPF or in the small window for the AI no longer selects a thing under it in Krypton (1.17.2 or later).
- `get_recent_sounds`: a sound that loops counts as playing until it is stopped, not only for its first round.
- **Skills for Claude** in the folder of the mod: `skyrim-control` (playing, NPCs, scripts) and `skyrim-mod-testing` (checking mods in the game). See `CONNECT_AI_EN.md`.
- AI Assistant: during a long loading screen an action waits for the game instead of saying that Skyrim is not running.
- **A sense of space without pictures.** `spf.survey` draws a plan of any place as text: heights, walls, drops and what stands there. `spf.body_fits` tells whether a person can stand, sit or lean in a place, and if not, which part of the body is in what.
- **Things in each other.** `spf.find_overlaps`, `spf.overlaps_near` and `spf.body_overlaps` compare the real collision shapes and tell what is in what and how deep; `spf.show_overlaps` shows it in the game with colours and red frames. `spf.highlight` paints any thing for some seconds.
- **Free seats.** `spf.is_seat_free` and `spf.users_of`; `sit_on` in a scene says "occupied" at once instead of "stuck" after 20 seconds.
- **What has changed here?** `spf.take_scene` and `scene.changes()` tell it in words. `spf.post_sentry` notices people who fall out of the world, stand over nothing, walk on the spot or are frozen, and standstills of the game.
- **`player.strike`: come up to a thing and hit it.** Finds where to stand and what to aim at. `spf_fight` with `strike` or `power` does it for things and tells what changed around.
- **What no picture shows.** `spf.get_origin` (which plugin placed a thing, which wins, swapped by Base Object Swapper or not), `get_links`, `describe_navmesh`, `describe_way`, `get_view`, `find_watchers`, `get_lights`, `get_sound_sources`, `find_sound_files`. The AI assistant has them in one action, `spf_inspect`.
- **AI Assistant: `spf_npc` directs an NPC** by a list of steps: go, sit, eat, drink, read, play, look, face, mood, wait. It finds a free seat by itself and lets the NPC go back afterwards. Scripts get `spf.find_seats`.
- **What a script stores in `game_saving` gets into that save.** The game now waits until the handlers are done, 0.3 s at most, also for autosaves and quicksaves; before, it wrote the save at once and the data were lost. A save without such scripts does not wait.
- **AI Assistant: senses.** `spf_film` shows several moments on one picture: the last seconds, or the coming ones with the view held on somebody. An attack or somebody who speaks to the player ends a walk and a wait, and is told first in the next answer. `spf_news` tells what is heard, from whom and from which side; `spf_status` what the body is against. `spf_look` with `windows` also shows what other mods draw over the game.
- `move_item` carries things between people, bodies and chests with their enchantment, tempering and name; `drop_item` lets anybody drop them, and `player.drop` works again.
- `list_vendors` and `vendor_takes`: every shop of the game and what it trades in. `InventoryItem` tells `value`, `is_quest` and `is_favorite`; `FormDetailsSnapshot` tells `armor_slots`.
- `spf.take_film`, `spf.keep_film`, `take_screenshot(window=True)`, `player.listen`, `player.touching`; `player.watch` notices blows aimed at the player and small things that are gone or new, `Happening.urgent`, `Watch.alarm`.
- Groups of scripts: a renamed or removed group no longer comes back after a restart. "Save as a mod" lets you choose the group that other players will see.
- **Saves are safer.** Clones of one save never take the place of things in another, and clones of armor no longer vanish when a save is loaded over another one. What a script changed on an NPC is put back even when the script was unloaded while the NPC was far away, and never on another NPC that got the same id.
- **A script that is unloaded gives everything back:** held keys and view, god mode, the speed and the settings of the game, `set_dont_move`, `enable_ai`, `set_can_detect`. Loading a save ends what belongs to the player.
- Cancelled tasks run all their `finally` blocks, as their own module. `together` raises when a part timed out or was cancelled.
- Names of old translated mods that are not in UTF-8 no longer make functions fail.
- `player.open_barter` no longer crashes game version 1.5.97. `[UI] enabled = false` turns off the menu only, not the answers of the game.
- `travel_to_ref` is undone like other orders. `CallPython` takes arguments by name.
- `spf.MOODS`, `spf.RAY_LAYERS`, `player.KEYS`; `spf.papyrus` is in the API reference.
- AI Assistant: Stop, Revoke and switching it off end everything the AI has started.
- **A new Control Center.** Four tabs instead of eight: Scripts, AI Assistant, Settings, For developers. A script has a card with its switch, description, settings, keys and log in one place. Beside the tabs you see whether everything works. The size of the menu can be changed, and it remembers its place.
- **Scripts can be translated:** `lang/<code>.json` next to the script, and `spf.tr("...")` for its own messages. Settings have "Back to defaults".
- **AI Assistant: your own Claude, Codex or Cursor plays Skyrim and writes scripts for it.** Connect a program with one button on the new tab of the Control Center, press Allow once in the game, and it connects by itself from then on. It sees the game with numbers on people and things, walks, talks, trades, fights, works in the SPF menu and creates scripts. The tab shows every action and stops it; a movement key does so too. See `CONNECT_AI_EN.md`.
- The Control Center starts in the language of the game until another is chosen.
- **21 more events:** `furniture_use`, `player_cell`, `location_changed`, `weather_changed`, `open_close`, `object_grabbed`, `npc_line`, `tracked_stat`, `item_crafted` and others. Scripts need not ask again and again.
- **The player sees better:** `player.keep_looking` / `focus` hold the view on a moving target, `ahead` tells what is in front, `marks` where things are on the screen, `until` waits for a condition. `attack` and `shoot` hold their target.
- **Walking by keys is wiser:** slows down before sharp bends, meets stairs from their foot, opens shut doors, lets people pass, goes round where there is room. "Arrived" no longer counts on another floor. `player.blocked` tells what is in the way.
- `player.appear` teleports to a free place next to something instead of into it; `player.free_spots` finds such places.
- `spf.cast_ray` / `cast_rays`: what a straight way meets first, for sight, things or a walking body.
- `choose` shows more than 128 options in pages; the window of UIExtensions lost the rest.
- `skill_up` tells the skill by the name that functions take (`OneHanded`), and `name` in the language of the game.
- `run_console` does not wait: commands that load a cell (`coc`) no longer look failed.
- `spf.facts`: `get_relations` (family), `get_vendor` (shop and hours), `get_combat_allies`, `get_ground_height`, settings of the game and the INI, `save_game` / `load_game`, `run_console`.
- `spf.extenders`: the best of the Papyrus extenders: `set_can_detect`, `set_can_be_detected`, `launch_arrow`, `launch_spell`, `conditions_met`, `choose`, `ask_text`.
- `ActorExtendedSnapshot.is_in_water`, `is_swimming`.
- **`spf.player`: scripts play for the player.** `go` (follows a moving target, steps around obstacles, passes doors), `look_at`, `look_around` (who and what is nearby, and on which side), `fight` (until the target is dead), `attack`, `shoot`, `block`, `shout`, `sneak`, `talk_to` with lines to choose, `loot` / `take` / `put`, `buy` / `sell` (also in the window of EleriumUI, with its SPF bridge), `use_item`, `drop`; `get_ui` tells which windows are open, `answer` presses a button of a message box; `set_game_speed`.
- `spf.player`: `watch` (what happened around the player), `about_me`, `find` and names in place of FormIDs. `go` passes several doors and finds long ways outdoors part by part. `attack`, `shoot`, `block` and `shout` return `True` only when the game confirms the act.
- `find_path` leads towards a goal that is not loaded yet, with the note "goal is not loaded".
- `spf.player`: `shoot` does not shoot through people; `go` starts counting obstacles anew after it got past one.
- `spf.player.go`: the game's AI leads the player, the keys take over where it gets stuck (`keys=True`: keys only). No more circles at speed; `find_path` returns a straight way instead of the middles of triangles.
- `travel_to` takes a `Vec3`.
- `stop_animation` ends animations of mods; `BorrowedNpc.perform` takes several names.
- `get_form_details(...).consume_as`: food, drink, potion or poison, in any language of the game.
- Under Mod Organizer 2 a file added to a module while the game runs is found without a restart.
- Fix: `stable_key` of things placed in cells names the plugin they come from, not the last one that changes them; before, such a key could not be resolved.
- `FormDetailsSnapshot.model`, `get_game_language()`, `Batch.lookup_form_by_mod_and_id`.
- `WorldSnapshot.weather_kind`: snow, rain, cloudy or clear, for weather of mods too.
- `spf.get_stolen_items`, `spf.give_back_stolen`: things of others in a bag, their owners and their way back.
- `spf.show_subtitle`: words of an NPC without a voice, shown where the game shows speech.
- Scenes with `borrow_npcs` ask the game far less often and no longer drag when many scripts run.
- `spf.ask`: a question to the player in the game's own message box, with up to 10 buttons, in a column when they are many.
- Fix: `FormDetailsSnapshot.value` of food and potions was always 0.
- Fix: `steal_alarm` and `trespass_alarm` did nothing. Now witnesses react and guards come for the fine.
- `BorrowedNpc.go_to` returns when the NPC has stopped; before, up to 64 units too early.
- `ActorExtendedSnapshot.is_child`.
- `player.go(shake_off=True)` leaves enemies behind; long ways go on after a hitch.
- `reach_for` (experimental): an NPC stretches out an arm to a point, seated or standing, without any animation file.
- `WorldSnapshot.cell_owner_form_id`, `FactionRank.is_vendor`, `FormDetailsSnapshot.furniture_use`: find staff and seats in any inn, without keywords of other mods.
- Manifest field `uses_mods`: the mods a script uses, for the requirements when it is published.
- Guides: scripts for any game language.
- Animations of mods: `list_mod_animations`, `play_any_animation` with a fallback, several names in one `AnimStep`.
- `spf.papyrus` looks for `.psc` sources in the game's `Data`, not only in the framework's folder.
- `spf.player`: the view turns smoothly (`look(..., glide=)`), `go` and `look_at` no longer jerk it, and the path has no zigzag.
- Keys and mouse buttons for `spf.player` go through the core instead of SKSE's `Input` script: the player really swings, and the game window need not be active.
- Fixed a crash: calling a Papyrus global function that the script does not have. The call now fails with an error.
- `set_essential` and `set_protected` have the last word when an NPC is about to die: it stays alive with a tenth of its health.
- Fixed a crash: deleting an NPC right after spawning it. `delete_reference` now lets its model load and hides it first.
- A query that timed out no longer runs later, so `place_at_me` cannot leave an NPC that no script knows about.
- **The library reloads itself**: edits in `lib/spf` apply in the running game, and a version that fails to start is rolled back.
- Hot reload: a module folder may be named differently from its `id`; changing the `id` unloads the old module; deleting a folder that was added while the game runs unloads its module.
- **`use_magic(npc, spell, target)`**: an NPC casts with its hands until released, no ESP needed. In `borrow_npcs` scenes `await a.cast(spell, target)` casts once. New event `spell_cast`.
- **`use_weapon(npc, target, ranged=...)`**: an NPC strikes or shoots at anything until released, without a fight.
- `set_essential` and `set_protected` now hold on spawned and templated NPCs. The game rewrote the flag from the base NPC on every update, so such an NPC died.
- **Orders for the player**: `travel_to`, `use_furniture`, `follow_actor`, `wander`, `use_magic` and `borrow_npcs` accept the player, whom the AI drives meanwhile. Any movement key takes control back.
- `get_ref_details().leads_to_form_id`: the door on the other side of a load door.
- `borrow_npcs` refuses an NPC only when it is being moved by somebody; `block_combat` and the like no longer count as orders.
- `get_npc_ai_state().is_fleeing` is also True outside combat, for example after `initiate_flee`.
- `get_ref_details`: `has_start_position` is False for references created while playing. It used to be True with the point (0, 0, 0).
- **`spf.borrow_npcs`: scenes with NPCs.** Takes NPCs for one module at a time, offers `go_to`, `sit_on`, `face`, `look_at`, `mood`, `perform` and `say`, ends with `NpcInterrupted` when a fight, a dialogue or a quest scene begins, and puts everything back by itself. With it: `together`, `is_speaking`, `get_gaze`.
- Under Mod Organizer 2, a module folder created while the game runs is loaded a few seconds later, and its edits are followed. It used to need a game restart.
- **`spf.observe`: scripts see what happens in the game.** `get_active_clips` (animation files that play on an actor and how far they are), `get_node_positions` (head, hands, feet or any node of a model), `get_recent_sounds`, `find_path` and `get_navmesh`, `take_screenshot` (JPEG in `SPF_Screenshots` next to the SKSE logs, event `screenshot_saved`). Sounds and paths are adapted from X-Ray.
- `travel_to`, `use_furniture`, `follow_actor` and `wander` release an earlier `hold_position`, `turn_to` or `follow_with_offset` on the NPC, whoever gave it. The NPC used to stand still until the order timed out.
- `release_npc` no longer drops the controls that other modules hold on the NPC; `force=True` does.
- `play_sequence` works on seated NPCs (eating, drinking, reading at a table) and never throws them out of the chair.
- `play_sequence` waits for an actor that is still kneeling or lying down before it ends that pose.
- `use_furniture(npc, furniture)`: an NPC walks to the chosen chair, bed or workbench and uses it until released; ends with `npc_travel_end`.
- `stop_animation(npc)` ends any lasting animation, also kneeling, lying and cowering ones that ignore `IdleStop`; `play_sequence` uses it.
- `spf.Batch` reads `get_ref_details` and `get_npc_ai_state`.
- Automatic hot reload works under Mod Organizer 2: the real mod folders were taken for the virtual one and never watched.
- `turn_to(npc, target_or_point)`: an NPC turns smoothly to face something and stands; ends with the event `npc_turn_end`.
- `play_sequence` leads a standing NPC out of its earlier animation instead of failing with `refused`.
- `clear_furniture` really makes a sitting NPC stand up. It used to leave the NPC frozen in the sitting pose, unable to walk or play animations.
- `NpcAiState.scene_id`: the scene an NPC takes part in; orders do not work while it plays.
- `get_references_in_range` skips disabled (invisible) references, such as quest NPCs whose quest has not started; `include_disabled=True` returns them too. Inside `spf.Batch` its `base_form_types` filter was silently ignored; fixed.
- **Guard against a crash in NPC orders**: the game crashed in `wander` right after `follow_actor` because the NPC's current AI package had already been deleted. SPF's own packages can no longer be deleted by the game, a package that an NPC under an SPF order still runs is kept, and the log names who tried to delete it.
- **`spf.animation`: scripts hear animations.** `on_animation_event` / `wait_for_animation_event` (graph events such as `weaponSwing`, filtered natively by name and actor), `on_animation_command` (annotation `event.@SPF|name|args` calls a script), `play_animation` (tells whether the actor took it) and `play_sequence` (steps until an event or a time, returns the actor to normal when it breaks off). Hook point from Payload Interpreter.
- **License: SPF is now GPL-3.0-or-later** (was MIT). CommonLibSSE-NG, linked into both DLLs, is GPL-3 (the old audit was wrong), and the new NPC control uses GPL code. Credits and license texts: `THIRD_PARTY_NOTICES.md`; both files ship in the package.
- **NPC orders without an ESP**: `travel_to` (reference, cell or point), `follow_actor`, `wander`, and the event `npc_travel_end` (`arrived`, `combat`, `stuck`, `timeout`, `lost`, `dead`, `cancelled`, `refused`). `PackageFactory` assembles a private AI package in memory from a vanilla one; saves never contain it.
- **`spf.npc_control`: reversible NPC control**, built on techniques from PKID, Horde and APMF. `override_package`, `set/insert/remove_npc_package`, `hold_position`, `follow_with_offset`, `pin_combat_target`, `block_combat`, `deny_combat_actions`, `force_sneak`, `set_voice_type`, `set_npc_home`, `override_actor_values`, `release_npc`; queries `get_npc_ai_state`, `get_npc_packages`, `npc_control_support`. Each change belongs to the calling module and is undone when it unloads; changes that got into a save are undone after loading it (cosave record `SPFN`).
- Control Center: **Module Log** window (Log button per module; also an SMF page): the module's own `spf.log_*` / `print` lines, every event its handlers received (one compact line, form IDs in hex), its errors / timeouts / quarantine and load, reload and rollback notes. 1000 lines per module, filters by kind and text, pause, follow, copy.
- Control Center: **Delete** a module (with confirmation): unloads it and moves its folder to the Recycle Bin; under MO2 the real folder in the mod is removed. Its Control Center settings are forgotten.
- Hot reload works under Mod Organizer 2: the watcher resolves each module's real folder (USVFS) and polls it directly; edits made in `mods\<mod>\PythonScripts` used to go unnoticed.
- Hot reload waits until a file is quiet (`debounce_ms` default 3000, 500–10000), and a saved version that fails to start (syntax error or exception at load / `on_load`) rolls back to the version that was running instead of leaving the module dead or quarantined ("Active (old version)").
- Events `projectile_impact` / `projectile_expired`: native per-frame projectile watcher (game thread, only while subscribed) reports the frame a projectile first hits, with impact point, target, previous-frame position and launch origin; replaces polling `get_projectiles()` from scripts.
- Docs: added English translation of the scripting guide (docs/SCRIPTING_GUIDE_EN.md) with cross-links to docs/SCRIPTING_GUIDE.md.
- UI: every Control Center tab is also shown in SKSE Menu Framework (section "Python Scrolls") when it is installed.
- Docs: SCRIPTING_GUIDE covers get_camera, get_projectiles, base_form_types, start_pos, travel_to_ref, SMF and Papyrus-faithful mutation semantics.
- `spf.get_projectiles(shooter_id=0, max_results=16)` -> `ProjectileSnapshot` list: projectiles in flight (arrows, spell missiles...) with position, velocity, flight time and, once they hit, the engine's impact point and the hit reference.
- `spf.get_camera()` -> `CameraSnapshot(pos, forward, first_person)`: the player camera's world position and view direction, to aim rays where the player looks (also in third person).
- `get_references_in_range(..., base_form_types=[...])` filters by base object type natively,
  before the 256-result cap (in towns the nearest 256 refs are mostly statics, so items were missed).
- `get_ref_details` adds `has_start_position`, `start_pos`, `start_angle` (radians): where the plugin
  placed the reference (ExtraStartingPosition). False for runtime-created refs.
- `spf.travel_to_ref(actor, target, radius=, speed=)` / `spf.clear_travel_package(actor)`: a
  runtime-created temp Travel package. Unlike `Actor.PathToReference` it overrides the NPC's own
  schedule (sandbox/eat/wander) and gets them out of furniture.
- AE 1.6.x: `get_actor_extended` no longer crashes (`Actor::IsInBleedout` has no AE address).
- `spf.off`/`bus.unsubscribe` now remove bound methods; behaviours with `form_types` match placed
  items by their base type (`FormDetailsSnapshot.base_form_type`); `get_references_in_range` scans
  the whole radius before taking the nearest N (it used to stop early and could miss the nearest).
- UI: re-rendering a window no longer adds duplicate `ui_action` listeners (one click ran its
  callback many times). `NearbyRefSnapshot.base_form_type` gives the base object type (ALCH, INGR...).
- Control Center hotkey can be changed in the panel (Registered Hotkeys → Change); saved to
  `ui_settings.json`, overrides `toggle_vk` from the INI. "Reset to default" returns to the INI value.

- Python modules moved to `Data/PythonScripts/<module>/` (was `SKSE/Plugins/SkyrimPythonFramework/scripts`),
  so a script mod is just `MyMod/PythonScripts/my_module/`. `module_settings.json` stays in the plugin folder.
- `kill_actor` uses `KillImpl` (ragdoll, death event) instead of `KillImmediate` (body froze standing).
- Full `GameApi` / `FormJournal` / `GameThreadDispatcher` audit fixes aligning engine calls with vanilla Papyrus / SKSE / `po3_PapyrusExtender`:
  - `ModActorValue` modifies `kPermanent`; `AddItem`/`RemoveItem` honor `silent` HUD messages, `IsInventoryObject()`, `TESLevItem`, and `BGSListForm`; `EquipItem`/`UnequipItem` add missing items, equip full ammo stacks, check `!IsDead()`/`IsInventoryObject()`, and strip `kCannotWear`.
  - `CastSpell`/`DispelSpell` guard unresolved target/caster handles, permanent spells, and detached cells, calling `InterruptCast(false)` before `CastSpellImmediate`.
  - `SetPosition`/`SetAngle`/`MoveTo` route through atomic `MoveTo_Impl` with `CanBeMoved()` and dead-player guards; `PlaceAtMe` validates parent cell/worldspace and resolves `TESLevCharacter`/`TESLevItem`.
  - `SetActivationBlocked` sets `kGameOnlyExtra`; `SetEssential`/`SetProtected` enforce mutual exclusion, use `SetFlagBit`, and only mutate shared base `TESNPC` when unique; `StartCombat`/`StopCombat`/`EvaluatePackage`/`StopQuest` add vanilla checks and `stoppedCombat`.
  - NPC support for `AddPerk`/`RemovePerk` (`TESNPC` + `perkEntries`), full player `UnlockWord` (`SetPlayerKnows(true)` + matching shouts), `ResurrectActor` `StartsDead`/`Get3D()` guards, `TESSound` resolution in `PlaySound`, `SetDontMove` (`kRestrained`/`kAlive` + `StopMoving`), `SetPlayerTeammate` (`teammateCount`), `SetAlpha` (`HighProcessData` + `UpdateAlpha`), `SetLock` (`SetOpenState` + `AddLock` + `UpdateCrosshairs`), live `SetRefCollision` (character controller / collision layer), `AddSkillExperience` skill-range validation, and 3D/dead/player guards across `GameApiAi`.
  - `FormJournal`: generalized `FixupClonedForm` across `WEAP`/`AMMO`/`BOOK`/`MISC`/`LIGH` (`CopyComponent` + type data) in both `Apply` and `PreloadClonesFromCosave`.
  - `GameThreadDispatcher`: reject/skip `sessionBound` tasks outside an active game session (`EmitGameLoaded` runs non-session-bound).
- Added disabled-by-default `examples/api_smoke_test` module (`Shift+F9`, `Tests & Debug`) for in-game verification of `GameApi` fixes.
- Display name is now **The Elder Python Scrolls** (DLL, folder and `spf` package names unchanged).
- Control Center modules tab: per-module enable checkbox (applied instantly, saved in
  `module_settings.json`, overrides the manifest), user categories (add / rename / reorder /
  delete, Enable all / Disable all per category), filter and sort. Manifests may suggest a
  `"category"`. Two default categories: "Gameplay", "Tests & Debug".
- Control Center is translatable: English by default, Russian included, language picker in the
  window corner (saved in `ui_settings.json`). Translations live in `lang/<code>.json`;
  `lang/en.json` is the template, `python -m tools.extract_ui_strings` refreshes it.
- Module hotkeys can be changed in the Modules tab (click a combo): the remap is saved in
  `module_settings.json` (`"hotkeys": {"118:S": "119:C"}`), applied by `on_hotkey` and the module
  reloads. Remapped combos are marked with `*`; "Reset to default" restores the script's key.
- Built-in script editor (Edit button): module files list, Ctrl+S save with `.bak` backup and
  atomic write, hot reload picks the change up, unsaved-changes guard; Esc no longer closes the
  panel or reverts the text while typing.
- Old Russian default category names are migrated to English.
- Modules load as packages: `from . import helpers` works and helper modules are private per module.
- Optional `[Forms] persistent_clones`; clones use reserved FormIDs FF3E0000-FF3FFFFF.
- Example/test modules are disabled by default (except `hello_player`); release includes `examples/`.
- `tools/package_release.py --source` writes a separate source archive (`git archive`).

## [0.1.3] - 2026-12-05
### Fixed (audit)
- Watchdog: no false interrupt when a new handler starts between checks; `ScriptTimeout` is re-raised if a script swallows it; a pending timeout never leaks past the guarded region; time spent waiting on the game thread (sync queries) no longer counts toward the handler limit; exception type refcount leak.
- `@papyrus.on_event("*")` now actually receives events. Papyrus event args are only read on the game thread; the filter check no longer allocates.
- `CallPython*`: the answer is retried until it is posted (never orphaned when the task queue is full); malformed results (bad form id, NaN, overflow) return defaults instead of hanging; max 1024 pending calls; forms/snapshots returned from Python become `{"form_id"}` so `CallPythonForm` works.
- FormJournal: clone editor ids are unregistered on revert; repeated edits are compacted per form/field; keyword edits store a load-order independent key; replay runs on the first frame and only after a successful load.
- `spf.remove_perk` export; new `spf.get_form_journal()`; a syntax error on reload no longer marks the still-running old version as quarantined; `on_unload` runs under the watchdog; helper modules from the script folder are reloaded too; console (REPL) input runs under the watchdog; `0` for an Object parameter is passed as `None`; `.psc` parser keeps `;`/`{}` and non-ASCII inside string defaults; snapshots/proxies can be passed as Papyrus arguments; async task steps count toward module stats; read batches are split into 256-op game-thread chunks; the worker never joins threads under the loader lock.
- Sandbox: a manifest can no longer grant itself `trusted` (new `[Security] trusted_modules` allow-list); `os.system`/`popen`/`startfile`/`spawn*`/`exec*`/`kill` are blocked below `trusted`; `__import__(name, {})` no longer bypasses the guard.
- Control Center: the title shows the configured hotkey; Papyrus Explorer describes scripts off the render hook; console input keeps focus after Run.
- Release packaging ships `Scripts/SPF_Bridge.pex`; versions aligned to 0.1.3; `.pyi` stubs regenerated (`tools/gen_stubs.py`).
- Bundled Python: `package_release --download-python` ships the pinned CPython 3.13.5 embeddable runtime unpacked (stdlib extracted to `python/Lib`, no nested archive, no `python.exe`); no system Python install required.
- Game-thread stall detection: a per-frame heartbeat makes sync queries fail fast (no 750 ms waits / log spam) while the game window is inactive, and pauses `pause_in_menus` timers meanwhile; one log line at stall start and on resume.
- Second audit fixes: invalid UTF-8 engine strings no longer throw (JSON dumps use replacement, event strings decode with U+FFFD, tick conversion and serialization callbacks are exception-safe); FileWatcher waits for cancelled I/O and never joins in its static destructor; watchdog region is entered/left atomically in C++ (`watchdog_call`) and a handled nested timeout re-arms the outer clock; callbacks and async steps run in their module's owner context (dynamic timers/listeners are cleaned up on reload); nested failures keep the quarantine streak.
- Lifecycle: New Game and failed loads clear session tasks/futures/behavior cache; a failed load no longer marks the session in-game and drops the failed cosave data; saving before the deferred replay keeps the form journal.
- FormJournal: pooled clones are refreshed from their template on reuse (no stats leaking between saves); load errors are logged. StorageEngine validates record sizes and write results.
- AI sync queries and native plugin commands pause the watchdog during game-thread waits; actor-value names are cached at data load instead of calling the engine from the worker.
- Hot reload: a broken manifest no longer blocks quarantine of the running module; Reload All keeps hotkeys of modules that roll back. Mechanic on_enable/on_disable run under the watchdog; one-shot mechanic timers are forgotten after firing; behavior metadata cache is bounded and invalidated on keyword edits; a failed on_attach is not cached.
- Papyrus: set_papyrus_property coerces to the declared property type; NaN/Infinity returned to CallPython become None; relative python_home resolves identically in both DLLs.
- Packaging: MO2 deploy copies SPF_Bridge.pex; release examples ship disabled (except hello_player); stubs no longer import private modules and declare singletons as annotations; sandbox error mentions [Security] trusted_modules.

### Added
- **Papyrus -> Python calls with a return value.** Latent natives on `SPF_Bridge`: `CallPython(fn, args)` (JSON result), `CallPythonString/Int/Float/Bool/Form`. The Papyrus caller waits like `Utility.Wait` while the export runs on the Python worker. Export functions with `@spf.papyrus_callable()` (name `<module>.<function>` or explicit). Coroutines are allowed. Unanswered calls return a default after 30 s.
- **FormJournal cosave persistence** (record `SPFJ`): `clone_form` and form edits (name, value, weight, keywords, weapon/armor/spell stats) are journaled and replayed after load; originals are restored on revert so edits no longer leak between saves. A `forms_restored` event reports `{applied, failed, clones}` (clones get new FormIDs after load).

### Changed
- **Events reach Python without JSON.** The worker builds a list of dicts straight from the C++ event snapshots via pybind (`runtime_loop.tick` still accepts a JSON string for tests/tools).
- **Timer-driven wakeups.** `tick()` returns the time until the nearest timer; the worker sleeps exactly that long (1 ms to 250 ms) instead of a fixed 50 ms poll. New events still wake it immediately.
- **Control Center "Dark Orange" theme**: charcoal panels, beveled gray controls, orange checkmarks/progress/slider knobs/tab overline, rounded corners.

## [0.1.2] - 2026-12-05
### Added (script safety)
- **Watchdog** (`Runtime/ScriptWatchdog`, `spf.guard`): every user callback (event handlers/predicates, timers, UI actions, async task steps, module `on_load`) runs inside a watched region; exceeding `[Security] handler_timeout_ms` (default 2000, 0 = off) raises `spf.guard.ScriptTimeout` (a `BaseException`) inside the script via `PyThreadState_SetAsyncExc`. Infinite loops no longer freeze every SPF script.
- **Quarantine**: a module is unloaded and marked *Quarantined* after `quarantine_error_streak` consecutive failures (default 10) or `quarantine_timeouts` watchdog timeouts (default 3). Saving the fixed script (hot reload) or pressing Reload re-enables it.
- **Per-module load stats** (calls / errors / timeouts / avg & max ms / total ms) in the Control Center *Modules* table, plus effective trust level.
- **`trust_level` is now enforced** (`spf.sandbox` import guard): `standard` blocks `ctypes`, `subprocess`, `multiprocessing`, `threading`/`_thread`, `winreg`, `_winapi`, `mmap`, `signal`, `importlib`, ...; `restricted` additionally blocks network and bulk-filesystem modules; `trusted` is unrestricted. `default_trust_level = trusted` disables the guard. This is a guard rail, not a security boundary.

### Fixed
- `trust_level` in `spf_module.json` was parsed but never applied.

## [0.1.1] - 2026-12-04
### Fixed (code audit)
- `GameThreadDispatcher::RunSyncQuery`: a query discarded on session change (`ClearSessionTasks` / stale generation) broke its promise and `future.get()` threw `std::future_error` into Python; now returns `None`.
- `PapyrusFuture`s could hang forever (lost VM callback, unloaded target) and were silently dropped on game load so done-callbacks never fired. Added a 30 s timeout (`expire_papyrus_futures`) and cancellation now resolves futures with an error.
- Papyrus calls packed arguments by JSON type only (`5` sent to a `Float` param, FormIDs as plain ints were rejected). Arguments are now coerced from the VM function signature; arity mismatches report a clear error.
- Removed the incorrect 128-element cap on native Papyrus arrays (the limit only applies to Papyrus source literals); cap is now 32767.
- Control Center: invalid JSON in "Emit Synthetic Event" silently sent an empty payload; now rejected with a diagnostic.
- REPL: namespace was recreated per command (variables lost) and `print()` output only reached the log.
- Docs: `PAPYRUS_INTEGRATION.md` described typed args as "planned"; tab/stub/example/test counts were inconsistent across docs.

### Added
- **Batched reads** (`spf.Batch`, `spf.read_many`, native `run_read_batch`): N reads execute in ONE game-thread task instead of N frame-bound round trips (~16 ms each at 60 FPS). 30 read ops supported; results converted exactly like the matching `spf.*` functions.
- **Papyrus event forwarding** (`PapyrusEventHook`, `spf.papyrus.on_event`): hooks `VirtualMachine::SendEvent`/`SendEventAll` (vtable 0x24/0x25) and forwards subscribed events — vanilla and custom events sent by other SKSE plugins (e.g. PO3 `OnActorKilled` after `PO3_Events_Form.RegisterForActorKilled`) — to Python as `papyrus:<event>` with converted arguments. No ESP or compiled receiver script; the native filter is synced automatically from EventBus subscriptions.
- `spf.papyrus`: universal interop with Papyrus natives of any SKSE plugin — `script()` / `bind()` proxies, `describe()` / `list_scripts()` VM introspection, `available_extensions()`, `.psc` parser with default values, and `generate_bindings()` typed module generator (+ `papyrus.pyi`).
- Native: `PapyrusBridge::DescribeScriptJson`, `ListLoadedScripts` (`_spf_native.describe_papyrus_script`, `list_papyrus_scripts`).
- Control Center: **Papyrus Explorer** tab (loaded scripts, known extensions, signatures, call with JSON args, results); Events tab filter + pause; Diagnostics level/text filters, Copy, Enter-to-run console with persistent namespace and awaited Papyrus results.

## [0.1.0] - 2026-12-04
### Added (GameApi v5 Universal ESP + Non-ESP Toolkit & Pure-Python `scared_of_shootings`)
- **Expanded Snapshots & New Value Structs (`GameApi.h`, `GameApi.cpp`, `spf.types`)**:
  - Extended `ActorSnapshot` (`base_form_id`, `attack_state`, `sit_sleep_state`, `weapon_state`, `life_state`, `is_weapon_drawn`, `is_running`, `is_sprinting`, `is_swimming`, `is_guard`, `is_player_teammate`, `is_essential`, `is_protected`), `ActorExtendedSnapshot` (AI/combat flags, `crime_faction_*`, equipped hand/ammo/shout IDs, `mount_form_id`, `commanding_actor_form_id`, `occupied_furniture_*`, `current_location_*`), `NearbyRefSnapshot` (`base_form_id`, `base_editor_id`, `is_disabled`, `is_locked`, `is_3d_loaded`), and `WorldSnapshot` (`is_interior`, `location_*`).
  - Added `RefDetailsSnapshot`, `CrimeGoldSnapshot`, `PlayerExtraSnapshot`, and `ATTACK_STATE_*` / `SIT_SLEEP_*` / `HEADTRACK_*` / `FACTION_REACTION_*` / `EXPRESSION_*` constants.
  - Added AI attributes (`aggression`, `confidence`, `morality`, `mood`, `assistance`, `mass`, `voicepoints`, `voicerate`, etc.) to `ParseActorValueName` fallback map.
- **`GameApi v5` (`GameApiAi.cpp`, `NativeBindingsAi.cpp`, `spf.actor_ai`, `spf._mock_ai`)**:
  - 12 GIL-free sync read queries: `has_line_of_sight`, `is_hostile_to_actor`, `get_relationship_rank` (`BGSRelationship::GetRelationship`), `get_faction_reaction`, `get_heading_angle`, `get_distance`, `has_magic_effect_with_keyword`, `get_ref_details`, `get_form_list`, `form_list_has_form`, `get_crime_gold`, `get_player_extra`.
  - 36 native mutations across AI/packages (`initiate_flee`, `set_run_once_package`, `put_created_package`, `end_interrupt_package`, `stop_alarm_on_actor`), headtracking (`set_headtrack_target`, `set_headtrack_position`, `clear_headtrack_target`), movement/weapons/flags (`draw_weapon`, `set_dont_move`, `stop_moving`, `enable_ai`, `set_player_teammate`, `set_actor_behavior_flags`, `set_alpha`), expressions/idles/combat (`set_expression`, `clear_expression_override`, `play_idle`, `stop_current_idle`, `clear_furniture`, `interrupt_cast`, `knock_explosion`, `knock_paralyze`, `create_detection_event`, `kill_actor`, `resurrect_actor`, `add_perk`, `remove_perk`, `add_shout`, `unlock_word`, `set_default_outfit`, `reset_inventory`, `end_dialogue`), crime/factions/quests (`mod_crime_gold`, `set_crime_gold`, `clear_all_crime_gold`, `player_pay_crime_gold`, `send_player_to_jail`, `set_faction_ally`, `set_faction_enemy`, `steal_alarm`, `trespass_alarm`, `clear_quest_alias` backed by `PapyrusBridge::DispatchMethodOnGameThreadHandle`), world refs/FormLists/audio/player (`activate_ref`, `set_lock`, `set_ref_owner`, `set_ref_collision`, `set_ref_display_name`, `move_to_nearest_navmesh`, `play_ref_animation`, `apply_effect_shader`, `apply_art_object`, `add_form_to_list`, `play_sound`, `add_skill_experience`, `set_god_mode`, `set_player_ai_driven`).
  - Added 6 `PapyrusBridge` convenience wrappers in `spf.actor_ai`: `say_topic`, `send_assault_alarm`, `set_relationship_rank`, `set_alert`, `set_look_at`, `clear_look_at`.
- **ESP-Free Example Port (`python/examples/scared_of_shootings`)**:
  - Rewrote *Scared of Shootings* (`Scared of Shootings.esp` + `scaredOfShootingsShootMgefScript.psc`) into a pure-Python SPF module with zero `.esp` dependency, using `player.attack_state == ATTACK_STATE_BOW_DRAWN`, vanilla dialogue topic `0x0003F501`, vanilla restrain/wounded furniture checks, all 4 Confidence escalation tiers, native `initiate_flee` + `FLEE_GRACE_SEC` continuity, `McmPage` settings, `lastActor` aim-reset fix, and cleanup on `bow_release`/`begin_sheathe`/`on_unload`.

### Added (Full Limitations Removal Upgrade — Async, Behaviors, Live Forms, HUD/MCM UI)
- **PapyrusBridge v3 & Zero-Cap Chunk Mailbox**:
  - Added `DispatchMethodCallByHandle` (`spf.call_papyrus_handle_method`), `{"vm_handle": ..., "class_name": ...}` packing (`spf.papyrus_handle`), and synchronous `GetPropertyJson`/`SetPropertyJson` (`spf.get_papyrus_property` / `spf.set_papyrus_property`) via `IVirtualMachine::FindBoundObject` + `GetPropertyValue`/`SetPropertyValue`.
  - Added thread-safe chunk mailbox (`PushMailboxChunk` / `GetMailboxChunks` / `ClearMailboxChunks`, cleared on save revert/pre-load), upgraded `SPF_Bridge.psc` with `EmitEventWithForm`, `PushChunk`, `GetChunkCount`, `GetChunk`, `ClearChunks`, and added Python helpers `papyrus_split_chunks`, `call_papyrus_chunked`, `papyrus_mailbox_write_json`, `papyrus_mailbox_read_json`, and `generate_papyrus_bridge_script`.
- **EventBridge v3**:
  - Upgraded `activeMask_` to `std::uint64_t` and added 8 subscription-gated native & SKSE event sinks: `actor_activate` (`TESActivateEvent`), `quest_stage` (`TESQuestStageEvent`), `lock_changed` (`TESLockChangedEvent`), `object_loaded` (`TESObjectLoadedEvent`), `fast_travel_end` (`TESFastTravelEndEvent`), `actor_action` (`SKSE::ActionEvent`), `crosshair_ref` (`SKSE::CrosshairRefEvent`), and `camera_state` (`SKSE::CameraEvent`).
- **GameApi v4 & Runtime Form Authoring**:
  - Direct native wrappers: `get_global_value`, `set_global_value`, `set_game_hour`, `set_time_scale`, `get_faction_rank`, `set_faction_rank`, `remove_from_faction`, `force_weather`, `release_weather_override`, `set_activation_blocked`, `set_essential`, `set_protected`.
  - Live runtime form cloning & editing: `clone_form` (`TESForm::CreateDuplicateForm` returning dynamic `0xFFxxxxxx` forms), `get_form_details` (`FormDetailsSnapshot` with keywords/weapon/armor/spell/NPC metadata), `set_form_name` (supports both `TESObjectREFR::SetDisplayName` and `TESFullName::SetFullName`), `set_form_value`, `set_form_weight`, `add_keyword_to_form`, `remove_keyword_from_form`, `edit_weapon`, `edit_armor`, and `edit_spell`.
- **UI::CustomUiManager & Declarative Python HUD/MCM/Windows (`spf.ui`)**:
  - Added thread-safe `UI::CustomUiManager` (no `RE::` or `ImGui` header coupling; tested offline in `spf_unit_tests`) and integrated into `ControlCenter::EndFrameHook` with click-through `HudPanel` overlays rendered even when `Shift+F5` is closed (without locking game controls), standalone `UiWindow` dialogs, and a new **Scripts UI / MCM** tab (`McmPage`) with automatic `ScopedStorage` persistence and owner cleanup on hot-reload.
- **Cooperative `async/await` Tasks & `FormBehavior` Virtual Scripts (`spf.tasks`, `spf.behaviors`)**:
  - Made `PapyrusFuture` awaitable (`__await__`) and added `TaskRunner` (`sleep`, `wait_for_event`, `spawn_task`, `@async_task`, plus automatic spawning of `async def` event/UI handlers and owner/session cancellation).
  - Added Zero-CK virtual script attachment engine (`FormBehavior`, `BehaviorState`, `@bind_behavior`) matching targets by `form_ids`, `stable_keys`, `editor_ids`, `keywords`, `form_types`, or custom predicates, auto-subscribing only to overridden hooks and persisting per-instance state via `stable_key`.
- **Tests & Examples**:
  - Added `TestCustomUiManager` and `TestHotkeyInput` to C++ `spf_unit_tests` (now 6 suites), expanded Python `test_api_mock.py` + added `test_advanced_features.py`, updated `.pyi` stubs (12 files), and added disabled-by-default `hud_mcm_behavior_demo` example.
- **Unified Input Pipeline & Hotkey Diagnostics (`UI::ControlCenter`, `HotkeyInput.h`)**:
  - Switched hotkey modifier resolution (`ResolveEffectiveModifiers`) to prefer Skyrim's DirectInput `BSWin32KeyboardDevice::IsPressed(...)` state + same-frame `InputEvent*` batch modifiers over bare `::GetAsyncKeyState`, preventing stuck Win32 `Alt`/`Ctrl` flags (after `Alt+Tab` or menu transitions) or Win32/DirectInput desync from breaking `Shift+F5`/`Shift+F6`/`Shift+F9`.
  - Replaced the conditional `FallbackInputSink` with an always-active, deduplicated 3-layer input pipeline: `ProcessInputQueue+0x7B` hook (with RAII `inQueueHookDepth_` guard) -> `SafetyInputSink` on `BSInputDeviceManager` (processes only when `ProcessInputQueueHook` was bypassed) -> `WndProcHook` fallback (fires only when DirectInput has been inactive >1.5 s).
  - Extracted pure DirectInput scancode-to-VK mapping into `include/UI/HotkeyInput.h` (including letters, digits, `Backspace`, arrows, `PgUp`/`PgDn`, numpad, and `0x80+` extended keys).
  - Added `VerifyHooksAtDataLoaded()`, one-shot hook/WndProc heartbeats, and rate-limited diagnostics for modifier discrepancies, open-menu blocks, and ignored watched keys (`uiToggleVk` and Python-registered hotkeys).

## [0.1.0] - 2026-12-03
### Added (P0 Foundation + P1 Core Functionality + P2 Extensibility SDK + P3 Packaging CLI)
- Created **Skyrim Python Framework (SPF)** from scratch following `consept.txt`.
- Built **Two-DLL SKSE64 Architecture** (`C++23`, `CommonLibSSE-NG` v16.12.0 SE 1.5.97 + AE 1.6.x, `/MD`, `vcpkg x64-windows-static-md`):
  - `SkyrimPythonFramework.dll` (`611,328` B) — pure-Win32 SKSE bootstrap proxy with zero `python313.dll` or `d3d11.dll` IAT imports.
  - `SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll` (`1,871,360` B) — core framework, `pybind11` 3.0.0 bridge, `Dear ImGui` 1.93.0 DX11 overlay, `CombatHook`, typed `PapyrusBridge`, `PluginRegistry`, and CPython 3.13.5 worker loop.
- **P1 Core**:
  - `CombatRuleEngine` + `CombatHook` (`HandleHealthDamage` vfunc `0x104`) with lock-free damage scaling/cancellation and recursion guard.
  - Expanded `GameApi` (`GetActorExtendedSnapshot`, `HasPerk`, `HasSpell`, `HasKeyword`, `GetDetectionLevel`, `GetReferencesInRange`, `AddSpell`, `RemoveSpell`, `CastSpell`, `DispelSpell`, `EquipItem`, `UnequipItem`, `EquipSpell`, `EquipShout`, `Get/SetGraphVariable*`, `SendAnimationEvent`).
  - Typed `PapyrusBridge` (`JsonFunctionArguments`, `SpfStackCallbackFunctor`, `DispatchStaticCallEx`, `DispatchMethodCall`) + `data/Source/Scripts/SPF_Bridge.psc`.
  - In-game ImGui DX11 `UI::ControlCenter` (`Shift+F5`) hooked via `PatchGuard::IsRelCallSite` on `BSGraphics::Renderer::End+0x9` + DirectInput `ProcessInputQueue` (`67315/68617+0x7B`) with QuickSave suppression and `@spf.on_hotkey` Python support; added `half_health_test` (`Shift+F6`).
  - Native C++ offline test runner `spf_unit_tests.exe` wired into `CTest` (`1/1` suite pass).
- **P2 Extensibility**:
  - C ABI v1 `include/SDK/SpfPluginApi.h` (`SPF_MSG_REQUEST_API`), `PluginRegistry`, optional plugin probes (`PapyrusExtenderSSE`, `PapyrusUtil`, `TrueHUD`), `spf.plugins` + automatic `.pyi` stub generator.
  - Python SDK upgrades: `StateMachine`, `StackCounter`, `ScopedStorage.migrate()`, `EventBus` predicates/throttling/history/stats, topological cascade hot-reload with syntax pre-compile rollback, and `combat_ward_mechanic` example.
- **P3 Tooling**:
  - Added `tools/package_release.py` generating MO2-ready folder, `.zip` archive (`1,176,164` B, `23` files), SHA-256 `manifest.json`, and `--deploy-mod-dir` / `--python-home` MO2 deployment (`meta.ini`, INI update, custom script preservation).
  - Verified `ruff check` (`0` errors) and `pytest` (`18/18` passed), plus live MO2 deployment into a Mod Organizer 2 profile.

### Added
- Owner-scoped cleanup across `ControlCenter` (`ClearHotkeysForOwner`) and `CombatRuleEngine` (`ClearOwnerRules`) when a module unloads, reloads, or is toggled off via `spf_module.json`.
- **GameApi v3 & Control Center Hotkeys UI**:
  - Native reference spawning & transform wrappers (`place_at_me` synchronous spawn returning `NearbyRefSnapshot`, `set_position` using `Actor::SetPosition(pos, true)` for actors, `set_angle`, `move_to` with offsets, `set_scale`, `set_disabled`, `delete_reference` with `0x14` Player guard), plus `translate_to` / `stop_translation` backed by `PapyrusBridge` v2.
  - Native AI & dialogue helpers (`evaluate_package` directly on `Actor`, `start_combat`, `stop_combat`, `is_in_dialogue_with_player`, `get_dialogue_speaker` via `RE::MenuTopicManager`), removing the ConsoleUtil dependency from `come_here`.
  - Native Quest & Alias inspection/control (`get_quest` -> `QuestSnapshot`, `is_quest_stage_done`, `get_quest_alias_ref`, `start_quest`, `stop_quest`, `reset_quest`, `force_ref_into_alias` by ID or case-insensitive alias name) + Papyrus-backed `set_quest_stage` and `set_quest_objective_displayed/completed/failed`.
  - Control Center **Modules & Mechanics** tab now shows per-module registered hotkeys and a **Registered Hotkeys** table with UI toggle conflict detection; exported `spf.list_registered_hotkeys()` (`HotkeyBindingInfo`).
- **PapyrusBridge + GameApi v2 Upgrade**:
  - `PapyrusBridge::DispatchMethodCall` fallback via `FindBoundObject` / `CreateObject2` + `ObjectBindPolicy::BindObject` + `DispatchMethodCall1` (choosing canonical derived native class when safe via `GetTypeIDForScriptObject` + `HandleIsType`), unlocking direct native Papyrus method invocation (`Actor.EvaluatePackage`, `ObjectReference.*`, `Quest.*`, etc.) even on unscripted objects.
  - Typed Papyrus array support (`Bool[]`, `Int[]`, `Float[]`, `String[]`, `Form[]`/`Actor[]`/`ObjectReference[]`/script arrays) on both input (`JsonFunctionArguments` auto-inference + `spf.papyrus_array()` / `spf.papyrus_form()`) and recursive output (`SpfStackCallbackFunctor` resolving both `vm_handle`, `type`, and `form_id`).
  - Bidirectional SKSE ModEvents: `spf.send_mod_event()` (`PapyrusBridge::SendModEvent` -> `SKSE::GetModCallbackEventSource()->SendEvent`) and `EventBridge` `SKSE::ModCallbackEvent` sink -> `"mod_event"` (`@spf.on_mod_event`).
  - Native `GameApi::GetCrosshairRef()` (`RE::CrosshairPickData` -> `spf.get_crosshair_ref()`), `EventBridge` `RE::MenuOpenCloseEvent` sink (`"menu_open_close"`), `EventBridge::IsGamePaused()` / `spf.is_game_paused()`, and `pause_in_menus=True` default for `spf.after()` / `spf.every()` / `Mechanic.after()` / `Mechanic.every()` with `PythonRuntime` `time.monotonic` clock alignment.
  - Optional `[Runtime] scripts_dir =` INI override in `SkyrimPythonFramework.ini` + `Paths::GetScriptsDir()` and `--scripts-dir` / `--use-vfs-scripts-dir` in `tools/package_release.py` so brand-new script folders hot-reload from real NTFS paths without restarting Skyrim to refresh MO2 USVFS.
- Subscription-filtered native event capture (`EventBridge::SetSubscribedEvents` atomic bitmask + `CombatHook` `pre_health_damage` gating) so unused Skyrim sinks perform zero JSON allocations.
- Dynamic `RE::ActorValueList::LookupActorValueByName` resolution supporting all engine `ActorValue`s, `Actor::GetActorValueMax` (`kTemporary` buff-aware) in `ActorSnapshot` & `ActorValueSnapshot.max`, and exported `spf.resolve_stable_key()` (`LookupFormByStableKey`).
- `FileWatcher` 500 ms `mtime` + size polling fallback alongside `ReadDirectoryChangesW` for reliable Hot Reload under MO2 USVFS.

### Fixed
- Deferred `game_loaded` and `new_game` Python lifecycle dispatch onto the first live `GameThreadDispatcher` tick, raised default `sync_query_timeout_ms` to `750`, and logged timed-out query tags in `RunSyncQuery` so `spf.get_player()` does not race save loading.
- Updated `ModuleManager` to track disabled module state accurately in `summarize_states()`, guard `ModuleManifest.from_file()` against malformed JSON during hot reload, block Python gameplay hotkeys during blocking Skyrim menus (`MainMenu`/`Inventory`/`Console`/modal menus), and clear pending `PapyrusFuture`s on `game_pre_load`.
- Fixed save-load CTD at `SkyrimPythonFrameworkCore.dll+0xAADE2` / `+0xAAFF8` in `OnSKSEMessage`: SKSE64 passes `kPostLoadGame` `bLoadedSuccessfully` directly as the `void*` `a_msg->data` value (`0x0`/`0x1`) while still setting `dataLen = 1`, so `a_msg->data` must never be dereferenced (`reinterpret_cast<std::uintptr_t>(a_msg->data) != 0`); added defensive `try/catch` + lifecycle logging in `src/main.cpp`.
- Hardened ImGui `ControlCenter` input & rendering: cleared stuck keys (`ClearInputKeys` on open/close transition + `WM_KEYUP`/`WM_SYSKEYUP` forwarding), probed actual DX11 RTV dimensions before `NewFrame()` for `SSEDisplayTweaks` / DLSS upscaling, skipped Python hotkeys while the Skyrim Console is open, and added hotkey registration/trigger diagnostic logs.
- Anchored `Paths::GetDataRootDir()` and `Paths::GetConfigPath()` to `SkyrimSE.exe`'s parent directory (`GetModuleFileNameW(nullptr) / Data`) so path resolution is independent of working directory under MO2 USVFS.
- Escaped Windows backslash replacement in `tools/package_release.py` (`deploy_to_mo2_mod` callable `re.sub` for `python_home`).
- Avoided MSVC `LNK1194` (`/DELAYLOAD:python313.dll` data import restriction) and CRT init `DllMain` hazards via Two-DLL Proxy + deferred `PyImport_AppendInittab`.
- Fixed `HotReload` stale `.pyc` cache collision on Windows (same-second + same-byte-length edits) by executing pre-compiled AST `CodeType` objects directly via `exec(code_obj, module.__dict__)`.
- Fixed `StorageEngine::IsGlobalScope` (`global:` prefix), extracted shared `Core::ToLowerAscii` (`StringUtils.h`), replaced `assert` in Release CTest with always-active `SPF_CHECK`, and isolated `pytest` from global `pytest_asyncio` via `pyproject.toml`.
