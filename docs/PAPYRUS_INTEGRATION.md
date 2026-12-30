# Papyrus Integration — The Elder Python Scrolls (SPF)

## 1. Verified SKSE / CommonLibSSE-NG Mechanisms

SPF uses the verified interfaces in `CommonLibSSE-NG` (`SKSE::GetPapyrusInterface()`, `RE::BSScript::IVirtualMachine`, `RE::BSScript::IFunctionArguments`, and `RE::BSScript::IStackCallbackFunctor`), with source definitions in `data/Source/Scripts/SPF_Bridge.psc`:

### A. Papyrus -> Python (`SPF_Bridge` native functions)

Registered during `SPF_CoreInit` via `SKSE::GetPapyrusInterface()->Register(PapyrusBridge::RegisterNativeFunctions)`:

| Papyrus Signature (`SPF_Bridge.psc`) | Behavior | Thread / Constraints |
|---|---|---|
| `string Function GetVersion() global native` | Returns the version of SPF, like `"0.2.0"` | Safe from Papyrus VM |
| `bool Function IsRuntimeReady() global native` | Returns `true` when CPython worker runtime is initialized | Safe from Papyrus VM |
| `bool Function EmitEvent(string a_name, string a_jsonPayload = "{}") global native` | Parses `a_jsonPayload` as JSON (or wraps raw string as `{"raw": ...}`) and pushes an event with `source="papyrus"` into `EventBridge` | Non-blocking O(1) push |
| `string Function GetStorageString(string a_scope, string a_key, string a_default = "") global native` | Reads string/JSON representation from `StorageEngine` | Thread-safe `std::shared_mutex` |
| `bool Function SetStorageString(string a_scope, string a_key, string a_value) global native` | Stores string (or parsed JSON if it is an object or an array; a number stays text) into `StorageEngine` | Thread-safe `std::unique_lock` |

Also there: `EmitEventWithForm`, `PushChunk`, `GetChunkCount`, `GetChunk`, `ClearChunks`; see `SPF_Bridge.psc`.

### B. Python -> Papyrus (`spf.api`)

- Zero-arg fast dispatch: `spf.dispatch_papyrus_static(script_name, func_name)`
- Typed JSON args + async `PapyrusFuture` result:
  - `spf.call_papyrus_static(script_name, func_name, *args) -> PapyrusFuture`
  - `spf.call_papyrus_method(form_id, script_name, func_name, *args) -> PapyrusFuture`
  Args support `bool`, `int`, `float`, `str`, and `{"form_id": N}` (`RE::BSScript::PackHandle`), while `SpfStackCallbackFunctor` emits `"papyrus_call_result"` back to resolve the `PapyrusFuture` cleanly without holding Python GIL on the VM thread.

## 2. VM Facts & Limitations

1. **Asynchronous VM execution.** `DispatchStaticCall` / `DispatchMethodCall` queue a VM stack; results arrive through `IStackCallbackFunctor` as a `papyrus_call_result` event that resolves the Python `PapyrusFuture`. Unanswered futures fail after `spf.api.PAPYRUS_CALL_TIMEOUT_SEC` (30 s) and are failed (not silently dropped) on game load / shutdown.
2. **Typed arguments are implemented** (`bool`/`int`/`float`/`string`/forms/`vm_handle`/arrays). Since 2026-12-04 arguments are **coerced from the function's real VM signature** (`IFunction::GetParam`): `int`↔`float`, numbers→`bool`, plain integers→object FormIDs, Python lists→typed Papyrus arrays. Arity mismatches fail the future with a clear error.
3. **Default parameter values do not exist at runtime** (they are compiled into callers). `spf.papyrus` fills them from `.psc` sources when available.
4. **Array size.** The "128 elements" limit applies only to Papyrus *source literals* (`new Int[N]`); natively created arrays may be larger. SPF caps packed arrays at 32767 elements.

## 3. Using Papyrus Extensions From Other SKSE Plugins (`spf.papyrus`)

SKSE plugins (powerofthree's Papyrus Extender, PapyrusUtil, JContainers, ConsoleUtil, NiOverride, MfgFix, ...) extend Papyrus by registering natives on a script class in the VM. SPF calls them **generically by class + function name** — no per-plugin glue, no ESP:

```python
from spf import papyrus

po3 = papyrus.script("PO3_SKSEFunctions")
mod = await po3.GetActorValueModifier(0x14, 2, "Health")      # args coerced from VM signature

storage = papyrus.script("StorageUtil")
await storage.SetIntValue(None, "my_key", 5)

actor = papyrus.bind(0x14, "Actor")                             # member methods
await actor.SetActorValue("Health", 200.0)

papyrus.describe("JsonUtil")          # live VM signatures
papyrus.available_extensions()        # which known extension plugins are installed
papyrus.generate_bindings(["PO3_SKSEFunctions"], "scripts/_bindings")  # typed module from .psc
```

The Control Center **Papyrus Explorer** tab lists loaded scripts, shows signatures of any script (vanilla or extension) and calls functions with JSON arguments.

### Receiving Papyrus events (including extension events)

SPF hooks `VirtualMachine::SendEvent` / `SendEventAll`, so every Papyrus event the VM dispatches is observable. Only names subscribed from Python are converted (others cost one atomic load):

```python
papyrus.script("PO3_Events_Form").RegisterForActorKilled(0x14)   # extension registers the player handle

@papyrus.on_event("OnActorKilled", form_id=0x14)
def on_killed(ev):
    victim, killer = ev.payload["args"]       # {"form_id": ..., "vm_handle": ..., "type": ...}
```

Payload: `event`, `form_id` (receiver, 0 for aliases/effects/broadcasts), `vm_handle`, `broadcast`, `args`. Events are observed *before* the VM runs handlers; SPF never consumes them.

## 4. Optional Third-Party Plugin Compatibility

`PapyrusExtenderSSE`, `PapyrusUtil` and others remain **optional**; nothing is linked against them. Detection is runtime-only (`spf.papyrus.available_extensions()`, `spf.probe_optional_skyrim_plugins()`).


## Calling Python from Papyrus (with a return value)

```python
import spf

@spf.papyrus_callable()          # exported as "<module_id>.add_gold"
def add_gold(amount: int) -> int:
    return amount * 2
```

```papyrus
Int doubled = SPF_Bridge.CallPythonInt("my_mod.add_gold", "[50]")
String raw  = SPF_Bridge.CallPython("my_mod.add_gold", "[50]")   ; JSON text
```

The natives are latent: the calling Papyrus stack waits while the Python worker runs the export (guarded by the watchdog). `args` is a JSON array, or an object with the arguments by name: `{"amount": 50}`. An error, a missing export, or no answer within 30 s returns the type default (`""`, `0`, `0.0`, `false`, `None`). Pending calls are not stored in saves.

## Persisted form edits (FormJournal)

Clones and form edits made from Python are written to the SKSE cosave (record `SPFJ`) and replayed after the game loads. Subscribe to `forms_restored` to remap clone keys to their new FormIDs. With `[Forms] persistent_clones = false` (it is on by default) items that are clones leave the containers when the game is restarted.
