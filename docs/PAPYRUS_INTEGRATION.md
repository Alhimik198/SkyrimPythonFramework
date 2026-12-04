# Papyrus Integration — Skyrim Python Framework (SPF)

## 1. Verified SKSE / CommonLibSSE-NG Mechanisms

SPF uses the verified interfaces in `CommonLibSSE-NG` (`SKSE::GetPapyrusInterface()`, `RE::BSScript::IVirtualMachine`, `RE::BSScript::IFunctionArguments`, and `RE::BSScript::IStackCallbackFunctor`), with source definitions in `data/Source/Scripts/SPF_Bridge.psc`:

### A. Papyrus -> Python (`SPF_Bridge` native functions)

Registered during `SPF_CoreInit` via `SKSE::GetPapyrusInterface()->Register(PapyrusBridge::RegisterNativeFunctions)`:

| Papyrus Signature (`SPF_Bridge.psc`) | Behavior | Thread / Constraints |
|---|---|---|
| `string Function GetVersion() global native` | Returns SPF semantic version string (`"0.1.0"`) | Safe from Papyrus VM |
| `bool Function IsRuntimeReady() global native` | Returns `true` when CPython worker runtime is initialized | Safe from Papyrus VM |
| `bool Function EmitEvent(string a_name, string a_jsonPayload = "{}") global native` | Parses `a_jsonPayload` as JSON (or wraps raw string as `{"raw": ...}`) and pushes an event with `source="papyrus"` into `EventBridge` | Non-blocking O(1) push |
| `string Function GetStorageString(string a_scope, string a_key, string a_default = "") global native` | Reads string/JSON representation from `StorageEngine` | Thread-safe `std::shared_mutex` |
| `bool Function SetStorageString(string a_scope, string a_key, string a_value) global native` | Stores string (or parsed JSON if valid object/array/number) into `StorageEngine` | Thread-safe `std::unique_lock` |

### B. Python -> Papyrus (`spf.api`)

- Zero-arg fast dispatch: `spf.dispatch_papyrus_static(script_name, func_name)`
- Typed JSON args + async `PapyrusFuture` result:
  - `spf.call_papyrus_static(script_name, func_name, *args) -> PapyrusFuture`
  - `spf.call_papyrus_method(form_id, script_name, func_name, *args) -> PapyrusFuture`
  Args support `bool`, `int`, `float`, `str`, and `{"form_id": N}` (`RE::BSScript::PackHandle`), while `SpfStackCallbackFunctor` emits `"papyrus_call_result"` back to resolve the `PapyrusFuture` cleanly without holding Python GIL on the VM thread.

## 2. Documented VM Limitations (Section 8 Compliance)

1. **Asynchronous VM Execution:** `DispatchStaticCall` schedules a Papyrus VM stack frame; it does **not** run synchronously inline with C++ or Python, and cannot safely return synchronous values mid-frame without an async callback.
2. **P0 Scope:** P0 implements **zero-argument static calls** (`dispatch_static(script, func)`) plus **arbitrary JSON event/storage bridging** (`SPF_Bridge.EmitEvent`, `GetStorageString`, `SetStorageString`), which covers complex parameter passing via JSON without fragile `BSScript::Variable` marshaling bugs.
3. **Planned P1/P2 Extensions:**
   - Typed `IFunctionArguments` packing for `int`/`float`/`bool`/`string`/`TESForm*` parameters and `IStackCallbackFunctor` async `Future` resolution in Python.
   - `DispatchMethodCall` targeting active script instances attached to `TESObjectREFR` / `Quest` / `Alias`.
4. **Optional Third-Party Plugin Compatibility:**
   - `PapyrusExtenderSSE` (`D:\SKSE_dev\donors\PapyrusExtenderSSE`) and `PapyrusUtil` remain **optional** third-party mods, never mandatory dependencies. Any future integration goes through runtime presence detection (`GetModuleHandleW`) or SPF's plugin registration SDK (P2).
