# SPF Scripting Guide

> **Your own AI in the game.** Claude, Codex or Cursor can write and test scripts in a running Skyrim: [CONNECT_AI_EN.md](CONNECT_AI_EN.md).

*Also available in [Russian (Русская версия)](SCRIPTING_GUIDE.md).*

This guide explains how to write modules for The Elder Python Scrolls: from your first script to mechanics, UI, Papyrus interop, and data persistence. The full list of functions with exact signatures is in [API_REFERENCE.md](API_REFERENCE.md) (generated from code). For an overview of how the framework works, see the [README](https://github.com/Alhimik198/SkyrimPythonFramework).

Table of Contents:

1. [Quick Start](#1-quick-start)
2. [Module: Structure and Manifest](#2-module-structure-and-manifest)
3. [Module and Game Lifecycle](#3-module-and-game-lifecycle)
4. [The Core Rule: Threads and Time](#4-the-core-rule-threads-and-time)
5. [Events](#5-events)
6. [Hotkeys](#6-hotkeys)
7. [Timers](#7-timers)
8. [Async Tasks (async/await)](#8-async-tasks-asyncawait)
9. [Reading Game State](#9-reading-game-state)
10. [Modifying the World and Actors](#10-modifying-the-world-and-actors)
11. [Forms: Lookup, Clones, Edits](#11-forms-lookup-clones-edits)
12. [Data Storage](#12-data-storage)
13. [Mechanics (Mechanic)](#13-mechanics-mechanic)
14. [Form Behaviors (FormBehavior)](#14-form-behaviors-formbehavior)
15. [Combat Damage Rules](#15-combat-damage-rules)
16. [UI: HUD, Windows, MCM](#16-ui-hud-windows-mcm)
17. [Papyrus: Calls, Events, Exports](#17-papyrus-calls-events-exports)
18. [Batch Reads (Batch)](#18-batch-reads-batch)
19. [Errors, Watchdog, Quarantine](#19-errors-watchdog-quarantine)
20. [Security: trust_level](#20-security-trust_level)
21. [Hot Reload](#21-hot-reload)
22. [Debugging and Control Center](#22-debugging-and-control-center)
23. [Developing Outside the Game: IDE, Tests](#23-developing-outside-the-game-ide-tests)
24. [Performance](#24-performance)
25. [Common Mistakes](#25-common-mistakes)
26. [Event Reference](#26-event-reference)
27. [INI Settings](#27-ini-settings)

---

## 1. Quick Start

Modules live in `Data/PythonScripts/<module_id>/` (similar to Papyrus's `Data/Scripts`). In MO2, a script mod looks like `MyMod/PythonScripts/my_module/main.py`. No matter how many such mods are installed, MO2 merges them into one folder.

Create a `Data/PythonScripts/my_first/` folder and put two files in it.

`spf_module.json`:

```json
{
  "id": "my_first",
  "name": "My First Module",
  "version": "0.1.0",
  "entry": "main.py"
}
```

`main.py`:

```python
import spf


@spf.on("game_loaded")
def _greet(ev: spf.EventContext) -> None:
    player = spf.get_player()
    if player is not None:
        spf.show_notification(f"Hello, {player.name}! HP: {player.health:.0f}")


@spf.on_hotkey("F6", shift=True)
def _heal(_ev: spf.EventContext) -> None:
    spf.restore_actor_value(spf.PLAYER_FORM_ID, "Health", 50)
    spf.show_notification("+50 HP")


def on_load() -> None:
    spf.log_info("my_first loaded")
```

Launch the game and load a save: the greeting will appear, and Shift+F6 will heal the player. If the game is already running, save the file and the module will reload automatically (see [Section 21](#21-hot-reload)).

You can verify that the module loaded in the Control Center (Shift+F5), on the "Scripts" tab. Details are logged in `Documents/My Games/Skyrim Special Edition/SKSE/SkyrimPythonFramework.log`.

---

## 2. Module: Structure and Manifest

```
scripts/
  my_mod/
    spf_module.json     ← manifest (required)
    main.py             ← entry point (filename set in "entry")
    helpers.py          ← your helper files
    data/…              ← any module data
```

Manifest fields:

| Field | Required | Default | Description |
|---|---|---|---|
| `id` | yes | folder name | Unique module identifier. Used as resource owner, storage namespace, and Papyrus export prefix. ASCII letters, digits, and `_` only. |
| `name` | no | | Human-readable name. |
| `version` | no | | Module version (string). |
| `entry` | yes | | Entry-point file path relative to the module folder. |
| `trust_level` | no | `standard` | `standard`, `restricted`, or `trusted` (see [Section 20](#20-security-trust_level)). |
| `enabled` | no | `true` | `false` prevents the module from loading. |
| `reloadable` | no | `true` | Whether hot reload is allowed. |
| `description` | no | | Description shown in the Control Center. |
| `dependencies` | no | `[]` | List of module `id`s that must load first. |
| `category` | no | | Default group in the Control Center. It is created if the player has none of this name; the player's own choice wins. |
| `uses_mods` | no | `[]` | Mods of other authors the script uses: `name`, `url`, `required`, `note`. Shown in the module's description in the Control Center. |

**Mods of others.** Once you use an animation, a sound or an item of a mod, put the mod into `uses_mods`. When you publish, this list goes to the requirements on the mod page:

```json
"uses_mods": [
  {
    "name": "Immersive Interactions - Animated Actions",
    "url": "https://www.nexusmods.com/skyrimspecialedition/mods/47670",
    "required": false,
    "note": "AO_IdleKnock; without it IdleWave"
  }
]
```

Try to keep `required` at `false`: give a vanilla fallback, see [Animations of Other Mods](#animations-of-other-mods-step-by-step). The framework does not check whether the player has the mods.

**SPF reminds you of a forgotten mod.** When a script loads, SPF reads its code and writes a warning to the module log and `SkyrimPythonFramework.log` if `uses_mods` lacks a mod the script clearly uses:

```text
uses PapyrusUtil (StorageUtil), but uses_mods in spf_module.json does not name it
```

It sees classes of known Papyrus extenders (`PO3_SKSEFunctions`, `StorageUtil`, `UIExtensions`...), functions of `spf` that need a mod (`spf.choose`, `spf.launch_arrow`...), and plugin names like `"Name.esp"` when the list is empty. The script works as usual. Animations, sounds and names put together at run time are not seen: list those yourself.

**Helper files.** A module folder is a Python package. Import your own files using relative imports:

```python
from . import helpers                 # scripts/my_mod/helpers.py
from .combat.rules import apply_rules # scripts/my_mod/combat/rules.py (subfolder needs __init__.py)
```

- These submodules belong exclusively to your module: `helpers.py` in two different modules will not collide.
- Editing any file inside the module folder reloads the module together with all of its helper files.
- The module's `trust_level` also applies to helper files.
- Absolute imports (`import helpers`) also work (the module folder is temporarily added to `sys.path` during loading), but that puts the name into the shared namespace where it can collide with another module's file. Use relative imports.

**Module name inside Python.** `main.py` is loaded as the package `spf_mods.<id>`, and helper files as `spf_mods.<id>.<name>`. Do not import other modules directly: use events ([5](#5-events)) or Papyrus exports ([17](#17-papyrus-calls-events-exports)) to communicate between modules.

---

## 3. Module and Game Lifecycle

### Module Functions

| Function in `main.py` | When it is called |
|---|---|
| `on_load()` | Right after the module code executes: on startup and on every module reload. |
| `on_unload()` | Before unloading or reloading the module. Subscriptions, timers, and similar resources are cleaned up automatically; only release your own resources here (open files, external connections). |

Both functions are optional.

**Important:** modules are loaded during `data_loaded`, while the game is at the main menu. Neither the player nor the world exists yet in `on_load()`: `get_player()` returns `None`. Put anything that requires a loaded game inside a `game_loaded` or `new_game` handler.

### Lifecycle Events

| Event | When | Payload (`ev.payload`) |
|---|---|---|
| `data_loaded` | The game has loaded ESP/ESM plugins (main menu). Modules are usually loaded by then, so you rarely see this event in your own code. | — |
| `game_pre_load` | Save loading has started. | — |
| `game_loaded` | Save loaded, first frame in the world. The form journal has already been restored. | `success: bool` |
| `new_game` | A new game has started. | — |
| `game_saving` | Before writing a save. Last chance to put data into storage: the game waits for the handlers, but no longer than 0.3 s for all scripts together. Autosaves and quicksaves are written by a thread of their own, so a handler may read the game, put data into storage and use `set_global_value`, `set_game_setting`, `set_activation_blocked` and `set_time_scale`; other changes of the world happen right after the save, and `place_at_me`, questions about windows, rays and Papyrus give `None`. In an `async` handler, what comes after the first wait is too late for this save. | — |
| `forms_restored` | Form journal applied after load (before `game_loaded`). | `applied`, `failed`, `clones` (clone key → FormID) |

Typical pattern:

```python
import spf

_state = spf.get_save_storage()


@spf.on("game_loaded")
def _on_loaded(ev: spf.EventContext) -> None:
    if not ev.payload.get("success", True):
        return
    visits = int(_state.get("visits", 0)) + 1
    _state.set("visits", visits)
    spf.show_notification(f"Load #{visits} of this save")


@spf.on("new_game")
def _on_new_game(_ev: spf.EventContext) -> None:
    spf.log_info("New game: save storage is empty")
```

### Sessions

Every save load and every new game starts a new **session** (`ev.session_gen`, `spf.get_session_info()`). When the session changes, SPF:
- discards queued game-thread tasks from the previous session that have not run yet;
- cancels async tasks with `session_bound=True` (the default);
- clears save storage (`get_save_storage()`) and swaps in the loaded save's data;
- reverts form edits and applies the new save's form journal.

Event subscriptions, timers, and hotkeys live for as long as the module is loaded, not for a single session. If a timer should only run in a loaded game, manage that yourself (see [Section 7](#7-timers)).

---

## 4. The Core Rule: Threads and Time

This is the most important section. Understanding it prevents most issues.

### Your Code Does Not Run on the Game Thread

All handlers, timers, and coroutines execute on a **separate Python worker thread**. Therefore:

- **A slow script does not drop FPS.** Even 50 ms of computation does not stall the game (though it stalls other modules—see below).
- **Reading game state is a synchronous query.** `spf.get_player()` posts a task to the game thread and waits for the reply. Usually this takes less than one frame, but it is not free: dozens of back-to-back calls mean dozens of frames waiting. Use [Batch](#18-batch-reads-batch) for bulk reads.
- **Reads can return `None`.** This happens on timeout (`sync_query_timeout_ms`, 750 ms), during a loading screen, or when the game window is minimized (the game thread is paused). **Always check the result for `None`.**
- **Mutations execute asynchronously.** `spf.add_item(...)` queues an action and applies it on an upcoming frame. The function normally returns `True` when the action is accepted into the queue, not when it has finished executing. Reading the same value immediately after mutating it may still return the old value.

### One Worker Thread for Everyone

All modules share a single worker thread. While your handler is running, other modules wait. Rules that follow from this:

- handlers must finish quickly. Split long work into steps with `await spf.sleep(...)` ([Section 8](#8-async-tasks-asyncawait));
- never use `time.sleep()`: it freezes everyone. Use timers or `await spf.sleep()`;
- threads (`threading`) are blocked at `standard` trust level, for good reason: the Skyrim engine is not thread-safe, and the entire SDK is designed for one worker thread;
- a handler running longer than 2 seconds is interrupted by the watchdog ([Section 19](#19-errors-watchdog-quarantine)).

### Pauses and Menus

When the game is paused (menu or console open), timers and `spf.sleep()` with `pause_in_menus=True` (default) freeze. Events still arrive during pause: for example, `menu_open_close` fires right when paused. You can check the state with `spf.is_game_paused()`.

---

## 5. Events

### Subscribing

```python
import spf


@spf.on("actor_death")
def _on_death(ev: spf.EventContext) -> None:
    if ev.payload["killer_is_player"]:
        spf.show_notification("Another enemy defeated")
```

Parameters of `spf.on(event_name, *, priority=0, once=False, owner=None, predicate=None, throttle_sec=0.0)`:

| Parameter | Meaning |
|---|---|
| `priority` | Handlers with higher priority are called earlier. |
| `once` | Call once and unsubscribe. |
| `predicate` | Function `(ev) -> bool`. Handler runs only if it returns `True`. Handy for filtering. |
| `throttle_sec` | Do not invoke more often than once per N seconds. Extra events are dropped, not queued. |
| `owner` | Subscription owner. Defaults to the current module; usually omitted. |

```python
@spf.on(
    "actor_hit",
    predicate=lambda ev: ev.payload["target_is_player"] and ev.payload["is_power_attack"],
    throttle_sec=1.0,
)
def _ouch(ev: spf.EventContext) -> None:
    spf.show_notification("Power attack!")
```

### `EventContext` Object

| Field | Type | Description |
|---|---|---|
| `name` | `str` | Event name. |
| `source` | `str` | Source: `native` (game), `skse`, `input`, `papyrus`, `papyrus_vm`, `python`, `lifecycle`, etc. |
| `timestamp_ms` | `int` | Timestamp when the event occurred. |
| `session_gen` | `int` | Session generation in which the event occurred. |
| `payload` | `dict` | Event data (see [Section 26](#26-event-reference)). |

### Subscribing Without a Decorator & Unsubscribing

```python
from spf.events import bus

sub_id = bus.subscribe("combat_state", handler, priority=5)
spf.off(sub_id)       # by id
spf.off(handler)      # or by function
```

A module's subscriptions are removed automatically on unload and reload, including those created inside handlers and timers.

### Lazy Subscriptions

The C++ event source is enabled only while at least one module is subscribed to it. Subscribe only to what you need: subscribing to `actor_hit` in a large battle produces hundreds of events per second.

### Custom Events

Modules can communicate via events:

```python
# module A
spf.emit_event("quests.bounty_completed", {"target_id": 0x1A2B3, "reward": 500})

# module B
@spf.on("quests.bounty_completed")
def _reward(ev: spf.EventContext) -> None:
    spf.add_item(spf.PLAYER_FORM_ID, 0xF, ev.payload["reward"])   # 0xF is gold
```

Prefix event names with your module ID to avoid colliding with other modules.

SKSE ModEvents (sent by Papyrus scripts via `SendModEvent`):

```python
@spf.on_mod_event("MyQuest_Started")
def _on_mod(ev: spf.EventContext) -> None:
    spf.log_info(f"str={ev.payload['str_arg']} num={ev.payload['num_arg']}")
```

To send a ModEvent back to Papyrus: `spf.send_mod_event(...)` (see the API reference for the signature).

---

## 6. Hotkeys

```python
@spf.on_hotkey("F7", shift=True)
def _a(_ev): ...

@spf.on_hotkey("K", ctrl=True, alt=True, throttle_sec=0.5)
def _b(_ev): ...

@spf.on_hotkey(0x2D)          # Win32 VK code (Insert here)
def _c(_ev): ...
```

- Key names: `F1`…`F12`, `A`…`Z`, `0`…`9`, `ESC`, `SPACE`, `TAB`, `ENTER`, `INSERT`, `DELETE`, `HOME`, `END`. For other keys, pass the numeric VK code.
- `throttle_sec` defaults to 0.25 s to protect against key repeat when holding a key down.
- A registered combo is intercepted and **not passed to the game**. If you bind a key without modifiers (for example, plain `K`), its in-game action will stop working. Prefer Shift/Ctrl/Alt combos.
- Shift+F5 is reserved by the Control Center (changeable in the UI: Modules tab → "Registered Hotkeys" → "Change", or `toggle_vk` in the INI).
- To view taken combos: Control Center → "Settings", or call `spf.list_registered_hotkeys()`.
- The handler receives a `key_down` event with `payload`: `vk`, `scan_code`, `key`, `shift`, `ctrl`, `alt`.
- Players can rebind hotkeys directly in the Control Center by clicking a combo in the "Hotkeys" column. The override is saved to `module_settings.json` and applied by `on_hotkey` when the module loads, so script code needs no changes. `payload` receives the rebound key, so rely on the decorator instead of comparing `vk` manually.

---

## 7. Timers

```python
timer_id = spf.after(5.0, lambda: spf.show_notification("5 seconds elapsed"))
tick_id = spf.every(1.0, _update)    # every second
spf.cancel_timer(tick_id)
```

- The callback is invoked **with no arguments**.
- `pause_in_menus=True` (default): time spent in menus and while paused does not count. Set `False` for wall-clock time.
- Precision is roughly one worker-loop tick (~1 frame). Fine for gameplay logic, not for animations.
- A module's timers are cancelled on unload, **not** when loading another save. If a timer only makes sense while a game is loaded, start it in `game_loaded` and cancel it in `game_pre_load`:

```python
_tick: int | None = None


@spf.on("game_loaded")
def _start(_ev) -> None:
    global _tick
    if _tick is None:
        _tick = spf.every(2.0, _poll)


@spf.on("game_pre_load")
def _stop(_ev) -> None:
    global _tick
    if _tick is not None:
        spf.cancel_timer(_tick)
        _tick = None
```

---

## 8. Async Tasks (async/await)

Coroutines let you write multi-step sequences linearly without blocking the worker thread:

```python
@spf.async_task()
async def countdown(seconds: int) -> None:
    for i in range(seconds, 0, -1):
        spf.show_notification(f"{i}…")
        await spf.sleep(1.0)
    spf.show_notification("Go!")


@spf.on_hotkey("F8", shift=True)
def _go(_ev) -> None:
    countdown(3)          # returns AsyncTask immediately; coroutine runs in background
```

What you can `await`:

| Expression | What it does |
|---|---|
| `await spf.sleep(sec, pause_in_menus=True)` | Non-blocking pause. |
| `await spf.wait_for_event(name, predicate=None, timeout=None)` | Wait for an event; returns `None` on timeout. |
| `await spf.call_papyrus_static(...)` / `call_papyrus_method(...)` | Result of a Papyrus call (see [Section 17](#17-papyrus-calls-events-exports)). |
| `await spf.papyrus.script("X").Func(...)` | Same, via proxy. |
| `await spf.together(a(), b())` | Run coroutines at the same time and wait for all; returns a list of results. |

```python
@spf.async_task()
async def wait_for_kill() -> None:
    spf.show_notification("Kill someone within 30 seconds")
    ev = await spf.wait_for_event(
        "actor_death",
        predicate=lambda e: e.payload["killer_is_player"],
        timeout=30.0,
    )
    spf.show_notification("Made it!" if ev else "Time's up")
```

- `spf.spawn_task(coro, name="...", session_bound=True)` starts a coroutine without the decorator.
- `AsyncTask.cancel()` cancels the task; `add_done_callback(fn)` calls `fn` when finished.
- `session_bound=True` (default): the task is cancelled on save load or new game. Use `False` only if the task does not touch the game world.
- Each coroutine step (the slice between `await`s) is monitored by the watchdog just like a regular handler. Keep computation between `await`s short.
- Regular synchronous SPF functions (`get_player()`, etc.) can be called inside coroutines as usual.
- This is **not** `asyncio`: it has its own event loop. `asyncio.sleep` and `asyncio`-based libraries do not work; use `spf.sleep` and `spf.wait_for_event`.

---

## 9. Reading Game State

All read functions return **snapshots**: immutable dataclasses captured at the moment of the call, or `None`.

### Player and Actors

```python
p = spf.get_player()                 # ActorSnapshot | None
if p:
    p.name, p.level, p.health, p.max_health, p.health_pct
    p.magicka, p.stamina, p.pos.x, p.pos.y, p.pos.z
    p.cell_name, p.worldspace_name, p.is_in_combat, p.is_sneaking
    p.is_weapon_drawn, p.gold_count, p.is_dead

npc = spf.get_actor(0x0001A694)          # any actor by reference FormID
ext = spf.get_actor_extended(0x14)       # race, combat target, current AI package, effects…
av = spf.get_actor_value(0x14, "OneHanded")   # ActorValueSnapshot(current, base, permanent, max)
```

`spf.PLAYER_FORM_ID` (`0x14`) is the player reference.

### World & Surroundings

```python
w = spf.get_world()            # time of day, days passed, weather, cell, worldspace
crosshair = spf.get_crosshair_ref()
nearby = spf.get_references_in_range(spf.PLAYER_FORM_ID, radius=2048, actors_only=True) or []
for ref in nearby:
    print(ref.name, ref.distance, ref.is_dead)
details = spf.get_ref_details(ref_id)     # position, angle, scale, owner, lock…
spf.get_distance(ref_a_id, ref_b_id)         # second defaults to the player
spf.has_line_of_sight(observer_id, target_id)
```

**Filtering by base form type.** In cities, the nearest 256 references are almost all statics, pushing the items you care about out of the result set. The `base_form_types` filter runs in the engine **before** the 256-entry cap, so in crowded cells use it instead of filtering a large list in Python:

```python
potions = spf.get_references_in_range(
    spf.PLAYER_FORM_ID, radius=1500, base_form_types=[46, 32]   # 46 ALCH, 32 MISC
) or []
for ref in potions:
    print(ref.name, ref.base_form_type, ref.distance)            # base_form_type is the base object type
```

**Disabled objects.** By default the search skips disabled (invisible) references: picked-up items, quest NPCs whose quest has not started. Orders have no effect on such NPCs. If you do need them, pass `include_disabled=True` and check `ref.is_disabled`.

**Where a door leads.** `spf.get_ref_details(door_id).leads_to_form_id` is the door on the other side of a load door, 0 for ordinary doors. `leads_to_pos` is where one stands after going through, always on a floor. The door itself may hang above it, so put things and bodies there: `spf.move_to(thing, door.leads_to_form_id, *offset)`, the offset being `leads_to_pos` minus the place of that door.

**Where an object was originally placed.** `get_ref_details` also returns the position defined in the plugin (ESP/ESM):

```python
d = spf.get_ref_details(ref_id)
if d and d.has_start_position:          # False for runtime-created objects
    d.start_pos, d.start_angle          # Vec3; angles in radians
```

Handy for returning a moved item to its original spot. Items dropped by the player or spawned by scripts (FormID `0xFF…`) have no start position—leave those alone.

### Camera and Projectiles

```python
cam = spf.get_camera()                  # CameraSnapshot | None
if cam:
    cam.pos, cam.forward, cam.first_person   # forward is the unit view vector

for pr in spf.get_projectiles(shooter_id=spf.PLAYER_FORM_ID):   # 0 for all shooters
    pr.kind          # missile, arrow, grenade, beam, flame, cone, barrier
    pr.pos, pr.velocity, pr.living_time, pr.distance_moved
    if pr.has_impact:
        pr.impact_pos, pr.impact_ref_id     # impact_ref_id == 0 means terrain hit
```

`get_camera` is useful for raycasting where the player is looking: in third-person view, the character's facing direction differs from the camera's. Projectiles are polled rather than event-driven: to track a shot, call `get_projectiles` from a timer or `async` loop every 0.05–0.1 s until `has_impact` becomes `True`.

### Observing: clips, body parts, sounds, paths, screenshots

```python
for clip in spf.get_active_clips(npc_id) or []:      # None: the actor is not loaded
    clip.animation, clip.time, clip.duration, clip.looping, clip.finished

parts = spf.get_node_positions(npc_id)               # {"head": Vec3, "right_hand": Vec3, ...}
spf.get_node_positions(ref_id, ["head", "WEAPON"])   # keys of BODY_NODES or any node name

for s in spf.get_recent_sounds(seconds=5, radius=1500) or []:
    s.name, s.category, s.pos, s.distance, s.is_playing, s.age

path = spf.find_path(npc_id, spf.PLAYER_FORM_ID)     # references or points
if path and not path.reachable:
    path.note, path.points[-1]                       # why, and how far one can get

file = await spf.take_screenshot("before")           # Path | None, in an async function
film = await spf.take_film("dance", 3, 9, ahead=True)  # 9 moments of the next 3 seconds on one picture
```

- `play_animation` returning `True` means "accepted", not "played": an NPC that has just stopped walking may drop the animation at once. If it matters, check `get_active_clips` 0.3–0.5 s later and play it again.
- Do not make a seated NPC take an item with `activate_ref(item, npc)`: the game plays a standing pick-up move and throws the NPC off a bar stool, leaving it squeezed in the air. Hide the item with `set_disabled` and give it with `add_item`.
- Several clips play at once and are blended. To see whether a dance goes on, look for its file name in `clip.animation`; loops never have `finished`.
- `get_recent_sounds` starts listening with its first call, so that one returns almost nothing. It stops a minute after the last call. No music; `name` is often empty because the game does not keep editor IDs, `descriptor_id` remains.
- `spf.cast_ray(start, end, "sight")`: what a straight way meets first: `ref_id`, `pos`, `distance`, `normal`; false when the way is free. Kinds: `"sight"`, `"item"` (also people and small things), `"body"` (a walking person), `"projectile"`. For many rays use `cast_rays`: they fit in one frame.
- `spf.survey(place, 160, yaw=0)`: a plan of a place from above, without a picture. `print(plan.text())` shows `.` level, a number the height, `##` a wall, `::` inside or behind it, `vv` a drop, `@` the middle, and below it the things with their height and direction. With the `yaw` of a marker or an NPC the top of the plan is where they look. What hangs higher than `up` (110) is not seen; give less under a low ceiling.
- `spf.take_scene(place, 1500)` remembers what is around, `scene.changes()` tells in words what is different now: `new`, `gone` (deleted, disabled or carried away), `moved`, `turned`, `state` (died, health, fight, weapon, pose, lock). The game tells about 256 of a group at most (people, items, things, walls, lights): `scene.reach` of the group is smaller then. What stands within 60 units of the edge does not count as new or gone. Containers and what people carry are not compared.
- `spf.post_sentry(2500)` watches people around the player for what looks broken: `falls`, `no floor`, `walks on the spot`, `frozen`, and `standstill` of the game. `read()` gives the alarms since the last time, `stop()` ends it. An alarm is a reason to look, not a proof: an NPC of an idle marker may stand still on purpose.
  ```python
  before = spf.take_scene(0x14, 1200)
  sentry = spf.post_sentry()
  ...
  print(before.changes())      # gone: Barrel 0x1A2B at (..), disabled / new: 6 x Plank ...
  print(*sentry.read(), sep="\n")
  sentry.stop()
  ```
- `spf.body_fits(place, yaw, "sit")`: whether a person fits. An empty list: yes, else the reasons; `str(reason)` is like "chest: blocked by Table 0x1A2B (12)". Poses: `"stand"`, `"lean_back"` (a wall behind), `"lean_on"` (a rail ahead) from a point on the floor; `"sit"` from the middle of the surface of the seat. Somebody who is there already goes into `ignore=[npc]`. `None` means the game did not answer, not "fits": compare with `== []`.
- `spf.find_overlaps(thing)`: what a thing is in, and how deep. It works with the real collision shapes, so nothing thin slips through as between rays. `for o in spf.find_overlaps(cup) or []: print(o)` gives "0x1A2B: 9 deep in Table 0x3C4D (45%)". Not seen: the ground outdoors, water, people, what has no collision (cloth, leaves), and a thing wholly inside a hollow one. Depth is that of the collision shapes; the visible model may be a little larger or smaller.
- `spf.overlaps_near(place, 300)`: only what is suspicious around: a thing sunk by more than a third, or standing twice in one place. Walls and floors are not compared with each other: they overlap everywhere. It counts from 7 units by default: shapes are rounded, and a bottle that just stands on a table may be 5 or 6 deep.
- `spf.body_overlaps(place, yaw, "sit")`: what would be inside a person's body and how deep; poses and points as in `body_fits`. Only `body_fits` checks the support under the feet, so use both for a place. `None` is no answer, `[]` is nothing in the way.
- `spf.show_overlaps(found, 15)`: show it on the screen: the things in yellow and blue, the place where they meet as a red frame with the depth. `spf.highlight(things, "green", 10)` paints anything, `spf.highlight_off()` puts out everything, also what others painted. It goes out by itself after ten minutes at most, on a load at once.
- `find_path` checks the navmesh of the loaded area. It is a rough answer to "can the NPC get there": it sees neither locked doors nor moved objects, and the NPC may take another way. It is not free: do not call it every frame.
- `get_navmesh(center, radius)` returns the walkable triangles, for your own maps.
- **Things of the game and its mods, with their sizes** (`spf.catalog`):
  ```python
  for thing in spf.find_objects("barrel, cask", kind="static", near=0x14, limit=5):
      print(thing)                                   # 0x10C0E3 Barrel02Static [Skyrim.esm], static, 58x59x83 cm
  spf.find_objects(like=0x319E3, max_size=40)        # similar things, at most 40 units long
  mug = spf.get_object(0x319E3)
  mug.size, mug.low, mug.high, mug.falls             # units; the corners are around its origin
  ```
  - The words are looked for in the names, the editor ids and the models. Most things without a name in the game have an English editor id: give English words too, separated by commas. About 100 common Russian words (свеча, ковёр, стол) are translated by themselves. A part of a word counts only when no whole word fits.
  - `front`: where the front of the thing looks, in radians from its own north; `None` when it cannot be told. To make it look somewhere: `yaw = heading - thing.front`. For furniture it comes from the places of the model, `seats` lists where people sit; chairs of the game look ahead (0), cupboards and chests back (pi).
  - Editor ids of most kinds need po3's Tweaks; without it the search goes by names and models.
  - `falls`: the thing has weight and can be pushed. To furnish a place take what does not fall.
  - The first call reads the whole game (about half a second), sizes are measured from the model once. Do not call it every frame.
  - `low.z` is rarely 0: a thing placed with its origin on the floor may sink or hang. Put it `-low.z` higher.
- **What no picture shows**, for finding faults of mods. Everything only reads, and `print` gives short text; the fields are there for scripts:
  ```python
  print(spf.get_origin(0x1A2B))                      # Chest 0x1A2B [Skyrim.esm] / from Skyrim.esm, Towns.esp wins
  print(spf.get_links(0x1A2B))                       # there only while it is disabled: Marker 0x..
  print(spf.describe_navmesh(0x14, 1000))            # triangles, doors, cover, water, ledges
  print(spf.describe_way(npc_id, 0x14))              # or where the way breaks and what is there
  print(*spf.find_watchers(0x14) or [], sep="\n")    # who notices the player, and what hides them
  for lamp in (spf.get_lights(0x14, 1500) or [])[:5]:
      print(lamp, lamp.pos)
  sounds = spf.get_recent_sounds(8) or []
  files = await spf.find_sound_files(sounds)         # ["sound\\fx\\...wav", ""]
  ```
  - `get_origin`: `plugins` in load order, the first places the thing and the last wins; `base`, `base_plugins`, and `swapped_from` when Base Object Swapper has put another base in its place. `is_moved_by_swapper` is also true for a thing that was moved in the game since. Of many placed references the game keeps only the first plugin and the winner: those in between may be missing. Plugins that only change a cell or a list with the thing in it are not named.
  - `get_links`: 64 of a sort at most. References in places that are not loaded may have no cell yet.
  - `describe_navmesh`: `unlinked_edges` are normal at the rim of the loaded area, in the middle of it they are a fault. `describe_way` is as rough as `find_path`.
  - `get_view(npc, target)`: `notices` is the game's own decision (sight or hearing); `is_in_cone` and `has_line_of_sight` are only about sight. The game thinks about it now and then: ask for 1-2 seconds before you trust a "no".
  - `get_lights` gives placed lights. Spells, torches in hands, the sun and lights of Light Placer have no reference and are not among them. `get_sound_sources`: what may sound, not what does.
  - `find_sound_files` reads the names of all sounds with its first call, which takes some seconds.
- Pictures go to `SPF_Screenshots` next to the SKSE logs; nothing deletes them. A repeated name replaces the picture. The picture is what the game shows, with its menus. To get the windows of other mods too, add `window=True`: it takes the window as the desktop shows it (not in exclusive full screen).
- `take_film(name, seconds, frames)`: several moments on one picture, each with its time in seconds. Without `ahead` it is what has already happened, up to 6 seconds back and only while `keep_film(60)` records. With `ahead=True` it takes the coming seconds (30 at most) and needs nothing turned on. `zoom=2` enlarges the middle of the screen; hold the view on an actor with `player.focus` to see an animation well. The video card makes the frames small; while nothing records, it costs nothing.

### Inventory, Perks, Spells, Factions

```python
for item in spf.get_inventory(spf.PLAYER_FORM_ID) or []:
    print(item.name, item.count, item.worn, item.value, item.is_quest, item.is_favorite)
spf.has_perk(0x14, perk_id)
spf.has_spell(0x14, spell_id)
spf.has_keyword(actor_id, "ActorTypeNPC")      # actor keyword (EditorID)
spf.get_faction_rank(actor_id, faction_id)
```

### Quests and Globals

```python
q = spf.get_quest(quest_id)          # stage, status, objectives, aliases
spf.is_quest_stage_done(quest_id, 20)
spf.get_global_value(global_id)
```

See [API_REFERENCE.md](API_REFERENCE.md) (`spf.api`, `spf.actor_ai` and `spf.npc_control` sections) for the complete function list.

---

## 10. Modifying the World and Actors

```python
# items
spf.add_item(spf.PLAYER_FORM_ID, 0xF, 100)                  # 100 gold
spf.remove_item(spf.PLAYER_FORM_ID, item_id, 1, silent=True)
spf.equip_item(spf.PLAYER_FORM_ID, item_id)
spf.move_item(npc_id, chest_id, item_id, 1)                 # hand to hand, into a chest, off a body
ref = spf.drop_item(item_id)                                # the player drops it; FormID of what lies there
spf.activate_ref(ref, npc_id)                               # an NPC picks it up, or gathers a plant

# actor values
spf.restore_actor_value(0x14, "Health", 50)
spf.damage_actor_value(npc_id, "Stamina", 30)
spf.mod_actor_value(0x14, "CarryWeight", 100)

# magic
spf.cast_spell(caster_id, spell_id, target_id)
spf.add_spell(0x14, spell_id)

# movement and objects
spf.move_to(npc_id, spf.PLAYER_FORM_ID, offset_x=100)
spf.place_at_me(base_form_id, anchor_id=spf.PLAYER_FORM_ID)
spf.set_scale(ref_id, 1.5)
spf.set_disabled(ref_id, True)

# AI
spf.start_combat(npc_id, target_id)
spf.stop_combat(npc_id)
spf.set_look_at(npc_id, spf.PLAYER_FORM_ID)
spf.play_idle(npc_id, idle_id)
spf.evaluate_package(npc_id)
spf.travel_to_ref(npc_id, target_ref_id, radius=96, speed=spf.TRAVEL_WALK)   # send NPC to a target
spf.clear_travel_package(npc_id)                                             # restore normal schedule

# world
spf.set_game_hour(22.0)
spf.force_weather(weather_id)
spf.show_notification("Corner HUD text")
spf.print_console("Line in the game console")
```

**A thing that is tempered, enchanted or named** goes only through `move_item`: `remove_item` with `add_item` gives a plain one instead. It returns how many went. Special ones go first, worn ones are taken off and go last, quest items stay. An NPC does not put the old clothes on again by itself: remember them and use `equip_item`.

To reiterate the main point: mutations are queued and executed on an upcoming frame on the game thread.

**Quests:** `start_quest`, `stop_quest`, `set_quest_stage`, `set_quest_objective_displayed/completed/failed`, `force_ref_into_alias`.

**Sending an NPC to a reference.** `travel_to_ref` creates a temporary Travel package. Unlike Papyrus `PathToReference`, it overrides the NPC's own schedule (sleep, eat, sandbox/wander) and gets them out of chairs or other furniture. Speeds: `TRAVEL_WALK`, `TRAVEL_JOG`, `TRAVEL_RUN`, `TRAVEL_FAST_WALK`. No arrival event is emitted: poll `spf.get_distance(npc_id, target_ref_id)`. Pick a timeout proportional to distance (~8 s plus travel time) instead of a fixed one. If the NPC hasn't moved at all, their own AI package is holding them; give up after a couple of failed checks. Once the task finishes or is cancelled, be sure to call `clear_travel_package`.

**How mutation functions behave.** They mirror the same-named Papyrus functions along with their side effects:

- `mod_actor_value` modifies the permanent modifier, just like `Actor.ModActorValue`. Use `damage_actor_value` / `restore_actor_value` for temporary damage and healing.
- `add_item` / `remove_item` with `silent=False` display the "Added..." HUD message. FormLists are expanded and leveled lists are resolved for the player's level. No more items are removed than the inventory holds.
- `delete_reference` takes a moment for an NPC: its model finishes loading, the NPC disappears, and half a second later it is gone. You need not do anything else.
- `place_at_me` given a leveled actor or item list spawns the resolved entry.
- The `base_form_id` of a guard or a bandit is often temporary (`0xFF...`): the game made it for that one NPC. `place_at_me` returns `None` (or takes the NPC it was made from, when the game remembers it). To spawn a guard, use a record of a plugin. Do not keep such ids across loads.
- `kill_actor` performs a real kill: the body ragdolls and the death event fires. `resurrect_actor` leaves living actors and NPCs marked to start dead untouched.
- `add_perk` / `remove_perk` also work on NPCs, but they modify the **base** record: all copies of that NPC receive the perk. Saves do not keep it: add it again after every load.
- `set_essential` and `set_protected` are mutually exclusive: enabling one clears the other. On an NPC reference (not a base record) the protection lasts until a save is loaded or the game is closed, also for NPCs a script created. A killing blow leaves the NPC with a tenth of its health.
- `cast_spell`: `effectiveness` changes the duration, `magnitude_override` the strength. Neither affects projectiles (Firebolt and the like).
- `knock_paralyze` drops only an actor whose `Paralysis` value is above 0: `override_actor_values(npc, {"Paralysis": 1})`, then `knock_paralyze(npc)`; it gets up after `release_npc(npc, "values")`. To just knock somebody down, use `knock_explosion`.
- **What comes back by itself when your module is unloaded:** `set_dont_move`, `enable_ai(False)`, `set_god_mode`, `set_player_ai_driven`, `set_game_speed`, `set_game_setting`, `set_can_detect`, `set_can_be_detected`, held keys, the held view and everything of `spf.npc_control`. God mode, the AI leading the player and the speed of the game also end when a save is loaded. But the game writes `set_dont_move` and `enable_ai` into saves: when the player saves and then removes the script, the NPC stays that way. To keep an NPC in place use `hold_position`, which the core undoes there too.
- `set_angle` takes angles in radians.
- `set_alpha`, `set_dont_move`, `set_player_teammate`, `set_ref_collision`, and `set_lock` match their Papyrus counterparts: alpha isn't reset by the engine, teammate count is updated, collision is disabled on loaded 3D too, and locking a door closes it.
- Session-bound mutations are rejected at the main menu and during loading screens.

**Crime and relationships:** `set_crime_gold`, `mod_crime_gold`, `set_relationship_rank`, `set_faction_enemy`, etc. — see the `spf.actor_ai` section in the API reference.

Guards come when a crime is *reported*. A guard near by may ignore a fine that was only set with `set_crime_gold`. The alarm is raised by `steal_alarm` and `trespass_alarm`:

```python
law = spf.get_actor_extended(witness).crime_faction_form_id
spf.steal_alarm(witness, spf.PLAYER_FORM_ID, item, owner_id=owner, allow_warning=False)
for moment in (0.1, 0.6):  # the game adds a price of its own, so set yours after it
    spf.after(moment, lambda: spf.set_crime_gold(law, 40))
```

The game itself decides who saw the player. The owner is a faction or an NPC; with a wrong owner nobody reacts. If the player's weapon is drawn, a guard first asks to put it away. `get_actor_extended(npc).is_child` tells children.

**Things of others.** The game remembers the owner of every stolen thing, whether it came from a table, a chest or a pocket.

```python
for item in spf.get_stolen_items() or []:          # what the player has that is not theirs
    print(item.name, item.worn, hex(item.owner_form_id))
went = spf.give_back_stolen(owner_form_id, npc_id)  # all of this owner, worn things too
```

The owner is an NPC (base form) or a faction. The same things bought honestly stay. Quest items are left alone.

**Witnesses.** Who is around, whom they belong to and what they see.

```python
people = spf.onlookers(1500.0) or []               # adults, awake, not fighting, in no scene
owners = [p for p in people if p.owns(owner_form_id)]      # the NPC, or a member of the faction
seen_me = [p.name for p in people if p.sees_player]
missed = spf.who_sees_place(owners, (x, y, z))     # the place is before their eyes, even when it is empty
guards = spf.guards_near(owners[0].law) if owners else []  # guards of this hold
```

`onlookers` costs one batch for everybody: ask every couple of seconds, not every frame. `sees_player` is one moment, and people turn away, so judge by several looks. `who_sees_place` sends a ray from the eyes and respects where the person is turned.

### People, shops, settings, saves

```python
for r in spf.get_relations(npc_id) or []:        # family, friends, foes
    print(hex(r.base_form_id), r.kind, r.is_family, r.rank)
shop = spf.get_vendor(npc_id)                     # chest with the goods and hours; None: does not trade
if shop and not shop.is_open(spf.get_world().game_hour): ...
if shop and spf.vendor_takes(shop.faction_form_id, item_id):  # do they trade in such things
    spf.move_item(npc_id, shop.chest_id, item_id)              # it is for sale in the shop now
shops = spf.list_vendors()                        # every shop of the game; chest_cell_id: where the goods are. Read it once
allies = spf.get_combat_allies(npc_id)            # who fights on their side
z = spf.get_ground_height(x, y)                   # height of the land, None indoors
old = spf.get_game_setting("fJumpHeightMin")      # set_game_setting changes it while the module is loaded
lang = spf.get_ini_setting("sLanguage:General")
spf.save_game("before_the_fight"); spf.load_game("before_the_fight")
spf.run_console("tcl")
```

### The best of the Papyrus extenders

The mod in the second column becomes a requirement: put it into `uses_mods` with `"required": true`.

| Function (`await`) | Mod | What it does |
|---|---|---|
| `set_can_detect(npc, False)` | powerofthree's Papyrus Extender | the NPC notices nobody until you give `True` |
| `set_can_be_detected(actor, False)` | the same | nobody notices the actor, the player too |
| `launch_arrow`, `launch_spell` | the same | an arrow or a spell flies at once, without a bow or a gesture |
| `conditions_met(form, who, with_whom)` | the same | do the conditions of a spell, potion, enchantment or effect hold. Not confirmed for idles and lines |
| `choose(options)` | UIExtensions | a scrolling list; the number or `None`. More than 128 rows come in pages |
| `ask_text("start")` | UIExtensions | the player types a line |

Everything else is called directly: `spf.papyrus.script("PO3_SKSEFunctions")`. `spf.papyrus.available_extensions()` tells what is installed. The best functions of each mod are in [PAPYRUS_EXTENDERS.md](PAPYRUS_EXTENDERS.md) (Russian), and `python -m tools.gen_papyrus_index --find "words"` searches them all. A call goes through Papyrus and takes a few frames: for single acts, not for every tick.

### Reversible NPC control

`spf.npc_control` functions change an NPC's behaviour **temporarily**. Whatever a module changes belongs to it and is put back on its own: by `release_npc`, or when the module is unloaded, reloaded, disabled or deleted. No ESP is needed.

```python
# what the NPC is doing now
st = spf.get_npc_ai_state(npc_id)      # NpcAiState | None
if st and st.in_combat:
    print(st.combat_target_id, st.combat_target_ids, st.controls)

# movement
spf.hold_position(npc_id)                                    # stand still; the AI is not frozen
spf.follow_with_offset(npc_id, spf.PLAYER_FORM_ID, x=120, y=-150)   # stay near a target
spf.turn_to(npc_id, spf.PLAYER_FORM_ID)                      # turn to face it and stand
spf.release_npc(npc_id, "movement")

# combat
spf.pin_combat_target(npc_id, enemy_id)                      # fight this enemy
spf.deny_combat_actions(npc_id, "melee", "shout")            # no melee attacks, no shouts
spf.block_combat(npc_id, 30)                                 # leave combat, start none for 30 s

# character
spf.override_actor_values(npc_id, {"Aggression": 0, "Confidence": 4, "SpeedMult": 130})
spf.force_sneak(npc_id)

spf.release_npc(npc_id)                                      # put everything back
```

| Function | Name for `release_npc` | What it does |
|---|---|---|
| `override_package(npc, package)` | `"package"` | This NPC runs the given package ahead of its own list |
| `travel_to`, `use_furniture`, `follow_actor`, `wander`, `use_magic`, `use_weapon` | `"package"` | Orders: go, use furniture, follow, wander, cast, strike (see below) |
| `set_npc_packages`, `insert_npc_package`, `remove_npc_package` | `"packages"` | Edit the base record's package list; index 0 has the highest priority |
| `hold_position`, `turn_to`, `follow_with_offset` | `"movement"` | Stand still, turn to a target, or stay at an offset from it |
| `pin_combat_target(npc, target)` | `"target"` | Keep one combat target; starts the fight if there is none with it |
| `block_combat(npc, seconds, stop_current=True)` | `"combat"` | Refuse to start combat for the given time |
| `deny_combat_actions(npc, ...)` | `"actions"` | Forbid `melee`, `ranged`, `spell`, `shout`, `block`, `potion`, `flight` |
| `force_sneak(npc)` | `"sneak"` | Sneak, in and out of combat (a sitting NPC starts once it stands) |
| `set_voice_type(npc, voice_type)` | `"voice"` | Change the base record's voice type |
| `set_npc_home(npc, ref)` | `"home"` | Move the "home" point used by packages to a reference's place |
| `override_actor_values(npc, {...})` | `"values"` | Set actor values temporarily |

`get_npc_packages(npc_id)` reads the package list.

**Orders: go, follow, wander.** SPF builds an AI package for the NPC in memory, so no ESP is needed. The NPC moves with the game's normal AI.

```python
spf.travel_to(npc_id, chest_id, radius=96, speed=spf.TRAVEL_JOG)   # to a reference
spf.travel_to(npc_id, cell_id)                                     # into a cell
spf.travel_to(npc_id, (x, y, z), stay=True)                        # to a point, and stay there

spf.use_furniture(npc_id, chair_id)                                # sit on this chair, lie down, work
spf.follow_actor(npc_id, spf.PLAYER_FORM_ID, 128, 256)             # follow like a follower
spf.wander(npc_id, radius=600)                                     # wander where it stands
spf.wander(npc_id, inn_marker_id, 1024)                            # or around a reference, cell, point
spf.use_magic(npc_id, spell_id, target_id)                         # cast with the hands until released

spf.release_npc(npc_id, "package")                                 # back to its normal life
```

A journey always ends with the event `npc_travel_end`, so there is no distance to poll:

```python
@spf.async_task()
async def deliver(npc_id: int, chest_id: int) -> None:
    if not spf.travel_to(npc_id, chest_id, timeout=120):
        return
    ev = await spf.wait_for_event(
        "npc_travel_end", predicate=lambda e: e.payload["actor_id"] == npc_id, timeout=130
    )
    if ev and ev.payload["arrived"]:
        spf.show_notification("Arrived")
    elif ev:
        spf.log_info(f"did not arrive: {ev.payload['result']}")
```

| `result` | What happened |
|---|---|
| `arrived` | got there |
| `combat` | entered combat (turn off with `stop_on_combat=False`) |
| `stuck` | has not moved for 20 seconds |
| `blocked` | the game itself says that the NPC cannot get through: 3 seconds at a closed gate or a wall, 8 seconds when a person stands in the way. `blocker_id` is that person, 0 = nobody |
| `overruled` | something stronger than the order ran for 8 seconds: a package of the game or of another mod. `package` tells which: `form_id`, `plugin`, `activity`, `busy` |
| `timeout` | the `timeout` ran out |
| `lost` | the destination was deleted or unloaded |
| `dead` | the NPC died or was disabled |
| `cancelled` | the control was released or the NPC got another order |
| `player` | the player took control back with a movement key (player only) |
| `refused` | order not accepted: unusable NPC or destination, or a point outside the loaded area |

- After arriving, the NPC returns to its normal life. With `stay=True` it waits there until `release_npc`.
- `use_furniture(npc, furniture)` leads the NPC to a chair, bed or workbench and keeps it there until `release_npc`. It also ends with `npc_travel_end`: `arrived` means the NPC sits, lies or works there; `refused` means the reference is not furniture. If the place is taken, the NPC does not sit: you get `stuck` or `timeout`.
- `use_magic(npc, spell, target=0, seconds=0)`: the NPC turns to the target and casts with a gesture, again and again until `release_npc`. Without a target it casts at itself. `seconds` is how long a continuous spell is held. Each cast raises the event `spell_cast` (`caster_id`, `spell_id`). To cast once and wait for it, use `await a.cast(...)` in a `borrow_npcs` scene. `cast_spell` is different: instant and without a gesture.
  A shout (the FormID of a Shout record) works in place of the spell.
- `use_weapon(npc, target, ranged=False, damage=False, pause=1.0)`: the NPC strikes or shoots at the target until `release_npc`, without starting a fight. It takes a fitting weapon from its inventory; a bow needs arrows. The target is any reference: a dummy, an archery target, another NPC. Without `damage=True` nobody is hurt. With a blade it follows a moving target, so it may take long to strike; with a bow it shoots only at a target it can see. The strikes show in the event `actor_action` (`weapon_swing`, `bow_release`).
- An NPC has one order: `travel_to`, `use_furniture`, `follow_actor`, `wander`, `use_magic`, `use_weapon` and `override_package` replace each other. All but `override_package` also release an earlier `hold_position`, `turn_to` or `follow_with_offset`, even one of another module: "go" beats "stand still".
- A point `(x, y, z)` must be in the loaded area near the NPC. For a distant place use a reference or a cell FormID.
- **Orders also work on the player** (`spf.PLAYER_FORM_ID`): while the order lasts, the AI drives the character, who walks, sits and casts like an NPC. Control comes back on `release_npc`, at the end of a journey, when the module unloads and when a save is loaded. A movement key takes it back at once; the journey then ends with `player`. `borrow_npcs` accepts the player too. The AI does not handle menus or dialogue, and a message box pauses the game.
- `travel_to_ref` stays for older scripts. In new ones use `travel_to`: it reports arrival and is released together with the module.

**Example: a bodyguard on a hotkey.**

```python
import spf

guard_id = 0


@spf.on_hotkey("G")
def toggle(_ev):
    global guard_id
    if guard_id:
        spf.release_npc(guard_id)
        guard_id = 0
        return
    ref = spf.get_crosshair_ref()
    if ref is None or spf.get_npc_ai_state(ref.form_id) is None:
        return
    guard_id = ref.form_id
    spf.follow_with_offset(guard_id, spf.PLAYER_FORM_ID, x=100, y=-120)
    spf.override_actor_values(guard_id, {"Confidence": 4, "SpeedMult": 120})


@spf.on("game_loaded")
def forget(_ev):
    global guard_id
    guard_id = 0        # loading has already released every control
```

**Good to know:**

- **Loading a save releases every control.** Values that got into the save are put back right after loading (for NPCs in places that are not loaded yet, once they appear). If you still need a control, set it again in `game_loaded`.
- **Before removing SPF itself**, release the controls and save: without the framework nothing can restore actor values changed in that save.
- `"packages"` and `"voice"` change the **base** record, so every copy of that NPC is affected. For one character use `override_package`.
- `override_package` ranks above the normal schedule, but combat, dialogue and quest scenes still come first. The package's own conditions and schedule are not checked.
- `hold_position` and `follow_with_offset` need a loaded NPC. The offset is in game units, as in Papyrus `KeepOffsetFromActor`. `follow_with_offset` leads the NPC in a straight line and does not go around obstacles: bring it near first (`travel_to`), and use `follow_actor` indoors. They and `turn_to` replace each other. If the NPC was unloaded with its cell and came back, call the function again.
- `turn_to(npc, target_or_point)` turns the NPC smoothly and leaves it standing. The turn ends with the event `npc_turn_end`: `actor_id`, `result` (`done`, `timeout`, `lost`, `cancelled`, `refused`), `degrees_left`. A sitting NPC cannot turn (`refused`).
- While an NPC takes part in a scene (a bard's song, a quest scene), it does not follow orders or packages. Check `spf.get_npc_ai_state(npc_id).scene_id`: 0 means no scene.
- `clear_furniture(npc)` makes a sitting NPC stand up. You do not need it before orders: `travel_to`, `follow_actor` and `wander` get the NPC up themselves. Without an order the NPC soon sits down again, as its schedule says. To keep it standing, give `travel_to(npc, its_own_point, stay=True)`.
- A target stays pinned while it is alive, loaded and known to the NPC's group. If the NPC has lost it, the engine chooses.
- Denying every attack does not end a fight: the NPC keeps moving and dodging. Use `block_combat` to end it.
- `block_combat` does not stop others from attacking the NPC.
- Do not hold current `Health`, `Magicka` or `Stamina` with `override_actor_values`: the NPC may die when they are put back.
- `release_npc` drops only what your module holds: another module's order stays. To drop everything: `release_npc(npc, force=True)`.
- Before you take an NPC, check `spf.get_npc_ai_state(npc_id).controls`: if it is not empty, some module already controls the NPC.
- **Is the NPC busy?** `state.activity` says what its package does (`"sandbox"`, `"sit"`, `"eat"`, `"sleep"`, `"guard"`, `"follow"`, `"travel"`, `"escort"`, `"dialogue"`...), `state.busy` is `True` when it is more than everyday life: it goes somewhere, escorts, starts a talk, flees. Leave a busy NPC alone, or you may break a quest. `borrow_npcs(npc_id, idle_only=True)` refuses such an NPC with the reason `"busy"`. A package that SPF does not understand counts as busy.
- If two modules control the same thing, the last call wins. The original state is captured once and is not lost.
- These functions do not affect the player.
- Supported versions are 1.5.97, 1.6.1170 and 1.6.1179. On others, movement, target, combat block and action deny are off and the function returns `False`. `spf.npc_control_support()` lists what is available.
- As with all mutations, `True` means "queued". If the NPC or package was not usable, the log says so. An unknown action or control name raises `ValueError`.

### Scenes: borrow NPCs, act, give them back

`spf.borrow_npcs` does what every script would otherwise write itself: agrees with other modules, watches that the NPC is still free, and puts everything back.

```python
async def toast(first: int, second: int) -> None:
    try:
        async with spf.borrow_npcs(first, second) as (a, b):
            await a.go_to(b.form_id, radius=95)
            await spf.together(a.face(b.form_id), b.face(a.form_id))
            a.look_at(b)
            b.look_at(a)
            a.mood("happy")
            seconds = await a.say([0x000D11FF, 0x000142B5])   # 0 = no line found
            await b.perform("IdleApplaud2", longest=4.0)
    except spf.NpcUnavailable as exc:                         # NpcInterrupted too
        spf.log_info(str(exc))
```

- Either all the NPCs are taken or none. `NpcUnavailable.reason` says why: `borrowed by <module>`, `under orders`, `combat`, `scene`, `dialogue`, `asleep`, `dead`, `gone`.
- Every `await` of a `BorrowedNpc` method checks all the actors. When a fight, a talk with the player or a quest scene begins, `NpcInterrupted` is raised and the block closes. Wait with `a.wait(seconds)`, not `spf.sleep`: `sleep` does not notice interruptions.
- On leaving the block, an error, a cancelled task or an unloaded module, the look, the face, the animation and the orders are put back. No clean-up code of your own is needed.
- `under orders` means the NPC is already going or standing somewhere by order. Other controls (`block_combat`, `override_actor_values`...) do not prevent borrowing.
- A `priority` above the current holder's takes the NPC over: the earlier scene ends with the reason `taken`. `spf.borrow_npcs.holder(npc)` tells who has it. Events: `npc_borrowed`, `npc_returned`.
- `look_at` turns only the head, some 50-80 degrees away from the body. Turn a standing NPC with `face` first; `face` leaves seated ones alone.
- `perform` returns `True` only when the animation really played: the files before and after are compared.
- `cast(spell, target=itself, seconds=0)` casts once with a gesture and returns `True` when the spell went off. The NPC stays where it stands afterwards.
- `say` tries the topics until the NPC speaks, then waits for the end of the line. The game picks the line by its own conditions and the voice; an NPC with a voice from a mod may have no generic lines. A quest script attached to a line runs, so choose generic topics.
- To act at the same time: `await spf.together(a.say(...), b.perform(...))`. Results come in order; an error in one cancels the others.
- `spf.is_speaking(npc)` tells whether the NPC is talking now; `spf.get_gaze(npc)` is where the face points (a vector of length 1).
- `has_line_of_sight(a, b)` depends on where `a` looks: for two who are close, check both directions.

### Playing for the player: `spf.player`

This module drives the player character as a person would: it presses the player's keys, turns the view, talks, trades and answers windows. Use it for automatic travel, staged scenes and testing mods hands-free. Call the functions that take time with `await`.

```python
import spf
from spf import player

HULDA = 0x13BA3

async def evening() -> None:
    came = await player.go(HULDA)            # walk there, through a door as well
    if not came:
        spf.log_warn(f"did not get there: {came.reason}")
        return
    talk = await player.talk_to(HULDA)
    if talk is None:
        return
    async with talk:                         # the talk closes by itself
        spf.log_info(str([t.text for t in talk.topics]))
        await talk.say("room", skip=True)    # a part of the line's text, or its number
```

**Walking and looking**

- `await go(target, reach=120, sprint=True, timeout=90)`: walk to a reference or a point. The game's AI leads the player as it leads NPCs: smoothly and along the roads. Where it gets stuck the movement keys go on; `keys=True` uses the keys from the start, and only then does `sprint` really sprint. It follows a moving target and steps around obstacles. Another place is reached through as many doors as it takes; locked ones are not used. A long way outdoors is found part by part as the world loads. Returns a `Walk`, which is true when the player arrived; otherwise `reason` tells what got in the way: `timeout`, `stuck`, `no way`, `no door`, `gone`, `seated`, `menu`.
- `await go_through(door)`: pass a door and wait for the loading. `await use(ref)`: walk up and activate.
- `await look_at(target)`: turn the view to a face, a thing or a point. `look(yaw, pitch)`: the same in radians, at once; `glide=0.2` turns smoothly, in about three times that many seconds. `set_first_person(True)`: first person view.

- `keep_looking(target)`: keep the view on a target while it and the player move; `stop_looking()` lets go. `with player.focus(target):` does so inside a block. `look`, `look_at` and `go` still turn the view, and half a second later it returns to the target. `attack` and `shoot` hold their target themselves.
- `ahead(1000)`: what the middle of the screen looks at: `ref_id`, `distance`, `pos`; false when the way is free.
- `marks()`: what is seen on the screen and where: `number`, `name`, `form_id`, `x` and `y` from 0 to 1 from the top left corner. Things behind a wall are left out, `hidden=True` adds them. With `spf.take_screenshot()` it tells what is on the picture.
- `blocked(target)`: what stops the player on the straight way to a target: checks the width and height of a person, not a line. `None` means the way is free. It does not see holes: use `spf.find_path`.
- `await appear(target)`: teleport to a free place next to the target and wait for the loading. A plain `move_to` a door puts the character inside the door. `free_spots(target, 3)`: places with room to stand: no walls, no people, and one can walk there. Good for placing NPCs too.
- `await until(condition, 5)`: wait until a function gives something true, e.g. `await player.until(lambda: "Crafting Menu" in player.get_ui().menus)`. Better than a pause of a guessed length.
- `look_around(1500)`: what is nearby: people, doors, containers, seats, plants, items. Each entry has `name`, `form_id`, `kind`, `distance`, `side` (`ahead`, `left`, `behind right`...), `in_sight` and `note` (`locked`, `sitting`, `fighting`, `dead`). `print(...)` gives a readable list, `.of("door")` keeps one kind. `in_sight` is checked only for what lies ahead.

- `go(…, shake_off=True)`: enemies on the way give up the chase. In a fight the AI leads the player at a crawl, six times slower. A long way is one order: `await go(door_in_another_town, timeout=600, shake_off=True)`.
- A name works in place of a FormID: `await go("Hulda")`, `await talk_to("Hulda")`, `await loot("Barrel")`. `find("Hulda")` returns the FormID of the nearest thing with that name or a part of it, `0` when there is none nearby.
- `about_me()`: where the character is, the hour, health, gold, what is in the hands, and states (`fighting`, `sneaking`, `overloaded`, `trespassing`...). `print(about_me())` gives one line.
- `listen()`: what is heard around: `kind` (`"voice"`, `"steps"` or the game's own sort of sound), `source` and `source_id` (who stands there, a guess), `side`, `distance`, `ago`, `text` for a line being spoken. The player's own sounds are left out. The first call only begins to listen.
- `touching()`: what the player stands on and is against ahead, behind and at the sides; a low obstacle is said to be one to jump over.
- `watch()`: remembers what happens around while the script is busy: who said what, came near, struck, died, began a talk, what was taken or given, which thing nearby is gone or new, where you got to. What is aimed at the player (a swing, a hit, a fight, a talk) has `urgent` set; `alarm(since)` gives the last of these without touching `read()`. `read()` returns what is new since the last time; `stop()` or leaving the `with` block ends it.

```python
with player.watch() as news:
    await player.go("Hulda")
    for thing in news.read():       # thing.kind, thing.text, thing.form_id
        spf.log_info(str(thing))    # 12s Saadia is near
```

**Keys and fighting**

- `await press("jump")`, `await press("attack", 0.7)`, `with holding("forward"):`. The names are in `player.KEYS`; the game's own control names and key codes work too. The key is the one the player has bound.
- `await fight(target, timeout=60)`: fight until the target is dead, keeping close to it; `ranged=True` uses the bow. Returns `True` when the target is dead.
- `await attack(target, times=3)`, `power=True` for a power attack; `await shoot(target)` with a bow; `await block(2.0)`; `await shout(1.2)`; `await sneak(True)`; `await jump()`.
- `await strike(thing, times=1, power=False, weapon=0, teleport=False)` comes up to a thing and hits it: finds a side from which nothing covers it and where a body has room, walks there, aims at the surface, swings, stops when it breaks. Returns a `Strike`: true when it got there, `.broken`, `.hits`, `.reason` (`no place`, `no way`, `no blow seen`, `no weapon`, `gone`...). For tests `teleport=True` saves the way. The first person is on during the blow. It is for things and people who stand still, a moving foe needs `fight`. A bush on the way of the blade is cut too.
  ```python
  blow = await player.strike(0x60351, weapon=0x12EB7)
  if not blow:
      spf.log_info(blow.reason)
  ```
- `attack`, `shoot`, `block` and `shout` return `True` only when the game confirmed the swing, the shot, the raised block or the shout. `shoot` holds the arrow while somebody else stands on the line to the target: it waits up to 3 s, then returns `False`. A sword hits everybody in front. `True` does not mean a hit: see the event `actor_hit`.

**Windows**

- `get_ui()`: what is open (`menus`), whether the game is paused (`is_paused`), the text of the message box (`message`) and its buttons (`buttons`), who the talk is with, the lines to say (`topics`) and the subtitles.
- `answer("Yes")` or `answer(0)`: press a button of the message box. `await close_menus()`: close whatever is in the way. Do not close a guard's talk about your arrest this way: the game takes it for resisting. A message box then gets its first button.
- `show_menu("InventoryMenu")`: open or close a menu. `call_menu`, `invoke_menu`, `get_menu_value`, `set_menu_value`: direct access to a menu. Paths inside a menu depend on the interface mod.

**Things**

- `use_item(id)`: eat, drink, put on. `drop(id, count)`: drop to the ground.
- `await loot(chest)`, then `await take("gold", 50)`: walk up, open, take. `open_container(ref)` opens from afar.
- `await put(id, 2)`: put a thing of yours into the open chest. Taking from a chest of somebody else is theft, as for any player.
- `open_barter(merchant)`, then `await buy("arrow", 20)` and `await sell(id)`. With EleriumUI (a version with the SPF bridge) all of this works in its window too.
- `get_menu_items("BarterMenu")`: lines of the open list with their count and owner.

`set_game_speed(3)` speeds up the whole game. Set `1.0` when you are done. When the module is unloaded or a save is loaded, it is normal again by itself.

> Game time stands still while a menu is open. Wait in your tasks with `await spf.sleep(0.5, pause_in_menus=False)`, or the task falls asleep together with the game.

### Animations: events, commands, sequences

The plain way to play something is `send_animation_event(actor_id, "IdleWave")` or `play_idle(actor_id, idle_id)`. `spf.animation` adds feedback: the script learns what happens inside the animation.

**Animation events.** Animation files and behaviours mark moments: a swing, a hit, a footstep. Subscribe to them:

```python
# only the player's swings
@spf.on_animation_event(["weaponSwing", "weaponLeftSwing"], actor_id=spf.PLAYER_FORM_ID)
def swing(ev: spf.EventContext) -> None:
    spf.log_info(f"{ev.payload['event']}")
```

- One event name or a list, in any case. Without `actor_id` you get the events of all actors.
- `"*"` means every event, but only together with `actor_id`. It is handy for finding out which names an animation gives; in a finished script subscribe to specific ones.
- The `payload` has `actor_id`, `event`, `payload` (the annotation text after the dot) and `actor_is_player`.
- There is `throttle_sec` too: footsteps (`FootLeft`, `FootRight`) in a crowd come often.
- In an `async` task: `ev = await spf.wait_for_animation_event(actor_id, "HitFrame", timeout=3)`; `None` means it never came.

**Commands inside an animation.** An annotation may carry a command for a script: `event.@SPF|name|arg|arg`. For example, `weaponSwing.@SPF|cast|12FCD`:

```python
# args are always strings
@spf.on_animation_command("cast")
def cast(ev: spf.EventContext) -> None:
    spell_id = int(ev.payload["args"][0], 16)
    spf.cast_spell(ev.payload["actor_id"], spell_id)
```

The command works if the event before the dot exists in the character's behaviour. The empty event `PIE`, which can be put at any moment of an animation, comes from the Nemesis patch of the Payload Interpreter mod. That mod ignores our commands, and we ignore its own.

**Sequences.** `play_sequence` plays steps in order and cleans up after itself:

```python
@spf.async_task()
async def greet(npc_id: int) -> None:
    result = await spf.play_sequence(npc_id, [
        spf.AnimStep("IdleWave", seconds=2.5),                    # simply lasts 2.5 s
        spf.AnimStep("attackStart", until="HitFrame", seconds=3),  # until the event, 3 s at most
    ])
    if not result.ok:
        spf.log_warn(f"{result.reason}, {result.completed}")
```

| `AnimStep` field | Meaning |
|---|---|
| `play` | animation event name (`str`) or the FormID of an IDLE form |
| `until` | the event that ends the step; without it the step lasts `seconds` |
| `seconds` | how long the step lasts, or how long to wait for `until` (5 s by default) |
| `target_id` | target for an IDLE form |

- The outcome is a `SequenceResult`: `ok`, `reason`, `completed` (steps passed), `timed_out` (indices of the steps whose `until` never came; the sequence goes on in that case).
- An actor busy with an earlier animation (eating, playing the lute, kneeling) is led out of it first: usually in under a second, from the ground in up to 8 seconds. An actor in furniture stays there: the step is offered several times, because a seated actor plays small idles by itself and takes nothing else during them.
- `reason`: `done`; `refused` — the actor did not take the step, is dead or not loaded; `replaced` — another sequence started on the actor.
- `finish="IdleStop"` is sent at the end; `finish=""` keeps the last pose. If the sequence breaks off (refusal, error, cancelled task, module reload), `recover="IdleForceDefaultState"` is sent. Nothing is sent when a save is loaded.
- `play_animation(actor_id, "IdleWave")` is a single start with an answer: `True` — taken, `False` — refused, `None` — the game did not answer. A sitting NPC usually refuses: check `spf.get_actor(actor_id).sit_sleep_state` (0 — standing). The call waits for the game thread, so use `send_animation_event` in handlers that run often.

**Good to know:**

- The script learns about an event roughly one frame later. That is enough for effects, sounds and spells, but too late to cancel or change the hit itself.
- You receive the events that the animation graph emits. A name sent with `send_animation_event` does not become an event by itself.
- Checked in the game on ordinary NPCs. One-shot: `IdleWave`, `IdleApplaud2`, `IdleSalute`, `IdleSilentBow`, `IdleComeThisWay`, `IdleWipeBrow`, `IdleLaugh`, `IdleCivilWarCheer`, `IdlePointClose`, `IdleGive`, `IdleTake`, `IdlePickup_Ground`, `IdleExamine`, `IdleDrinkPotion`, `IdleCiceroDance1`, `IdleCiceroDance2`, `IdleCiceroDance3`. Lasting until `stop_animation`: `IdleEatingStandingStart`, `IdleDrinkingStandingStart`, `IdleLuteStart`, `IdleFluteStart`, `IdleDrumStart`, `IdleHammerWallEnter`, `IdlePrayCrouchedEnter`, `IdleWarmHandsCrouched`, `IdleHandsBehindBack`, `IdleSitCrossLeggedEnter`, `IdleLayDownEnter`, `IdleCowerEnter`, `IdleStudy`, `IdleNoteRead`.
- For seated NPCs. On chairs and benches: `ChairEatingStart`, `ChairDrinkingStart`, `ChairReadingStart`; on bar stools: `IdleTableDrinkEnter`, `IdleTablePassOutEnter`. All last until `stop_animation`, and the NPC keeps its seat. Gestures such as `IdleWave` or `IdleApplaud2` get it up from the chair.
- Is there room: `await spf.is_seat_free(chair)`. Those on their way to it count as well; a bench is free while it has a place left. `None`: the game did not answer. Ask right before the order, in an inn a chair is taken within seconds. `await npc.sit_on(chair)` in a scene asks by itself and answers `"occupied"` at once, while `spf.use_furniture` does not ask and ends with `stuck`. Who sits there now: `spf.users_of(chair)`.
- **Promise a place beforehand**, while the NPC is not there yet: `spf.reserve_place(chair, npc_id, 60)`. `False`: it is promised to others. All scripts see the promises: for `is_seat_free(chair, npc_id)`, `find_seats` and `sit_on` the place is taken for everybody but this NPC. A promise ends after the seconds given (`None`: not by itself), by `spf.unreserve_place(chair, npc_id)`, when the module unloads and when a save is loaded; calling again prolongs it. A bench is promised to as many as it has places (`spf.places_of(bench)`); for other things `places=2` sets the number. Who has it: `spf.reserved_for(chair)`. NPCs led by the game do not know about promises and may sit down first: `sit_on` then returns `"occupied"`.
- Find where to sit: `await spf.find_seats(npc_id, 1500, limit=4, at_table=True)` gives the FormIDs of free chairs, benches and stools, the nearest first; with `at_table` those at a table come first. Beds, counters, cooking pots and invisible markers do not count. It does not know whether the NPC can walk there: when `sit_on` returns `stuck`, take the next one.
  ```python
  for seat in await spf.find_seats(npc.form_id, at_table=True):
      if await npc.sit_on(seat) == "arrived":
          break
  ```
- While a lasting animation holds an NPC, it takes no other one. `spf.stop_animation(npc_id)` ends any of them: `IdleStop` alone is not enough for an NPC that kneels, lies or cowers. Then wait: about a second, up to 4 seconds from the ground. `False` means that the NPC is still getting into the pose (up to 3 seconds) or sits on furniture: ask again a little later. `play_sequence` does this itself.
- An NPC's AI may interrupt the animation. Use `spf.hold_position(npc_id)` meanwhile.
- People and creatures have different event names. Names that only mods add do not work without those mods.
- Animations of mods and files of your own: [step by step](#animations-of-other-mods-step-by-step).

### Reach for a Thing

> **Experimental.** It turns the bones during the animation. The first version caused a crash; the present one has moved the arm in the game, but has not seen long use. Do not use it in mods for other people; let the NPC get up and play `IdleTake` instead.

The game has no animation of a seated person reaching for a table, and gestures for standing people (`IdleTake`, `AO_IdleTake`) throw it off the chair. So the framework stretches the arm out itself, over any pose and right to the thing:

```python
def taken() -> None:                       # the hand is at the thing now
    spf.set_disabled(dish_id, True)

await spf.reach_for(npc_id, dish_pos, taken)            # with the nearer hand
await spf.reach_for(npc_id, dish_pos, taken, hand="right")
```

- It takes about 1.6 seconds. When the arm is too short, the NPC leans forward; a thing too far away is only reached towards.
- `False` means the NPC is not loaded, dead or not a person. `taken` runs all the same, so that the scene does not get stuck.

### Dragging a Body

> **Experimental.** The body is moved by the physics of the game.

```python
result = await spf.drag_body(guard_id, body_id, (x, y, z))   # or a reference as the place
if result != "arrived":
    spf.log_info(f"the body was left on the way: {result}")
```

The NPC walks to the body, takes the nearer foot (`limb="hand"` for a hand) and drags it to the place. `drag_body` borrows the NPC by itself; inside `borrow_npcs` give it the borrowed one.

- Results: `"arrived"`, `"no way"`, `"refused"` (busy NPC, or the body cannot be taken), `"lost"`, `"interrupted"` (a fight, a talk), `"timeout"`. The body lies where it was let go, so try again later or leave it.
- A body that gets caught goes through the obstacle for a moment: `get_body_drag(npc).freed` counts it.
- `arm=False`: the NPC does not hold on with the hand, the arm swings as usual.
- For walks of your own: `start_body_drag`, `get_body_drag`, `stop_body_drag`.
- People only, one body for one NPC, near the player: far away there is no physics. Not through doors with a loading screen. Nothing of it is saved: after loading a save the NPC no longer holds the body.
- Leave the bodies of quests alone.

### Animations of Other Mods, Step by Step

**1. See how the mod adds animations.** Look into its folder, `meshes/actors/character/animations/`:

| What is there | What it is | What the script does |
|---|---|---|
| `OpenAnimationReplacer/` or `DynamicAnimationReplacer/` | **replacements** of vanilla animations on conditions | nothing: play the vanilla name, the mod puts its file in |
| `<Mod>/FNIS_<Mod>_List.txt` | **new names** (Nemesis, Pandora, FNIS) | plays them by name, steps 2–7 |
| `.hkx` files only | nobody has hooked them up | hook them up first, see "Files of your own" below |

**2. Run Nemesis or Pandora** after installing the mod. The game does not know the new names otherwise.

**3. Look the names up**, by a part of the name or of the mod's folder:

```python
for a in spf.list_mod_animations("ashe"):
    spf.log_info(f"{a.name} kind={a.kind} looping={a.looping} objects={a.objects} ready={a.ready}")
```

`ready=False` means the mod is installed but Nemesis was not run with it. The function reads files: call it once, not in every handler. For creatures use `actors="canine"` and other folders of `meshes/actors`. The replacements of step 1 are not listed.

**4. Try it in game.** Aim at a standing NPC and press the key:

```python
@spf.on_hotkey("F7", shift=True)
def _try(_ev) -> None:
    ref = spf.get_crosshair_ref()
    if ref is not None:
        _show(ref.form_id, "MM_Ashe_Wave")


@spf.async_task()
async def _show(npc_id: int, name: str) -> None:
    took = spf.play_animation(npc_id, name)          # False: no such name, or the NPC is busy
    await spf.sleep(0.7)
    for clip in spf.get_active_clips(npc_id) or []:  # what really plays
        spf.log_info(f"{took} {clip.animation} {clip.duration:.1f} s")
```

**5. Use it with a fallback.** Names from mods first, a vanilla one last. The game refuses an unknown name and the next one is tried:

```python
spf.play_any_animation(npc_id, "MM_Ashe_Wave", "IdleWave")           # the one that played, or None
await npc.perform(("MM_Ashe_Nod", "IdleExamine"), longest=3.0)       # on a borrowed NPC (borrow_npcs)
spf.AnimStep(("AO_KneelEnter", "IdlePrayCrouchedEnter"), seconds=4)  # a step of play_sequence
```

A busy or seated NPC refuses known names too, so `None` does not mean that the mod is missing.

**6. Stop it.** `spf.stop_animation(npc_id)` picks the way itself when a script started the animation. It depends on the kind:

| `kind` | What it is | What ends it |
|---|---|---|
| `b`, `o` | basic; with an object in hand | itself or `IdleForceDefaultState` |
| `ofa` | on top of movement | itself, `OffsetStop` or `IdleForceDefaultState` |
| `s`, `+` | a sequence: play `s`, the `+` parts do not play alone | `IdleForceDefaultState` |

While an animation of kind `b` or `o` plays, the NPC takes no other.

**7. Put the mod into `uses_mods`** of the [manifest](#2-module-structure-and-manifest): it goes to the requirements when you publish.

**Tried in game on NPCs** (name, seconds):

- Ashe - Crystal Heart: `MM_Ashe_Wave` 3, `MM_Ashe_Nod` 3, `MM_Ashe_ShakingHead` 4, `MM_Ashe_ClenchingFist` 4.5, `MM_Ashe_Gesturing` 6, `MM_Ashe_Swaying` 7, `MM_Ashe_PlayfulTalking` 7, `MM_Ashe_CrossingArms` 8, `MM_Ashe_Twirling` 9. Made for a female character: some look odd on men.
- Immersive Interactions: `AO_IdleTake` 1.7, `AO_OpenDoor` 2.7, `AO_PickUp` 2.7, `AO_PickupLow` 2.7, `AO_IdleLockPick` 4.1, `AO_Cut` 7.3, `AO_IdleKnock` 8, `AO_KneelEnter` 1, `AO_Tan` (loops), `AO_NoteStart` (reads until stopped).

**Files of your own (`.hkx`).** The framework does not load them, but there are two ways to hook them up:

- **As a replacement**, with Open Animation Replacer. Put a file named like the vanilla animation into `meshes/actors/character/animations/OpenAnimationReplacer/<My mod>/<Variant>/` and set the conditions in that mod's editor in game. The condition `IsInFaction` suits scripts: add the NPC to a faction of yours with `spf.set_faction_rank(npc_id, faction_id, 0)`, play the vanilla name, then `spf.remove_from_faction(npc_id, faction_id)`.
- **As a new name.** Put the files into `meshes/actors/character/animations/MyMod/` with a list `FNIS_MyMod_List.txt`, where the line `b -a MyMod_Wave wave.hkx` gives the kind, the name and the file (`-a`: does not loop). A behaviour file `FNIS_MyMod_Behavior.hkx` is needed too: FNIS for Modders makes it. Users then run Nemesis or Pandora.

Mind the copyright: do not pack animation files of others into your mod without permission, name their mod in the requirements.

**Keep in mind**

- The list may include animations of adult mods: use specific names, not random ones.
- Some mods play an animation themselves, on an effect: cast the spell of the mod then, do not send the event.

**Example: an NPC eats with the food in hand.** Eating Animations And Sounds SE marks a food with the keyword `EASkey_Bread` and shows it with the spell `aaz_Bread_Animation_SP`. The game always remembers keywords, and the spell is found by plugin name and id: neither the language nor the folder the mod is installed to matters.

```python
SPELLS = {"EASkey_Bread": 0x2AD43B, "EASkey_Ale": 0x2AD41E}  # aaz_…_Animation_SP


def eat(npc_id: int, food_id: int) -> bool:
    info = spf.get_form_details(food_id)
    local = next((SPELLS[k] for k in (info.keywords if info else ()) if k in SPELLS), 0)
    spell = spf.lookup_form_by_mod_and_id("TaberuAnimation.esp", local) if local else None
    return spell is not None and spf.cast_spell(npc_id, spell.form_id, npc_id)
```

- Tried on NPCs standing and on an ordinary chair. Who drinks on a seat must finish first: `stop_animation`. On a bar stool it does not start: let the NPC get up. The mod looks at the pose once, so check `get_active_clips` after 2 seconds (a file `EAS_…`); if it is not there, remove the effect (`dispel_spell`), try once more, then play a vanilla one.
- A standing NPC eats on the move and walks off: call `hold_position` for the meal.
- Do not send `EasStart` yourself: there is no food in hand, and a seated NPC stands up.
- **Mods made for the player ask the player, whoever eats.** For 25 dishes (stews, steaks) this mod shows the window `Use a table?`, which pauses the game. Its settings are `aaGlvMenuChair` and `aaGlvMenuTable`: 1 asks, 2 always uses tableware. Set 2 while the meal starts (`set_global_value`), then put the old value back, before `game_saving` too. An example: `tavern_meals/food_in_hand.py`.

---

## 11. Forms: Lookup, Clones, Edits

### Lookup

```python
f = spf.lookup_form_by_editor_id("IronSword")              # FormSnapshot | None
f = spf.lookup_form(0x00012EB7)                            # by full FormID
f = spf.lookup_form_by_mod_and_id("Skyrim.esm", 0x012EB7)  # by plugin and local ID
```

**FormID and stable keys.** A full FormID (`0x0A012345`) depends on load order. Whenever you persist a reference to a mod form, store `form.stable_key` (`"MyMod.esp|0x012345"`) and resolve it on load via `spf.resolve_stable_key(key)`. Forms from `Skyrim.esm` (index 00) do not depend on load order.

EditorID lookup works for forms whose EditorID is retained at runtime: weapons, armor, items, spells, quests, etc. For many references (REFR) and NPCs, EditorIDs are not available in-game. Use FormID or a stable key instead.

### A Script for Any Game Language

Players use different translations, so names are good for display only. Whatever a script looks up or checks should go by internal marks:

| To | Do not use | Works in any language |
|---|---|---|
| recognise an item or an NPC | `item.name == "Ale"` | FormID or `stable_key` |
| find a spell, an item, an NPC | `lookup_form_by_editor_id` (without powerofthree's Tweaks the game remembers EditorIDs of some forms only, keywords for one) | `lookup_form_by_mod_and_id("Mod.esp", 0x800)` |
| open a file of your own | the path of the mod folder: it differs with MO2, Vortex and manual installs | `Path(__file__).parent` |
| find the staff of an inn or a shop | names, and also `JobInnkeeperFaction`: in the plain game not every innkeeper has it | the place belongs to a faction or an NPC: `world.cell_owner_form_id`; the staff are its members, those who trade have a faction with `is_vendor` |
| tell a chair from a bed | keywords `ChairType…`: the mod Sonders Keyword Distribution adds them | `spf.get_form_details(furniture).furniture_use`: `"sit"`, `"sleep"`, `"lean"`; counters, cooking pots and walls have the keyword `FurnitureSpecial` |
| tell a table, a shelf, a barrel | its name or EditorID | the model file: `"table" in spf.get_form_details(base).model.lower()`, the same in every language |
| speak the language of the player | one set of lines for all | `spf.get_game_language()` (`"russian"`, `"english"`…), English as the fallback, and a choice in the settings |
| know that it snows | the EditorID of the weather | `spf.get_world().weather_kind`: `"snow"`, `"rain"`, `"cloudy"`, `"clear"` |
| tell a drink from food | "ale", "wine" in the name | `spf.get_form_details(item).consume_as == "drink"` (also `"food"`, `"potion"`, `"poison"`) |
| know that this is an inn | the word "inn" in the name | `"LocTypeInn" in spf.get_form_details(world.location_form_id).keywords` |
| know that this is food | words in the name | the keyword `VendorItemFood` |
| find somebody nearby | `player.find("Hulda")` | `player.go(0x1A66E)` |

Keep your own phrases in a dictionary by language, with English as the fallback:

```python
TEXTS = {"english": {"hi": "Hello!"}, "russian": {"hi": "Привет!"}}

@spf.async_task()
async def greet() -> None:
    language = await spf.call_papyrus_static("Utility", "GetINIString", "sLanguage:General")
    texts = TEXTS.get(str(language).lower(), TEXTS["english"])
    spf.show_notification(texts["hi"])
```

### Cloning and Edits

```python
base = spf.lookup_form_by_editor_id("IronSword")
clone = spf.clone_form(base.form_id)                 # new 0xFF… form
spf.set_form_name(clone.form_id, "Python Blade")
spf.set_form_weight(clone.form_id, 2.5)
spf.set_form_value(clone.form_id, 500)
spf.edit_weapon(clone.form_id, damage=30, speed=1.2, reach=1.0, stagger=0.8, crit=10)
spf.add_keyword_to_form(clone.form_id, "MagicDisallowEnchanting")
spf.add_item(spf.PLAYER_FORM_ID, clone.form_id, 1)
```

Armor: `spf.edit_armor(id, armor_rating)`. Spells: `spf.edit_spell(id, cost_override=..., charge_time=..., cast_duration=..., range_val=...)`.

### How Edits Survive Saving

SPF maintains a per-save **form journal**:
- **Editing a base form** (e.g. `IronSword` damage) affects only the current save. Loading another save restores the original values; loading this save again reapplies the edits.
- **Clones** are recreated when a save loads. The `forms_restored` event provides the mapping "clone key → FormID".
- **With `[Forms] persistent_clones = false`** (it is on by default) clones live until the game restarts. After restarting, the game strips them from inventories because it loads the save before SPF recreates them. When it is on (experimental), clones are pre-created with saved FormIDs and stay in inventories.
- A clone cannot be deleted at runtime. Never create clones in a loop or on every event: create one once and keep its key.

An edit of the template made before `clone_form` belongs to the clone too, also after a load.

Journal status: `spf.get_form_journal()` (number of edits and clones).

**Reference (REFR) edits** — position, disabled state, scale, locks, ownership — are saved by the game itself; the journal does not touch them.

---

## 12. Data Storage

```python
save = spf.get_save_storage()       # bound to the save, stored in its .skse cosave
glob = spf.get_global_storage()     # shared across all saves (storage/global.json)

save.set("kills", 10)
kills = save.get("kills", 0)
save.delete("kills")
save.keys()
glob.set("ui_scale", 1.25)
glob.save_global()                  # flush global.json right now (otherwise on exit)
```

- The namespace is the module `id`. Modules cannot see each other's data.
- Values must be JSON-serializable: `int`, `float`, `str`, `bool`, `None`, lists, dicts with string keys. Store FormIDs as ints, and mod form references as stable keys.
- Save storage is written into the cosave on game save and swapped on load. Total cap across all modules is up to 16 MiB, though you should keep it small.
- `NaN` and infinity are not valid JSON. Do not store them.

### Versions and Migrations

```python
def _v1_to_v2(data: dict) -> dict:
    data["kills"] = {"total": data.pop("kills", 0)}
    return data


save = spf.get_save_storage()
save.migrate(2, {1: _v1_to_v2})      # applies steps from the current version up to 2
```

Call `migrate` inside `game_loaded`: older saves will have a lower version.

---

## 13. Mechanics (Mechanic)

`Mechanic` is a base class for a gameplay mechanic with its own subscriptions, timers, cooldowns, and storage. Everything is cleaned up when the mechanic is disabled. Mechanics can be toggled on and off from the Control Center.

```python
import spf


@spf.mechanic("adrenaline")
class Adrenaline(spf.Mechanic):
    tick_interval = 1.0            # if set, calls on_tick

    def on_enable(self) -> None:
        self.on("actor_hit", self._on_hit)

    def on_disable(self) -> None:
        spf.log_info("adrenaline off")

    def _on_hit(self, ev: spf.EventContext) -> None:
        if not ev.payload["target_is_player"]:
            return
        p = spf.get_player()
        if p is None or p.health_pct > 0.25:
            return
        if not self.cooldown("burst", 30.0):     # False if still on cooldown
            return
        n = int(self.save_storage.get("count", 0)) + 1
        self.save_storage.set("count", n)
        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Stamina", 100)
        self.after(10.0, lambda: spf.show_notification("Adrenaline wore off"))

    def on_tick(self) -> None:
        ...
```

What the base class provides:

| Member | Description |
|---|---|
| `self.on(event, handler, priority=0)` | Subscription, automatically removed on disable. |
| `self.after(sec, cb)` / `self.every(sec, cb)` | Timers, automatically cancelled on disable. |
| `self.cooldown(key, sec)` | Returns `True` if cooldown elapsed, and restarts it. `clear_cooldown(key)` resets it. |
| `self.save_storage` / `self.global_storage` | Storage scoped to the mechanic's namespace. |
| `tick_interval` | `on_tick()` period in seconds. |
| `activate()` / `deactivate()` | Enable or disable programmatically. |

Helper classes:

- `spf.StateMachine` — finite state machine for multi-phase mechanics (`add_transition(event, source, target, guard=, action=)`, `trigger(event)`).
- `spf.StackCounter` — capped, decaying stack counter (`add`, `consume`, `count`).

Without the decorator: `spf.register_mechanic(MyMechanic("id"), auto_activate=False)`.

---

## 14. Form Behaviors (FormBehavior)

`FormBehavior` is a "virtual script" attached to forms—like a Papyrus script on an object, without an ESP. SPF matches events to forms automatically and creates a behavior instance per object.

```python
@spf.bind_behavior(editor_ids=("IronSword",))
class CursedSword(spf.FormBehavior):

    def on_equip(self, actor_id: int, equipped: bool, ev: spf.EventContext) -> None:
        if actor_id == spf.PLAYER_FORM_ID and equipped:
            n = int(self.state.get("equips", 0)) + 1
            self.state.set("equips", n)
            spf.show_notification(f"The sword is cursed (equipped {n} times)")

    def on_hit(self, cause_id: int, source_id: int, ev: spf.EventContext) -> None:
        ...
```

How to match forms (`bind_behavior` parameters; can be combined):

| Parameter | Example |
|---|---|
| `form_ids` | `(0x00012EB7,)` |
| `stable_keys` | `("MyMod.esp|0x000801",)` |
| `editor_ids` | `("IronSword", "SteelSword")` |
| `keywords` | `("ActorTypeDragon",)` — all forms carrying the keyword |
| `form_types` | Form types (`FormType` integers) |
| `predicate` | `lambda form_id, ev: ...` — custom check |
| `tick_interval` | `on_tick()` period for active instances |

Hooks (override only what you need):

| Hook | Source event |
|---|---|
| `on_attach()` | Instance created (first event for this form). If it raises, the instance is removed. |
| `on_hit(cause_id, source_id, ev)` | `actor_hit` on the object |
| `on_death(killer_id, ev)` | `actor_death` |
| `on_equip(actor_id, equipped, ev)` | `actor_equip` (item equipped or unequipped) |
| `on_activate(activator_id, ev)` | `actor_activate` |
| `on_combat_state(target_id, state, ev)` | `combat_state` |
| `on_magic_effect(caster_id, effect_id, ev)` | `magic_effect_apply` |
| `on_cell_attach(attached, ev)` | `cell_attach_detach` |
| `on_object_loaded(loaded, ev)` | `object_loaded` |
| `on_lock_changed(ev)` | `lock_changed` |
| `on_crosshair_focus(focused, ev)` | `crosshair_ref` |
| `on_tick()` | `tick_interval` timer |

Instance fields: `self.form_id`, `self.stable_key`, `self.behavior_id`, `self.state`. `self.state` is save-bound data scoped to the specific object: `get`, `set`, `delete`, `update`, `clear`.

If you add or remove keywords on a form used by a keyword-matched behavior, the cache updates automatically (`add_keyword_to_form` / `remove_keyword_from_form`).

---

## 15. Combat Damage Rules

Rules are evaluated in C++ **before** damage is applied, with zero Python latency:

```python
spf.add_damage_rule(
    "glass_cannon",
    attacker_player_only=True,
    multiplier=2.0,            # player deals double damage
)
spf.add_damage_rule(
    "bubble",
    target_player_only=True,
    cancel=True,               # total invulnerability
    duration_ms=5000,          # for 5 seconds
)
spf.remove_damage_rule("glass_cannon")
spf.list_damage_rules()
spf.clear_damage_rules()
```

Rule fields: `target_form_id`, `attacker_form_id`, `target_player_only`, `attacker_player_only`, `multiplier`, `flat_delta` (flat offset, can be negative), `cancel`, `duration_ms` (0 = permanent), `session_bound` (clear on load, default `True`).

To observe damage, listen to `pre_health_damage` (`original_damage`, `final_damage`, `cancelled`, `matched_rules`). It is informational only: the outcome has already been decided by the rules, so it is too late to alter damage in the handler.

Damage interception can be disabled with `[Runtime] combat_hook_enabled = false`.

---

## 16. UI: HUD, Windows, MCM

UI is rendered with ImGui over the game. Widgets are described declaratively: you add elements and call `update()`.

### HUD — On-Screen Overlay

```python
_hud = spf.HudPanel("my_hud", x=0.02, y=0.30, bg_alpha=0.4)


def _redraw() -> None:
    p = spf.get_player()
    if p is None:
        return
    _hud.clear_widgets()
    _hud.colored_text("Status", (1.0, 0.8, 0.3, 1.0))
    _hud.progress_bar(p.health_pct, overlay_text=f"HP {p.health:.0f}", width=180)
    _hud.text(f"Gold: {p.gold_count}")
    _hud.update()
    _hud.show()


def on_load() -> None:
    spf.every(0.5, _redraw)
```

`HudPanel` parameters:
- `x`, `y` — screen fractions by default (`normalized_pos=True`);
- `pivot_x`, `pivot_y` — anchor point;
- `width`, `height`, `bg_alpha`;
- `font_size`: letters in pixels before the scale of the menu, 8 to 200; 0 is that of the menu (18);
- `show_in_menus` — whether to display in menus;
- `hide_when_paused`.

HUD panels do not capture mouse input.

### Window

```python
win = spf.UiWindow("my_window", title="My Mod", width=360, height=240)
win.text("Hello").button("go", "Run", on_click=lambda _v: do_it())
win.update()
win.show()          # hide(), destroy()
```

### Words of an NPC as a subtitle

```python
spf.show_subtitle(npc_id, "Wait. That is mine!")      # stays as long as it takes to read
```

The line stands where the game shows speech, under the name of the speaker: do not add the name. It is shown even with subtitles off, for it has no voice. A new line of the same NPC replaces the old one. For events ("fine: 40") use `show_notification`.

Instead of an NPC you may give any name: `spf.show_subtitle("Voice", "Who is there?")`, or `""` for a line without a name. Such a line lives only in the HUD of the game: the next words of an NPC replace it, and mods with subtitles of their own do not show it.

### A line said aloud

```python
await spf.narrate("Welcome to Whiterun.", who="Narrator")
await spf.narrate("Follow me.", who="Claude", voice="Mark", volume=0.8, quiet=True)
spf.quiet_npcs(120)      # two minutes without voices and subtitles of NPCs; 0 ends it sooner
```

A subtitle under any name and a voice of Windows: no network, nothing to install. The voice is chosen by the language of the text; `voice` is a part of a name from `spf.voices()`, or `False` for the text alone. If that voice reads another language, a fitting one is taken. `sound="file.wav"` plays a recording of yours instead; `volume` does not change it. Over a menu the line becomes a plate by itself. `wait=False` does not wait for the end, `spf.stop_narration()` cuts it short.

- A new line cuts the old one short, whoever said it: for several in a row use `await`.
- `False` means "not said aloud": no voice for this language, or `voice=False`. The text is shown all the same.
- The volume of the game does not change the voice: it goes past the sound of the game.
- `quiet_npcs` lasts ten minutes at most. The settings of the player come back by themselves: with time, with your module, with another save, and while the journal with the settings is open.

**Voices of your own program.** Any generator of speech can be added: a folder `%LOCALAPPDATA%\TheElderPythonScrolls\voices\<name>` with a `voices.json`. Its voices appear in `spf.voices()` and in the list of the AI Assistant tab.

```json
{"name": "My voices", "command": ["python", "speak.py"],
 "voices": [{"id": "anna", "name": "Anna", "language": "en"}]}
```

The program reads one JSON line per thing to say from its standard input, `{"text", "voice", "file"}`, and writes a 16-bit wav to `file` (if it cannot: the reason to `file` + `.txt`). An empty `text` means "get ready with this voice", answered by an empty `.txt`. It must end when its input is closed.
- SPF runs `command` with the rights of the game: add only what you trust. SPF brings no programs and no voices; a copy of somebody's voice needs their consent.
- While the program gets ready, is busy, takes over 8 s or fails, a voice of Windows says the line. So the first line in a new voice usually comes from Windows.
- One program runs at a time; another voice chosen on the tab ends it.

### A question to the player

`spf.ask` shows the game's own message box with buttons and waits for the answer:

```python
async def order() -> None:
    choice = await spf.ask("What can I get you?", ["Bread (2)", "Ale (5)", "Nothing"], cancel=2)
    if choice == 0:
        ...
```

It returns the number of the button, from 0. There may be 1 to 10 buttons; more than three, or long ones, stand in a column. `cancel` is the button that Esc means; without it only an answer closes the box. `None` means no answer: a save was loaded, or the box could not be shown. The game stands still while the box is open. Call it only in an async task.

### Settings Page (MCM)

The page appears in the Control Center on the card of the script. The button "Back to defaults" below it restores the values from the code:

```python
_cfg = spf.get_global_storage()

page = (
    spf.McmPage("my_mcm", title="My Mod")
    .bind_storage(_cfg)                       # widget values persist automatically
    .collapsing_header("General")
    .checkbox("enabled", "Enable", True)
    .slider_float("mult", "Multiplier", 1.0, 0.1, 5.0)
    .slider_int("count", "Count", 3, 1, 10)
    .combo("mode", "Mode", ["Easy", "Hard"], 0)
    .input_text("name", "Name", "")
    .button("reset", "Reset", on_click=lambda _v: reset())
)
page.update()

enabled = page.get_widget_value("enabled", True)
```

### Widgets (Shared Across HUD, Windows, and MCM)

`text`, `colored_text`, `separator`, `spacing`, `same_line`, `collapsing_header`, `button`, `checkbox`, `slider_float`, `slider_int`, `combo`, `input_text`, `progress_bar`.

Interactive widgets accept `on_change` / `on_click`: the callback receives the new value. You can also subscribe via event:

```python
@spf.on_ui_action(surface_id="my_mcm", widget_id="mult")
def _mult_changed(ev: spf.EventContext) -> None:
    ...
```

A negative width (`width=-1`) stretches the widget across the full available width; `0` uses the default width.

`set_widget_value(id, value)` updates a value programmatically. `clear_widgets()` clears the layout before rebuilding; call `update()` after making changes.

Surfaces are destroyed automatically when the module unloads.

---

## 17. Papyrus: Calls, Events, Exports

New to Papyrus? The shortest way, with an example you can compile: [PAPYRUS_EN.md](PAPYRUS_EN.md).

### Calling Papyrus from Python

Calls are asynchronous: they return a `PapyrusFuture` that you `await` inside an async task.

```python
@spf.async_task()
async def demo() -> None:
    # static (global) function
    n = await spf.call_papyrus_static("Utility", "RandomInt", 1, 100)

    # object method: FormID + script name
    await spf.call_papyrus_method(spf.PLAYER_FORM_ID, "Actor", "SetActorValue", "Health", 200.0)

    # convenient proxies (spf.papyrus)
    po3 = spf.papyrus.script("PO3_SKSEFunctions")
    mod = await po3.GetActorValueModifier(spf.PLAYER_FORM_ID, 2, "Health")

    actor = spf.papyrus.bind(spf.PLAYER_FORM_ID, "Actor")
    lvl = await actor.GetLevel()
```

- Arguments are coerced to the live VM signature: `int`↔`float`, numbers → `bool`, ints → forms by FormID, lists → Papyrus arrays.
- Papyrus default parameter values exist only in source files. Proxies fill them in when the `.psc` is present (`Data/Scripts/Source` or `Data/Source/Scripts`). Otherwise, pass all arguments.
- Call errors (missing function, wrong argument count) raise an exception on `await`. A future with no reply for 30 s fails with an error.
- Fire-and-forget call: `spf.dispatch_papyrus_static(script, func)`.
- Inspecting what's in the VM: `spf.papyrus.describe("StorageUtil")`, `spf.papyrus.list_scripts()`, `spf.papyrus.available_extensions()`.
- Generate a typed Python module from `.psc` for IDE autocomplete: `spf.papyrus.generate_bindings([...], out_dir)`.
- Script properties: `spf.get_papyrus_property(script, prop, form_id=...)` / `spf.set_papyrus_property(script, prop, value, form_id=...)`. On write, the value is coerced to the property's declared type.

### Papyrus VM Events in Python

Any event the VM dispatches to scripts (`OnHit`, `OnActivate`, `OnUpdate`, …) can be observed:

```python
from spf import papyrus
from spf.events import bus


@spf.on(papyrus.event_key("OnActivate"))      # event name: "papyrus:onactivate"
def _on_activate(ev: spf.EventContext) -> None:
    form_id = ev.payload["form_id"]           # target object (0 if not a form)
    args = ev.payload["args"]                 # event arguments
    if not ev.payload["args_available"]:
        return                                # sent off the game thread: args unavailable
```

- `papyrus.event_key("*")` subscribes to all events. This is expensive—enable it only for debugging (see the `papyrus_event_spy` example).
- `ev.payload["args_available"] == False` means another plugin dispatched the event from its own thread and the arguments cannot be read safely.
- Events are observed passively: Papyrus scripts still receive them as normal.

### Calling Python from Papyrus

```python
@spf.papyrus_callable()                    # Papyrus name: "<module_id>.bonus"
def bonus(level: int, is_boss: bool) -> float:
    return level * (2.5 if is_boss else 1.0)


@spf.papyrus_callable("Loot.Pick")         # explicit global name
async def pick(actor_id: int) -> int:      # coroutines work too; Papyrus waits
    await spf.sleep(0.1)
    return 0x0001A66B
```

```papyrus
Float f = SPF_Bridge.CallPythonFloat("my_mod.bonus", "[12, true]")
Form  o = SPF_Bridge.CallPythonForm("Loot.Pick", "[20]")
String raw = SPF_Bridge.CallPython("my_mod.bonus", "[1, false]")     ; JSON result
```

- Arguments are passed as a JSON array inside a string.
- Variants: `CallPython` (JSON), `CallPythonString`, `CallPythonInt`, `CallPythonFloat`, `CallPythonBool`, `CallPythonForm` (returns a Form by FormID).
- Names are case-insensitive. Exports are unregistered when the module unloads.
- `NaN` and infinity are returned to Papyrus as `None`.

Other helpers in `SPF_Bridge.psc`:
- `EmitEvent(name, json)` — sends an event to the Python bus with `source="papyrus"`;
- `GetStorageString` / `SetStorageString` — access SPF storage;
- `PushChunk` / `GetChunk` — pass large payloads in chunks;
- `IsRuntimeReady()`, `GetVersion()`.

Source: `data/Source/Scripts/SPF_Bridge.psc`. Compiled `SPF_Bridge.pex` is included with the mod.

---

## 18. Batch Reads (Batch)

Each read is a separate round trip to the game thread. When you need many reads at once, group them into a batch: it executes in a single game-thread task within one frame.

```python
with spf.Batch() as b:
    player = b.get_player()
    enemy = b.get_actor(npc_id)
    dist = b.get_distance(npc_id)
    los = b.has_line_of_sight(npc_id)
# the batch has completed when exiting the with block
print(player.value.health, enemy.value.name, dist.value, los.value)

# or functionally
player, world = spf.read_many([("get_player",), ("get_world",)])
```

Results are converted identically to the standalone `spf.*` functions (`ActorSnapshot`, etc.). Only read queries are supported: `get_player`, `get_actor`, `get_actor_extended`, `get_actor_value`, `lookup_form`, `lookup_form_by_editor_id`, `lookup_form_by_mod_and_id`, `get_world`, `get_crosshair_ref`, `get_references_in_range`, `get_inventory`, `get_quest`, `get_form_details`, `get_ref_details`, `get_npc_ai_state`, `has_perk`, `has_spell`, `has_keyword`, `get_detection_level`, `get_graph_var_*`, `get_global_value`, `get_faction_rank`, `is_quest_stage_done`, `has_line_of_sight`, `is_hostile_to_actor`, `get_relationship_rank`, `get_faction_reaction`, `get_distance`, `get_heading_angle`, `has_magic_effect_with_keyword`, `form_list_has_form`.

---

## 19. Errors, Watchdog, Quarantine

- **Exceptions in handlers** are caught and written to the log and Control Center (Diagnostics) with a traceback. The game and other modules keep running.
- **Watchdog.** If a handler (or coroutine step) runs longer than `handler_timeout_ms` (2000 ms), `spf.guard.ScriptTimeout` is injected into it. It inherits from `BaseException`, so `except Exception` will **not** catch it—by design. Never catch bare `BaseException`.
- The watchdog cannot interrupt long-running native C code (for example, catastrophic `re` backtracking on a huge string): the exception fires once control returns to Python.
- **Quarantine.** A module is disabled after `quarantine_timeouts` (3) timeouts or `quarantine_error_streak` (10) consecutive errors. Any successful invocation resets the error streak. To bring the module back, fix the code and save the file (hot reload) or click Reload in the Control Center.
- Time spent waiting on the game thread inside SPF calls (reads, AI queries, third-party plugin commands) does **not** count toward the watchdog limit.

Handle expected failures locally:

```python
try:
    data = json.loads(text)
except ValueError:
    spf.log_warn("malformed data, skipping")
    return
```

---

## 20. Security: trust_level

The `trust_level` manifest field:

| Level | Blocked imports |
|---|---|
| `standard` (default) | `ctypes`, `_ctypes`, `cffi`, `subprocess`, `multiprocessing`, `_winapi`, `winreg`, `msvcrt`, `mmap`, `_thread`, `threading`, `signal`, `faulthandler`, `importlib`, `pip` |
| `restricted` | everything in `standard`, plus `socket`, `ssl`, `urllib`, `http`, `ftplib`, `smtplib`, `shutil`, `tempfile`, `zipfile`, `tarfile` |
| `trusted` | unrestricted, but allowed only for modules listed in `[Security] trusted_modules` in the INI |

A module can lower its trust level, but never raise it. `trusted` works only when the user explicitly adds the module to the INI.

This is a guardrail against accidents, not a security sandbox: CPython cannot be isolated in-process. For users: only install scripts from authors you trust.

The Python standard library is available: `json`, `math`, `random`, `re`, `collections`, `dataclasses`, `itertools`, `functools`, `datetime`, `pathlib`, `csv`, etc. Third-party `pip` packages are not supported. Pure-Python code can be placed inside the module folder and imported via relative imports.

---

## 21. Hot Reload

- Saving any `.py` or `spf_module.json` inside a module folder reloads **that module**. The reload waits until the file stops changing: 3 seconds after the last write (`[Runtime] debounce_ms`, 500 ms to 10 s). An editor that writes the file in several steps never hands half a script to the loader.
- **Under Mod Organizer 2** the scripts live in a mod folder (for example `mods\PyScr\PythonScripts\...`) and the game sees them through the virtual `Data`. The framework finds the real folder of each module and watches it directly, so edits made in the mod folder are picked up too. A new module folder is noticed within 5 seconds.
- During a reload:
  1. the module's subscriptions, timers, tasks, mechanics, behaviors, UI, hotkeys, and exports are unregistered;
  2. `on_unload()` is called;
  3. the code executes from scratch;
  4. `on_load()` is called.
- **Rollback.** If the new version fails to start (a syntax error, or an exception while the module runs or in `on_load()`), the previous version keeps running. The module is not quarantined; the Control Center shows "Active (old version)" with the error in the tooltip and in the module log. The next good save applies as usual. The Reload button does not roll back: it loads what is on disk.
- **Module-level variables are reset.** Keep anything that must survive a reload in storage.
- Helper files inside the module folder are reloaded too (see [Section 2](#2-module-structure-and-manifest)).
- A new script folder loads by itself after a few seconds, without a restart. A deleted folder unloads its module. The folder name may differ from the `id` in the manifest.
- Edits of the library itself (`lib/spf`) are picked up too: it starts anew together with all modules. When the new version has an error, the old one keeps running. Changes to the core (`SkyrimPythonFrameworkCore.dll`) require restarting the game.
- To disable: `[Runtime] hot_reload = false`, or `"reloadable": false` in a module's manifest.

Because a module reloads while a game is already loaded, `game_loaded` will not fire again after reload. If your module needs in-game initialization, run it in `on_load()` as well after checking that the player exists:

```python
def _init_world() -> None:
    ...


@spf.on("game_loaded")
def _on_loaded(_ev) -> None:
    _init_world()


def on_load() -> None:
    if spf.get_player() is not None:    # mid-game reload
        _init_world()
```

### Translating a script

Write the name, the description and the labels of settings in English: every player will cope with it. Put translations next to the script, in `lang/<code>.json`, for example `lang/ru.json`:

```json
{
  "Hands Off": "Руки прочь",
  "Fine, at least (gold)": "Наименьший штраф, золотых"
}
```

- The key is the English text word for word, as in `spf_module.json` or in the `McmPage`. The Control Center shows the translation in the language of the menu by itself.
- Translate your own messages with `spf.tr`: `spf.show_notification(spf.tr("The guard is coming"))`.
- What the file does not have stays English. Changes in the file are seen within a second, without a restart.

---

## 22. Debugging and Control Center

**Shift+F5** opens the Control Center. Tabs:

| Tab | Contents |
|---|---|
| Scripts | On the left a list by groups with a search. On the right the card of the selected script: the switch, the description, its `McmPage` pages, keys, Log, Edit the code. "+ New group" under the search makes a group; a script goes there by dragging it, or by the "Group" line of its card. The "..." button restarts the script or deletes it. The "..." of a group turns it on or off as a whole, renames and moves it. |
| AI Assistant | Connecting Claude and other AIs, and what they do: [CONNECT_AI_EN.md](CONNECT_AI_EN.md). |
| Settings | Language, size of the menu, all hotkeys, restarting all scripts. |
| For developers | State of the runtime, load by scripts, events, the Python console, the inspector, the Papyrus explorer. |

To the right of the tabs you see whether everything works. If a script has an error, its name is there, and a click opens its card.

**Log of a script** (the **Log** button on its card) is a separate window showing what one module does. Pick the module in the list at the top. It collects:

- everything the module writes with `spf.log_*` and `print`;
- every event its handlers received, one line with the fields (`ref_id=0x000A2C94 pos=(...)`);
- errors and timeouts of its handlers, and being quarantined;
- framework notes: loaded, not reloaded (error), rolled back to the previous version.

Lines are coloured by kind, and each kind can be hidden with its checkbox. There is a text filter, Pause, Follow (scroll with new lines), Clear and Copy (to the clipboard). The last 1000 lines per module are kept until the game is restarted. In SKSE Menu Framework this is the "Module Log" page.

**Save as a mod** (a button on the card of a script). Type a name and choose the group in which other players will see the script (the one of the manifest at first; your own list and the script do not change). `<name>.zip` appears beside the SKSE logs, in `Documents\My Games\Skyrim Special Edition\SKSE\SPF_Mods`. Mod Organizer 2 or Vortex installs it like any other mod, and it is good for sharing the script. Inside are `PythonScripts/<script>` with all its files (no caches) and `SKSE/Plugins/SkyrimPythonFramework/about/<script>.txt` with the description and what it needs. The script itself stays where it is; the settings the player chose are not in the archive, nor are files outside its folder (`.esp`, `.pex`).

**Deleting a script** ("..." → "Delete the script", with a confirmation). The module is unloaded and its folder is moved to the Windows Recycle Bin, where it can be restored. Under MO2 the real folder inside the mod that holds the script is removed. The module's Control Center settings (enabled, category, remapped hotkeys) are forgotten too. Only a module folder directly inside `PythonScripts` can be deleted.

**SKSE Menu Framework.** If SKSE Menu Framework is installed, all of these tabs also appear inside its menu under the **Python Scrolls** section. Your `McmPage` pages show up there automatically ("Scripts" page)—no extra registration required. Differences:

- the **Edit** button opens our panel with the script editor (close the SMF menu manually afterward);
- SMF is built against an older Dear ImGui (1.90.8): all widgets listed above work, though custom element colors may render slightly differently;
- section titles in SMF are always in English.

Without SMF, everything works as before via Shift+F5.

Logging: `spf.log_debug` / `log_info` / `log_warn` / `log_error`. Messages go to `SkyrimPythonFramework.log` and Diagnostics. Threshold is controlled by `[Security] log_level`.

**Module toggles and categories.** User choices are stored in `SKSE/Plugins/SkyrimPythonFramework/module_settings.json` and override the manifest's `enabled` field, so updating a module won't reset them. Toggling a module takes effect immediately without restarting the game. Categories are user-managed; `category` in the manifest is just a default hint: a missing group is created. When the player renamed a group, scripts that ask for its old name go to the renamed one; a removed group does not come back until the player creates it again.

Useful functions:
- `spf.get_perf_snapshot()` — queue counters and drain timings;
- `spf.get_recent_diagnostics()` — recent diagnostic entries;
- `spf.get_session_info()`;
- `spf.get_config()`;
- `spf.get_paths()`.

**`mod_event` event** (SKSE `ModCallbackEvent` from other plugins): `payload` has `event_name`, `str_arg`, `num_arg`, `sender_form_id`. Some plugins (such as dMenu) send garbage sender pointers in this event; the framework discards invalid values, so `sender_form_id == 0` and `num_arg == 0.0` are normal—check `event_name`.

The console is handy for quick experiments: `spf.get_player()`, `spf.get_inventory()`, `spf.lookup_form_by_editor_id("IronSword")`.

---

## 23. Developing Outside the Game: IDE, Tests

The SDK can be imported outside the game: when the native backend is absent, an offline stub is loaded automatically. That means you can lint scripts and run `pytest` tests offline.

- **IDE autocomplete.** Add the path to `lib` (or `python/` in the SPF repository) to Pyright/Pylance `extraPaths`.
- **Tests.** Put mechanic logic in pure functions (without `spf` calls) and test them separately. Handlers can also be invoked directly by passing a constructed `EventContext`:

```python
from spf.types import EventContext

ev = EventContext(name="actor_hit", source="test", timestamp_ms=0, session_gen=1,
                  payload={"target_is_player": True, "is_power_attack": True})
my_module._ouch(ev)
```

- Ruff and Pyright work seamlessly with SPF modules. Type annotations in the SDK are complete.

---

## 24. Performance

- Subscribe only to events you need. `actor_hit`, `magic_effect_apply`, and `papyrus:*` fire heavily during combat.
- Filter **before** reading state: check `ev.payload` first, then call `get_actor()`.
- Use `throttle_sec` for events you don't need to react to every single time.
- Group bulk reads with `Batch` / `read_many`.
- Don't poll the world every 0.1 s if an event exists for it.
- Break up long computations with `await spf.sleep(0)` to yield to other modules.
- Watch Avg / Max ms in the Control Center. Red numbers mean it's time to optimize.
- Python-initiated mutations run within `game_thread_budget_us` (1.5 ms per frame). A thousand mutations queued at once will spread across several frames without tanking FPS.

---

## 25. Common Mistakes

| Symptom | Cause & Fix |
|---|---|
| `get_player()` returned `None` in `on_load()` | The game is still at the main menu. Use `game_loaded`. |
| `AttributeError: 'NoneType' …` during load or menus | A read returned `None` (timeout or loading screen). Check for `None`. |
| Game feels sluggish, all modules stall | `time.sleep()` or a long loop inside a handler. Use `await spf.sleep()` and timers. |
| `ScriptTimeout` in log, module quarantined | Handler ran longer than 2 s. Split the work into steps. |
| `ImportError: … blocked by trust_level` | Import blocked by trust level (see [Section 20](#20-security-trust_level)). |
| Reading immediately after `set_*` returns the old value | Mutations apply on the next frame. Wait (`await spf.sleep(0.05)`) or avoid re-reading. |
| Clone vanished after restarting the game | Switch `[Forms] persistent_clones` on: without it clones last one game run (see [Section 11](#11-forms-lookup-clones-edits)). |
| A form edit leaked into another save | This shouldn't happen: the form journal reverts edits. If modified outside `spf` (e.g. via Papyrus), the journal doesn't track it. |
| Timer keeps firing at the main menu | Timers live with the module, not the save. Cancel them in `game_pre_load`. |
| Data isn't shared across saves | `get_save_storage()` is save-bound. Use `get_global_storage()` for shared data. |
| Hotkey doesn't trigger | Combo is taken by another module (visible in the Control Center), or key isn't in the named key list (pass a VK code). |
| `SPF_Bridge.CallPython*` returns empty/none | Export name mismatch (`<module_id>.<function>`), module is quarantined, or arguments aren't a JSON array. |

---

## 26. Event Reference

Fields common to many events: `*_id` — FormID (0 if none); `*_is_player` — boolean indicating the player.

| Event | `payload` fields |
|---|---|
| `actor_hit` | `target_id`, `cause_id`, `source_id` (weapon or spell), `projectile_id`, `is_power_attack`, `is_sneak_attack`, `is_bash`, `is_blocked`, `target_is_player`, `cause_is_player` |
| `combat_state` | `actor_id`, `target_id`, `state` (`none`, `combat`, `searching`), `state_code`, `actor_is_player`, `target_is_player` |
| `actor_equip` | `actor_id`, `base_id`, `original_ref_id`, `unique_id`, `equipped`, `actor_is_player` |
| `actor_death` | `actor_id`, `killer_id`, `dead` (`False` = dying started, `True` = dead), `actor_is_player`, `killer_is_player` |
| `container_changed` | `old_container_id`, `new_container_id`, `item_id`, `count`, `unique_id`, `involves_player` |
| `magic_effect_apply` | `target_id`, `caster_id`, `effect_id`, `target_is_player`, `caster_is_player` |
| `spell_cast` | a spell was cast: `caster_id`, `spell_id`, `caster_is_player` |
| `cell_attach_detach` | `ref_id`, `attached` |
| `menu_open_close` | `menu_name`, `opening`, `game_paused` |
| `mod_event` | `event_name`, `str_arg`, `num_arg`, `sender_form_id` |
| `actor_activate` | `target_id`, `activator_id`, `target_is_player`, `activator_is_player` |
| `quest_stage` | `quest_id`, `stage`, `item_index` |
| `lock_changed` | `ref_id` |
| `object_loaded` | `ref_id`, `loaded` |
| `fast_travel_end` | `hours_elapsed` |
| `actor_action` | `actor_id`, `source_id`, `action_type`, `action_name` (`weapon_swing`, `spell_cast`, `spell_fire`, `voice_cast`, `voice_fire`, `bow_draw`, `bow_release`, `begin_draw`, `end_draw`, `begin_sheathe`, `end_sheathe`), `slot`, `actor_is_player` |
| `crosshair_ref` | `ref_id`, `has_ref`, `name`, `is_actor` |
| `camera_state` | `old_state`, `new_state` |
| `projectile_impact` | fires the frame a projectile first hits something: `ref_id`, `base_id`, `shooter_id`, `shooter_is_player`, `kind` (`arrow`, `missile`, `grenade`, `beam`, `flame`, `cone`, `barrier`), `origin`, `prev_pos`, `pos`, `velocity` (each `{x,y,z}`), `living_time`, `impact_pos`, `impact_ref_id` (0 = ground/static). Grass and tree crowns have no collision: test the leg `prev_pos -> impact_pos` yourself |
| `anim:…`, `animcmd:…` | animation events and commands: `actor_id`, `event`, `payload`, `actor_is_player`; commands add `command`, `args`. Subscribe with `on_animation_event` and `on_animation_command` |
| `npc_travel_end` | a `travel_to` or `use_furniture` journey is over: `actor_id`, `result`, `arrived`, `destination_id` (0 for a point), `seconds`, `pos` (`{x,y,z}`), `owner` (module id) |
| `npc_turn_end` | a `turn_to` turn is over: `actor_id`, `result`, `degrees_left`, `owner` |
| `npc_borrowed`, `npc_returned` | a module took an NPC with `borrow_npcs` or gave it back: `actor_id`, `owner` |
| `furniture_use` | sat, lay down, got up, began to work: `actor_id`, `furniture_id`, `entered`, `actor_is_player` |
| `location_changed` | an NPC or the player went to another place: `actor_id`, `old_location_id`, `new_location_id`, `name`, `actor_is_player` |
| `player_cell` | the player entered a cell or left it: `cell_id`, `entered` |
| `weather_changed` | `weather_id`, `old_weather_id`, `kind` (`snow`, `rain`, `cloudy`, `clear`) |
| `open_close` | a door or a chest: `ref_id`, `actor_id`, `opened`, `actor_is_player` |
| `object_grabbed` | the player grabbed a thing or let go: `ref_id`, `grabbed`. A thing stuck inside the character gives "grabbed, let go" many times a second |
| `npc_line` | an NPC near by began or ended a line of the game: `actor_id`, `info_id`, `started` |
| `player_wrote` | the player wrote a line to the AI assistant in its window in the game: `number`, `text`, `time`. For reading only: a script that sends this event writes nothing to the AI. It comes when the line is sent, not when the AI has read it |
| `sleep_end`, `wait_end` | `interrupted` |
| `bleedout` | fell on a knee: `actor_id`, `actor_is_player` |
| `tracked_stat` | a statistic of the game changed, like "Items Stolen", "Locks Picked": `stat`, `value` |
| `level_up`, `skill_up` | `level` (comes when the menu of the new level opens, not from the console `advlevel`); `skill` (`OneHanded`, the same in every language), `name` (in the language of the game), `skill_code`; many may come at once |
| `location_discovered` | a place was found on the map: `name`, `world` |
| `item_crafted`, `item_harvested` | `item_id`; `item_id`, `actor_id`, `actor_is_player` |
| `book_read`, `player_shout` | `book_id`, `teaches`; `shout_id` |
| `critical_hit`, `disarmed`, `soul_trapped` | `actor_id`, `weapon_id`, `sneak`; `actor_id`, `target_id` |
| `question_answered` | the player pressed a button in the box of `spf.ask`: `question_id`, `button` |
| `screenshot_saved` | a picture is ready or failed: `name`, `ok`, `path`, `width`, `height`, `error`, for a film also `times` (easier: `await spf.take_screenshot()`) |
| `projectile_expired` | a projectile vanished without any impact; same fields without `impact_*` |
| `pre_health_damage` | `target_id`, `attacker_id`, `target_is_player`, `attacker_is_player`, `original_damage`, `final_damage`, `cancelled`, `matched_rules` |
| `key_down` | `vk`, `scan_code`, `key`, `shift`, `ctrl`, `alt` |
| `papyrus:<event>` | `event`, `broadcast`, `vm_handle`, `form_id`, `args_available`, `args` |
| `ui_action` | widget events (easier via `on_ui_action`) |
| `game_pre_load`, `game_loaded` (`success`), `new_game`, `game_saving`, `data_loaded` | see [Section 3](#3-module-and-game-lifecycle) |
| `forms_restored` | `applied`, `failed`, `clones` |
| custom events | whatever you passed to `emit_event` or `SPF_Bridge.EmitEvent` |

---

## 27. INI Settings

File: `Data/SKSE/Plugins/SkyrimPythonFramework.ini`.

| Section / key | Default | Description |
|---|---|---|
| `[Runtime] enabled` | `true` | Enable SPF. |
| `python_home` | empty | Path to Python runtime. Empty = embedded. Relative paths resolve from the game folder, then `Data`. |
| `scripts_dir` | empty | Modules folder. Empty = `Data/PythonScripts`. Relative paths resolve from `Data`. |
| `hot_reload` | `true` | Hot reload. |
| `debounce_ms` | `3000` | How long a file must stay unchanged before the module reloads (500–10000). |
| `write_bytecode` | `false` | Write `__pycache__`. |
| `combat_hook_enabled` | `true` | Damage hook (damage rules, `pre_health_damage`). |
| `[Forms] persistent_clones` | `true` | Experimental: clones survive game restarts. |
| `[Performance] game_thread_budget_us` | `1500` | Per-frame game-thread budget for Python tasks. |
| `sync_query_timeout_ms` | `750` | Synchronous read timeout. |
| `max_event_queue` / `max_task_queue` | `2048` / `1024` | Queue capacities. |
| `event_batch_size` | `64` | Events drained per pass. |
| `[Security] default_trust_level` | `standard` | Default level for manifests without an explicit value. |
| `trusted_modules` | empty | Modules allowed to use `trusted` (comma-separated). |
| `handler_timeout_ms` | `2000` | Watchdog limit; `0` disables it. |
| `quarantine_error_streak` | `10` | Consecutive errors before quarantine; `0` = never. |
| `quarantine_timeouts` | `3` | Timeouts before quarantine; `0` = never. |
| `log_level` | `info` | `trace`, `debug`, `info`, `warn`, `error`. |
| `[UI] enabled` | `true` | Control Center and overlay. |
| `toggle_vk`, `toggle_shift`, `toggle_ctrl`, `toggle_alt` | `116` (F5), Shift | Control Center toggle hotkey. |
| `scale` | `1.0` | UI scale. |

---

## Examples

The archive of the mod holds no scripts. Examples are in the [repository](https://github.com/Alhimik198/SkyrimPythonFramework); copy the folder of an example into `Data/PythonScripts`. Begin with `examples/auto_heal` (events, timers, settings) and `examples/starter_spells` (things given once per save). The others are for developers:
- `python/examples/`: `hello_player`, `come_here`, `half_health_test`, `scared_of_shootings`, `last_stand_mechanic`, `combat_ward_mechanic`, `hud_mcm_behavior_demo`;
- `examples/`: `arena_trial`, `python_blacksmith`, `papyrus_event_spy`, `watchdog_test`, `clone_lab`.
