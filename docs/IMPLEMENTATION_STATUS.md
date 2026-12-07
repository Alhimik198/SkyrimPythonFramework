# Implementation Status — The Elder Python Scrolls (SPF)

Status definitions per `consept.txt` Section 20:
- `IMPLEMENTED` — Coded, built, and verified in tests.
- `PARTIALLY IMPLEMENTED` — Core path implemented and verified; live in-game runtime run pending.
- `EXPERIMENTAL` — Prototype / needs deeper engine validation before stabilization.
- `PLANNED` — Designed in roadmap, not yet implemented.
- `BLOCKED` — Blocked by external dependency or engine limitation.

> Note: All C++ Release targets compiled with zero errors/warnings, PE imports/exports were verified with `dumpbin`, native C++ `CTest` passed (`1/1`), `ruff check` passed (`0` errors), `pytest` passed (`53/53`), and MO2 release packaging passed. **Live deployment and Skyrim SE 1.5.97 / AE 1.6.x gameplay verification remain pending.**

## Snapshot 0.1.3 (2026-12-05)

- Release build: 0 errors / 0 warnings; `ctest` 1/1; `ruff check python tools` clean; `pytest` 63 passed.
- New since 0.1.2: `CallPython*` latent natives (`SPF_Bridge.pex` compiled and shipped in `data/Scripts`), `FormJournal` cosave persistence, zero-JSON event transport with timer-driven worker wake-ups, Dark Orange Control Center theme, audit fixes (watchdog race/re-raise, Papyrus wildcard events, CallPython delivery guarantees, sandbox self-elevation, FormJournal compaction).
- In-game verification of these features is still pending.

## Latest Build & Automated Verification Snapshot (2026-12-03)

- **`build\Release\SkyrimPythonFramework.dll`** (`611,840` bytes; `.pdb` `22,925,312` bytes)
  - PE Exports: `SKSEPlugin_Load`, `SKSEPlugin_Query`, `SKSEPlugin_Version` (SE 1.5.97 + AE 1.6.x)
  - PE Dependents: Windows OS + MSVC `/MD` CRT only (`0` dependency on `python313.dll`, `d3d11.dll`, `spdlog.dll`, `fmt.dll`)
- **`build\Release\SkyrimPythonFramework\SkyrimPythonFrameworkCore.dll`** (`1,884,672` bytes; `.pdb` `37,089,280` bytes)
  - PE Exports: `PyInit__spf_native`, `SPF_CoreInit`
  - PE Dependents: `python313.dll`, `D3DCOMPILER_47.dll`, `IMM32.dll`, Windows OS, MSVC `/MD` CRT (`0` third-party C++ DLLs)
- **`build\Release\spf_unit_tests.exe`** (`76,288` bytes) — `ctest`: `1/1 Test #1: spf_cpp_unit_tests ............... Passed 0.00 sec`
- **`ruff check python tools`**: `All checks passed!` (`0` errors)
- **`pytest -v python/tests`**: `18 passed in 0.16s`
- **`tools/package_release.py`**: `dist\SkyrimPythonFramework-0.1.0.zip` (`1,176,164` bytes; `23` files / `2,601,496` bytes + SHA-256 `manifest.json`)

| Subsystem / Feature | Phase | Status | Verification Notes |
|---|---|---|---|
| Two-DLL SKSE64 Bootstrap Proxy + Core Runtime (`CommonLibSSE-NG` SE + AE) | P0 | `PARTIALLY IMPLEMENTED` | Release compiled & PE-verified (`dumpbin`); live Skyrim SKSE boot pending |
| CPython 3.13 Preloader & `PyConfig` Worker + Deferred `_spf_native` | P0 | `PARTIALLY IMPLEMENTED` | Compiled & `PyInit__spf_native` exported cleanly; in-game CPython embed pending |
| `GameThreadDispatcher`, `SessionManager`, `ObjectHandle` | P0 | `PARTIALLY IMPLEMENTED` | Compiled (bounded queue, 1.5 ms budget, GIL-released sync query); live GT pending |
| Expanded Actor, Magic, Equip, Spatial (`ForEachReferenceInRange`), AI, Animation APIs | P0/P1 | `PARTIALLY IMPLEMENTED` | C++ + `_spf_native` compiled; Python wrappers verified in `pytest` mock suite |
| `CombatHook` (`HandleHealthDamage` `0x104`) + `CombatRuleEngine` | P1 | `PARTIALLY IMPLEMENTED` | `CombatRuleEngine` verified in `spf_unit_tests` (`CTest`) & `pytest`; live hit hook pending |
| Typed `PapyrusBridge` (`SPF_Bridge.psc`, JSON args, `IStackCallbackFunctor` `PapyrusFuture`) | P0/P1 | `PARTIALLY IMPLEMENTED` | C++ compiled; `PapyrusFuture` resolution verified in `pytest`; live `.psc` run pending |
| In-Game ImGui DX11 Runtime Control Center (`UI::ControlCenter`, 7 tabs, `Shift+F5` + `@spf.on_hotkey`) | P1 | `PARTIALLY IMPLEMENTED` | Linked with static `imgui` 1.93.0 (`dx11+win32`); `ProcessInputQueue` + `on_hotkey` tested offline; live render pending |
| `StorageEngine` (`global:*` + cosave `'SPFS'`) & `ScopedStorage.migrate()` | P0/P1 | `PARTIALLY IMPLEMENTED` | C++ cosave + JSON compiled; round-trip & schema migrations verified in `pytest` |
| `FileWatcher` + Topological `Hot Reload` w/ AST Pre-Compile Rollback | P0/P1 | `PARTIALLY IMPLEMENTED` | Overlapped `ReadDirectoryChangesW` compiled; rollback + cascade verified in `pytest` |
| `EventBus` (Predicates, Throttle, History, Stats) & `Mechanic`/`StateMachine`/`StackCounter` | P0/P1 | `IMPLEMENTED` | Verified offline end-to-end in `pytest` (`test_events.py`, `test_mechanics.py`) |
| Third-Party C ABI SDK (`SpfPluginApi.h`, `PluginRegistry`, Optional Probes, `.pyi` Stubgen) | P2 | `IMPLEMENTED` | C ABI + registry verified in `CTest` & `pytest` (`test_plugins_and_stubgen.py`) |
| External IDE Type Stubs (`13 *.pyi`), 7 Examples & `tools/package_release.py` | P0-P3 | `IMPLEMENTED` | AST-parsed in `pytest`, `ruff 0`, `package_release` verified (real DLL zip + fake-tree `pytest`) |
| Universal Papyrus Interop (`spf.papyrus`: VM introspection, signature coercion, `.psc` bindings generator, Papyrus Explorer tab) | P2 | `PARTIALLY IMPLEMENTED` | Python layer verified in `pytest` (`test_papyrus_interop.py`); C++ compiled; live VM run pending |
| Batched reads (`spf.Batch`) & Papyrus event forwarding (`SendEvent` hook, `papyrus.on_event`) | P2 | `PARTIALLY IMPLEMENTED` | Python layer verified in `pytest`; C++ compiled; live VM/game-thread run pending |
| Script watchdog, quarantine, per-module stats, `trust_level` import guard | P1 | `PARTIALLY IMPLEMENTED` | Guard/quarantine/sandbox verified in `pytest` (`test_guard_sandbox.py`); native watchdog compiled; live interrupt pending |
| Per-Actor `BSAnimationGraphEvent` Sinks & `bhkWorld` Raycast / Physics | P2 | `PLANNED` | Deferred past current milestone per `API_CAPABILITY_MATRIX.md` |
| Visual Mechanic Node Graph Editor Panel | P3 | `PLANNED` | Future tooling |
