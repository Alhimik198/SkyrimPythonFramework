# The Elder Python Scrolls (SPF)

Universal runtime scripting and gameplay mechanics framework for **Skyrim Special Edition (1.5.97)** and **Anniversary Edition (1.6.x)** built with **C++23**, **SKSE64**, **CommonLibSSE-NG**, **Embedded CPython 3.13**, **pybind11**, and **Dear ImGui (DX11)**.

SPF follows a **Runtime-First Architecture**: developers write, lint, and type-check Python modules externally in **Cursor**, **VS Code**, or **Pyright**, execute/hot-reload them inside a running Skyrim session, inspect live state in the Shift+F5 ImGui Runtime Control Center, and package MO2-ready release archives with `tools/package_release.py`.

## Key Capabilities (P0 + P1 + P2 + P3 CLI Ready for Deployment)

- **AI Assistant (MCP)** — any player connects their own Claude, Codex or Cursor with one button; the AI sees and plays the running game, works in the Control Center and writes scripts. See [CONNECT_AI_EN.md](docs/CONNECT_AI_EN.md).
- **Two-DLL Isolated CPython 3.13 Boot (`SkyrimPythonFramework.dll` + `SkyrimPythonFrameworkCore.dll`)** — pure-Win32 SKSE bootstrap proxy resolves and preloads `python313.dll` from `Data/SKSE/Plugins/SkyrimPythonFramework/python/` (or INI/PATH/registry) before loading `SkyrimPythonFrameworkCore.dll`, eliminating MSVC `LNK1194` delay-load limits and silent SKSE Error 126 crashes.
- **Game Thread Dispatcher & Safe Object Wrappers** — bounded mutation queue (`1.5 ms` frame budget), GIL-free synchronous read queries (`get_player`, `get_actor`, `get_actor_extended`, `has_perk/spell/keyword`, `get_detection_level`, `get_references_in_range`, `get_graph_var_*`, `get_inventory`), `SessionManager` generation stamps, and `FormID`/`ObjectRefHandle` validation.
- **Universal Event Engine (`spf.events`)** — 17+ native/SKSE event sinks (`actor_hit`, `actor_activate`, `actor_action`, `quest_stage`, `crosshair_ref`, `camera_state`, `mod_event`, `menu_open_close`, etc.) + lifecycle + synthetic events, priority ordering, predicates, per-subscriber throttling, auto-spawned `async def` handlers, and microsecond handler profiling.
- **Cooperative `async/await` & Zero-CK `FormBehavior` (`spf.tasks`, `spf.behaviors`)** — non-blocking `await spf.sleep()`, `await spf.wait_for_event()`, `await spf.call_papyrus_*()` coroutines and virtual `@spf.bind_behavior(...)` Python scripts with persistent save-bound per-instance state without Creation Kit ESP edits.
- **Reversible NPC control (`spf.npc_control`)** — package override and package list edits, stand still / follow with an offset, pinned combat target, combat block, denied combat actions, sneaking, voice, home and actor value overrides; everything is put back when the module unloads.
- **Animation events (`spf.animation`)** — react to `weaponSwing`, `HitFrame`, footsteps; call scripts from animation annotations; play sequences that clean up after themselves.
- **Universal AI, Actor, Package, Crime & World APIs (`GameApi v5` / `spf.actor_ai`)** — works both with and without `.esp` quests: `has_line_of_sight`, `is_hostile_to_actor`, `get_relationship_rank`, `get_faction_reaction`, `get_heading_angle`, `get_distance`, `initiate_flee`, `put_created_package`, `set_run_once_package`, `end_interrupt_package`, headtracking, `draw_weapon`, `set_dont_move`, `set_expression`, `play_idle`, `clear_quest_alias`, crime gold/alarms, FormLists, reference locks/owners/shaders/navmesh, audio, and `say_topic` / `send_assault_alarm`.
- **Runtime Form Authoring & Native World Control (`spf.api`)** — `clone_form`, `get_form_details`, `get_ref_details`, `edit_weapon`, `edit_armor`, `edit_spell`, `set_form_name`/`value`/`weight`, `add/remove_keyword_to_form`, globals, factions, weather overrides, dialogue, quests/aliases, `place_at_me`, and `set_essential`/`set_protected`.
- **Combat Pre-Damage Rule Engine (`CombatHook`)** — thread-safe `CombatRuleEngine` evaluating multipliers, flat deltas, cancellations, and expirations synchronously inside `HandleHealthDamage` (`0x104`) without touching the Python GIL.
- **Magic, Equipment & Animation APIs (`spf.api`)** — `add_spell`, `remove_spell`, `cast_spell`, `dispel_spell`, `equip_item`, `unequip_item`, `equip_spell`, `equip_shout`, `set_graph_var_*`, `send_animation_event`.
- **Bidirectional Typed Papyrus Bridge (`SPF_Bridge`)** — `SPF_Bridge.psc` native functions (`EmitEvent`, `EmitEventWithForm`, chunk mailbox `PushChunk`/`GetChunk` >128-element bypass), `vm_handle` calls, `get/set_papyrus_property`, `call_papyrus_chunked`, and `generate_papyrus_bridge_script`.
- **Third-Party SKSE C ABI SDK (`SpfPluginApi.h`)** — `SPF_MSG_REQUEST_API` command registration (`PluginRegistry`), runtime invocation (`spf.invoke_plugin_command`), optional Skyrim plugin probing (`PapyrusExtenderSSE`, `PapyrusUtil`, `TrueHUD`), and automatic `.pyi` stub generation (`spf.generate_plugin_stubs`).
- **Script Safety** — watchdog interrupts runaway handlers, misbehaving modules are auto-quarantined, per-module CPU stats in the Control Center, and `trust_level` import guard (`standard` blocks `ctypes`/`subprocess`/`threading`...).
- **Papyrus -> Python calls** — latent `SPF_Bridge.CallPython*("module.func", "[args]")` natives let any Papyrus mod call a `@spf.papyrus_callable()` Python function and wait for its return value (like `Utility.Wait`).
- **Persisted Form Edits (`FormJournal`)** — clones and form edits are written to the cosave (`'SPFJ'`), replayed after load (`forms_restored` event), and reverted between saves.
- **Zero-JSON Event Path & Timer-Driven Worker** — events reach Python as dicts built directly via pybind; the worker sleeps until the nearest timer (1-250 ms) instead of polling.
- **Batched Reads (`spf.Batch`)** — dozens of game reads in a single game-thread round trip instead of one frame wait per read.
- **Papyrus Event Forwarding** — `@spf.papyrus.on_event("OnActorKilled")` receives vanilla and extension-plugin Papyrus events via a `VirtualMachine::SendEvent` hook, no ESP.
- **Universal Papyrus Interop (`spf.papyrus`)** — call any Papyrus function, including natives added by other SKSE plugins (PapyrusExtender, PapyrusUtil, JContainers, ConsoleUtil...) via `papyrus.script("PO3_SKSEFunctions").Func(...)`; arguments coerced from the live VM signature, defaults filled from `.psc`, typed bindings generator, and live VM introspection.
- **In-Game ImGui DX11 Control Center, HUDs & MCM (`spf.ui`)** — a list of scripts with a card for each (switch, description, `McmPage` settings with auto `ScopedStorage` binding, keys, log), developer tools incl. **Papyrus Explorer**, click-through always-visible `HudPanel` overlays rendered independently of `Shift+F5`, and toggleable standalone `UiWindow` dialogs.
- **Dependency-Aware Hot Reload (`spf.hot_reload`)** — `ReadDirectoryChangesW` + `mtime` polling watcher, pre-compile syntax rollback, direct AST `code` execution bypassing stale `.pyc` `mtime`/length collisions, topological cascade reload, and full owner cleanup (events, timers, async tasks, behaviors, hotkeys, combat rules, UI surfaces).
- **Mechanics & Persistent Storage (`spf.mechanics`, `spf.storage`)** — `Mechanic`, `StateMachine`, `StackCounter`, cooldowns, scoped JSON store (`save:<id>` cosave `'SPFS'` + `global:<id>`), and versioned schema migrations.
- **External IDE Support & MO2 Release Packaging** — `.pyi` type stubs (`python/typings/spf/`), example modules (`hello_player`, `last_stand_mechanic`, `combat_ward_mechanic`, `come_here`, `scared_of_shootings`, `hud_mcm_behavior_demo`), `pyproject.toml`, `pyrightconfig.json`, C++ `CTest` (`spf_unit_tests`), Ruff, `pytest`, and `tools/package_release.py`.

## Repository Layout

```text
SkyrimPythonFramework/
├── CMakeLists.txt
├── CMakePresets.json
├── build.bat
├── config/
│   └── SkyrimPythonFramework.ini
├── data/
│   └── Source/Scripts/SPF_Bridge.psc
├── docs/
│   ├── API_CAPABILITY_MATRIX.md
│   ├── API_REFERENCE.md
│   ├── ARCHITECTURE.md
│   ├── CHANGELOG.md
│   ├── DEPENDENCIES.md
│   ├── DEVELOPMENT_ROADMAP.md
│   ├── IMPLEMENTATION_STATUS.md
│   ├── LICENSE_AUDIT.md
│   ├── MOD_DESCRIPTION.md
│   ├── PAPYRUS_INTEGRATION.md
│   ├── SCRIPTING_GUIDE.md
│   ├── SCRIPTING_GUIDE_EN.md
│   └── THREADING_MODEL.md
├── include/
│   ├── Core/        (Config, Diagnostics, PatchGuard, Paths, SessionManager, StringUtils)
│   ├── Engine/      (CombatHook, CombatRuleEngine, EventBridge, GameApi, GameThreadDispatcher, ObjectHandle)
│   ├── Papyrus/     (PapyrusBridge)
│   ├── Persistence/ (StorageEngine)
│   ├── Runtime/     (FileWatcher, NativeBindings, PluginRegistry, PythonLoader, PythonRuntime, RuntimeTelemetry)
│   ├── SDK/         (SpfPluginApi.h)
│   ├── UI/          (ControlCenter)
│   └── PCH.h
├── src/
│   ├── Bootstrap/   (BootstrapMain.cpp)
│   └── ...
├── tests/
│   └── cpp/test_main.cpp
│   ├── python/
│   │   ├── spf/
│   │   ├── typings/spf/
│   │   ├── examples/    (hello_player, last_stand_mechanic, combat_ward_mechanic, come_here, scared_of_shootings, hud_mcm_behavior_demo)
│   │   └── tests/
└── tools/
    ├── prepare_embedded_python.py
    └── package_release.py
```

## Building, Offline Tests & Release Packaging

Requires Visual Studio 2022 (`x64`, MSVC `14.44`), CMake `>= 3.23`, `vcpkg` (`D:\vcpkg`) with `x64-windows-static-md`, CommonLibSSE-NG (`..\donors\CommonLibSSE-NG-alandtse`), and Python 3.13 + `pybind11`.

```powershell
# 1. Compile Release binaries + C++ unit test executable
.\build.bat

# 2. Run native C++ offline unit tests
ctest --test-dir build -C Release --output-on-failure

# 3. Lint Python SDK & tooling and run Python mock tests
ruff check python tools
pytest -v python/tests

# 4. Stage an MO2-ready release folder + zip + SHA-256 manifest under dist/
#    --download-python bundles the pinned CPython 3.13.5 embeddable runtime (SHA-256 checked),
#    unpacked into SKSE/Plugins/SkyrimPythonFramework/python (stdlib in Lib/, no nested zip,
#    no python.exe), so end users need no Python install. Leave python_home empty to use it.
python -m tools.package_release --download-python
```

Output binaries:
- `build\Release\SkyrimPythonFramework.dll` (SKSE bootstrap proxy)
- `build\Release\SkyrimPythonFramework\SkyrimPythonFrameworkCore.dll` (core runtime + `pybind11` + ImGui DX11)
- `build\Release\spf_unit_tests.exe` (offline C++23 unit test suite)
- `dist\SkyrimPythonFramework-0.1.3.zip` (MO2-ready archive generated by `tools/package_release.py`)

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). NPC control builds on [APMF](https://github.com/marthofdoom/APMF), [Horde](https://github.com/heathbrownkeyworks/Horde) and PKID, animation events on [Payload Interpreter](https://github.com/D7ry/PayloadInterpreter); credits and license texts are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
