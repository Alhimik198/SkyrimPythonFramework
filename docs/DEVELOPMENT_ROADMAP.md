# Development Roadmap — The Elder Python Scrolls (SPF)

Aligned with `consept.txt` Section 18 (`P0 -> P1 -> P2 -> P3`).

## Phase P0 — Runtime Foundation *(Code Complete & Offline Verified)*
- [x] Technical audit & architecture docs (`ARCHITECTURE.md`, `API_CAPABILITY_MATRIX.md`, `THREADING_MODEL.md`, `PAPYRUS_INTEGRATION.md`, `DEPENDENCIES.md`, `LICENSE_AUDIT.md`).
- [x] Two-DLL C++23 SKSE64 architecture (`SkyrimPythonFramework.dll` bootstrap + `SkyrimPythonFrameworkCore.dll`, SE 1.5.97 + AE 1.6.x, `/MD`, `x64-windows-static-md`).
- [x] Preloaded CPython 3.13.5 (`PyConfig` PEP 587) on dedicated worker thread with deferred `_spf_native` registration.
- [x] Thread-safe `GameThreadDispatcher` (`1.5 ms` frame budget, GIL-free sync query) + `SessionManager` + `ObjectHandle`.
- [x] Core Game API (`Player`, `Actors`, `Forms`, `World`, `Inventory`), 7 `EventBridge` sinks, `StorageEngine` (`global:*` + cosave `'SPFS'`).
- [x] `FileWatcher` (`ReadDirectoryChangesW`) & Python SDK (`spf`), 9 `.pyi` type stubs, examples, and offline `pytest` suite.

## Phase P1 — Core Functionality *(Implemented in Code, Pending Live Skyrim Runtime Verification)*
- [x] Expanded Actor API (race, factions, keywords, perks, spells, active effects, AI package/combat target/detection, equip/unequip, spell cast/dispel).
- [x] Pre-damage Combat Hook (`CombatHook` on `HandleHealthDamage` `0x104` + lock-free `CombatRuleEngine`).
- [x] Typed Papyrus `JsonFunctionArguments` packing & async `IStackCallbackFunctor` `PapyrusFuture` bridge + `DispatchMethodCall` + `SPF_Bridge.psc`.
- [x] In-Game ImGui DX11 Runtime Control Center (`Shift+F5`: `Overview`, `Modules & Mechanics`, `Scripts UI / MCM`, `Events`, `Diagnostics & Console` REPL, `Inspector`, `Papyrus Explorer`).
- [x] Spatial world queries (`ForEachReferenceInRange`), C++ offline `CTest` suite (`spf_unit_tests`), event predicates/throttling/history/profiling, storage migrations, and pre-compile hot-reload rollback.
- [ ] **Final Deployment & Live Skyrim SE 1.5.97 / AE 1.6.x Verification** *(explicitly excluded from this task pending user deployment/runtime session)*.

## Phase P2 — Extensibility *(Implemented Offline SDK & Core Hooks; Optional Animation/Physics Polish Open)*
- [x] Public C++ Third-Party SDK (`SpfPluginApi.h` v1, `SPF_MSG_REQUEST_API`, `PluginRegistry`), runtime invocation (`spf.invoke_plugin_command`), and `.pyi` stub generator (`spf.generate_plugin_stubs`).
- [x] Universal Papyrus interop for third-party extension natives (`spf.papyrus`, VM introspection, signature-aware coercion, `.psc` bindings generator).
- [x] Optional Skyrim plugin probing (`PapyrusExtenderSSE`, `PapyrusUtil`, `TrueHUD`).
- [x] `Mechanic` upgrades: `StateMachine`, `StackCounter`, cooldowns, and `combat_ward_mechanic` example.
- [x] Animation graph variable read/write & event dispatch (`Get/SetGraphVariable*`, `NotifyAnimationGraph`).
- [ ] `BSAnimationGraphEvent` per-actor sink & Havok `bhkWorld` raycast / impulse wrappers (future expansion).
- [ ] Optional Tracy profiler timeline export UI.

## Phase P3 — Additional Tools
- [x] MO2 Release packaging CLI (`tools/package_release.py` -> staged folder, `.zip`, and SHA-256 `manifest.json`).
- [ ] Interactive mechanic node graph visualizer panel.
