# Architecture — The Elder Python Scrolls (SPF)

## 1. Runtime-First Architecture

SPF separates **external authoring** (Cursor / VS Code / Pyright / pytest) from **in-game runtime execution** (two-DLL SKSE64 loader + embedded CPython 3.13 + lazy ImGui DX11 overlay):

```text
  External Python Development (Cursor / VS Code + typings/spf/*.pyi)
                     │
                     ▼  (Ctrl+S to scripts/)
      Data/SKSE/Plugins/SkyrimPythonFramework/scripts/
                     │
                     ▼
     FileWatcher (ReadDirectoryChangesW + 500 ms mtime polling + debounce)
                     │
                     ▼
    PythonRuntime Worker Thread (CPython 3.13 + GIL)
       ├── spf.hot_reload.ModuleManager (pre-compile AST exec, topological cascade)
       ├── spf.events.EventBus (priority, predicate, throttle, history, profiling, async spawn)
       ├── spf.tasks.TaskRunner (async/await sleep, wait_for_event, PapyrusFuture)
       ├── spf.behaviors.BehaviorManager (Zero-CK FormBehavior + stable_key BehaviorState)
       ├── spf.ui.UiManager (HudPanel, McmPage, UiWindow declarative ImGui builder)
       ├── spf.mechanics (Mechanic, StateMachine, StackCounter)
       ├── spf.storage.ScopedStorage (save:<id> / global:<id> + migrations)
       ├── spf.plugins (native C++ command invocation + .pyi stubgen)
       └── _spf_native (pybind11 module registered explicitly after preload)
              │                            │
   (Read: GIL released,          (Write: non-blocking post)
    bounded sync future)                   │
              ▼                            ▼
     GameThreadDispatcher (SKSE TaskInterface, 1500 us frame budget)
              │                            │
              ├─────────────┬──────────────┼──────────────┐
              ▼             ▼              ▼              ▼
       GameApi/CombatHook  PapyrusBridge  StorageEngine  RuntimeTelemetry <-> UI::ControlCenter (Shift+F5 DX11)
              │             │
              └──────┬──────┘
                     ▼
        Skyrim SE 1.5.97 / AE 1.6.x Engine (CommonLibSSE-NG)
```

## 2. Core Native Subsystems

| Layer | Files | Responsibility |
|---|---|---|
| **Bootstrap** | `BootstrapMain` | Pure-Win32 SKSE plugin entrypoint (`SKSEPlugin_Load/Query/Version`) without `python313.dll` IAT imports; loads INI config, preloads `python313.dll`, loads `SkyrimPythonFrameworkCore.dll`, hands off `SPF_CoreInit` |
| **Core** | `Paths`, `Config`, `SessionManager`, `Diagnostics`, `StringUtils`, `PatchGuard` | Exe-anchored SKSE/Data paths (`GetModuleFileNameW(nullptr) / Data`) + optional `[Runtime] scripts_dir` USVFS-bypass override, INI settings (`[Runtime]`, `[Performance]`, `[Security]`, `[UI]`), save/load session generation invalidation, call-site validation, bounded ring diagnostics |
| **Engine** | `ObjectHandle`, `GameThreadDispatcher`, `GameApi`, `GameApiAi`, `EventBridge`, `CombatRuleEngine`, `CombatHook` | `FormID`/`ObjectRefHandle` validation + `resolve_stable_key`, `GetCrosshairRef()`, `PlaceAtMe`/`SetPosition`/`SetAngle`/`MoveTo`/`SetScale`/`SetDisabled`/`DeleteReference`, `EvaluatePackage`/`InitiateFlee`/`PutCreatedPackage`/`SetRunOncePackage`/`EndInterruptPackage`/`StartCombat`/`StopCombat`, `HasLineOfSight`/`IsHostileToActor`/`GetRelationshipRank`/headtracking/weapons/`SetDontMove`/expressions/idles, crime & faction relations, `MenuTopicManager` dialogue, `TESQuest`/`BGSRefAlias` set & clear, FormLists/refs/locks/owners/navmesh/shaders/audio/player state, runtime form cloning (`CreateDuplicateForm`) & live form editing, subscription-filtered 12 SKSE/TES sinks + 5 SKSE/UI sinks (`uint64_t` bitmask) + `CombatHook` (`0x104`) |
| **Papyrus** | `PapyrusBridge` | Native functions on `SPF_Bridge` (`EmitEvent`, `EmitEventWithForm`, `Get/SetStorageString`, `PushChunk`, `GetChunkCount`, `GetChunk`, `ClearChunks`, `GetVersion`, `IsRuntimeReady`), static/instance/`vm_handle` calls (`CreateObject2`/`BindObject`/`DispatchMethodCall1` fallback + immediate game-thread `DispatchMethodOnGameThreadHandle`), sync `GetPropertyJson`/`SetPropertyJson`, arrays (`Bool[]`..`Form[]`), chunked mailbox (>128-element bypass), `SendModEvent` |
| **Papyrus (2)** | `PythonCall`, `PapyrusEventHook` | Latent `SPF_Bridge.CallPython*` natives (Papyrus waits on a Python export; answers always delivered, 30 s default fallback, 1024 pending cap); `VirtualMachine::SendEvent`/`SendEventAll` vtable hook forwarding subscribed events as `papyrus:<name>` |
| **Persistence (2)** | `FormJournal` | Journal of `clone_form` and form edits (compacted per form/field), SKSE cosave record `'SPFJ'`, replay on the first frame after load, originals restored and clone editor ids unregistered on revert |
| **Script safety** | `ScriptWatchdog`, `spf.guard`, `spf.sandbox` | Watchdog thread raising `ScriptTimeout` in runaway user code (re-raised if swallowed; clock paused during game-thread waits), per-module stats & quarantine, import/`os` process guard with `[Security] trusted_modules` allow-list |
| **Persistence** | `StorageEngine` | `std::shared_mutex` JSON store partitioned by scope (`global` / `global:<id>`, `save:<id>`), atomic global JSON save, SKSE cosave (`'SPFS'`) |
| **Runtime & SDK** | `PythonLoader`, `NativeBindings`, `NativeBindingsAi`, `FileWatcher`, `PythonRuntime`, `PluginRegistry`, `RuntimeTelemetry`, `SpfPluginApi.h` | `python313.dll` resolver & preloader, `_spf_native` bridge + `spf.actor_ai`/`_mock_ai` SDK, `ReadDirectoryChangesW` + 500 ms `mtime` USVFS fallback watcher, PEP 587 `PyConfig` loop (`time.monotonic` tick clock + `pause_in_menus=True` timer scheduler + `TaskRunner`), third-party C ABI `SPF_PluginApiV1`, lock-free/snapshot UI telemetry |
| **UI** | `UI::ControlCenter`, `UI::CustomUiManager`, `HotkeyInput` | Lazy ImGui DX11 overlay hooked at `BSGraphics::Renderer::End+0x9` (`Shift+F5` + standalone Python windows), 3-layer deduped input pipeline (`ProcessInputQueue+0x7B` -> always-on `SafetyInputSink` -> `WndProcHook` emergency fallback) with DirectInput-authoritative `BSWin32KeyboardDevice` modifier resolution and hook diagnostics, 7 tabs (including `Scripts UI / MCM` + module hotkeys & conflict table, and `Papyrus Explorer`), click-through `HudPanel` rendering even when closed without locking game controls, owner-scoped cleanup on reload |

## 3. Safe Object & Lifetime Model

- Python **never** receives raw `RE::TESForm*`, `RE::Actor*`, or `RE::TESObjectREFR*` pointers.
- Python operates exclusively on **FormIDs (`int`)**, **stable form keys (`"Skyrim.esm|0x00000014"`)**, and **immutable value snapshots**.
- Every queued Game Thread mutation captures the active `SessionManager::Generation()`. On `kPreLoadGame` or `OnRevert`, `SessionManager` increments the generation and `GameThreadDispatcher::ClearSessionTasks()`, `CombatRuleEngine::ClearSessionRules()`, and `ControlCenter::ResetControlsOnLoad()` reset stale state cleanly.
- `CombatHook::ProcessHealthDamage` evaluates rules strictly inside C++ `CombatRuleEngine` with a `thread_local` recursion guard and never acquires the Python GIL on Skyrim's Game Thread.

## 4. Two-DLL Bootstrap Proxy + Embedded CPython Boot

Because MSVC `/DELAYLOAD:python313.dll` fails with `LNK1194` when linking `pybind11` (due to imported CPython data symbols such as `__imp_PyExc_RuntimeError`), SPF splits plugin startup into two DLLs linked with `/MD` and statically bundled C++ dependencies (`x64-windows-static-md`):

1. **`Data/SKSE/Plugins/SkyrimPythonFramework.dll` (Bootstrap Proxy)** — zero IAT dependency on `python313.dll` or `d3d11.dll`, exports `SKSEPlugin_Version`, `SKSEPlugin_Query`, `SKSEPlugin_Load`, resolves/preloads `python313.dll`, and hands off initialization to `SkyrimPythonFrameworkCore.dll`.
2. **`Data/SKSE/Plugins/SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll` (Core Runtime)** — links `python313.lib` and static `imgui` cleanly after `python313.dll` is mapped, registers `_spf_native` explicitly via `PyImport_AppendInittab("_spf_native", &PyInit__spf_native)` before `Py_InitializeFromConfig`, and runs PEP 587 `PyConfig` (`isolated = 1`).

## 5. Hot Reload & External IDE Workflow

1. External IDEs point Pyright/Pylance to `python/typings` via `pyrightconfig.json`.
2. Saving `.py` or `spf_module.json` files under `scripts/` triggers `FileWatcher` (overlapped `ReadDirectoryChangesW` + 500 ms `mtime` USVFS fallback, debounced at `debounce_ms = 250`).
3. `spf.hot_reload.ModuleManager` pre-compiles source with `compile(..., "exec")` **before** unloading the currently running module — keeping the live version intact (true rollback) if a `SyntaxError` occurs.
4. On valid compilation, `ModuleManager` unloads target module and reverse dependents in topological order, executes compiled bytecode directly via `exec(code_obj, module.__dict__)` (immune to Windows `.pyc` same-second/same-size collisions), and publishes updated state to `RuntimeTelemetry`.
