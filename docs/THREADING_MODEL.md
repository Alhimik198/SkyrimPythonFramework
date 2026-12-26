# Threading Model — The Elder Python Scrolls (SPF)

## 1. Threads in the Process

SPF operates with three main roles. Besides them run the watchdog (section 6), and short threads that write pictures and connect AI programs:

1. **Skyrim Game Thread (Main Thread)**
   - Owns all `RE::TESForm`, `RE::Actor`, `RE::TESObjectCELL`, `RE::BSScript::IVirtualMachine`, and `RE::ConsoleLog` mutations and lookups.
   - Executes `GameThreadDispatcher::DrainOnGameThread()` via `SKSE::GetTaskInterface()->AddTask(...)`.
   - **Invariant:** The Game Thread **NEVER** acquires the Python GIL and **NEVER** runs Python bytecode directly.
2. **Python Worker Thread (`PythonRuntime`)**
   - Dedicated `std::jthread` started at `SKSE::MessagingInterface::kDataLoaded`.
   - Owns the CPython 3.13 interpreter (`PyConfig`) and acquires the GIL while dispatching Python event handlers, mechanic state machines, timers, and hot reloads.
   - **Invariant:** Releases the GIL (`py::gil_scoped_release`) whenever waiting on `EventBridge::PopBatch()` or waiting on `GameThreadDispatcher::RunSyncQuery()`.
3. **FileWatcher Thread (`FileWatcher`)**
   - Dedicated `std::jthread` waiting on `ReadDirectoryChangesW` + a manual-reset Win32 stop event (`WaitForMultipleObjects`).
   - Debounces filesystem modifications (`debounce_ms`, default `3000`) and pushes changed paths into a mutex-protected queue. Never touches Skyrim engine objects or Python objects directly.

## 2. Lock-Ordering Invariant (Deadlock Freedom)

Because:
- `PythonWorker` **always releases the GIL** before blocking on `RunSyncQuery()`'s `std::future`, and
- `GameThread` **never acquires the GIL** (it only pops `QueuedTask` from `taskQueueMutex_`, executes pure C++ `RE::*` work, and sets promises or pushes immutable `EventSnapshot`s into `EventBridge`),

there is **no lock cycle** between the Python GIL and Skyrim's Game Thread:

```text
PythonWorker (holds GIL)
   │
   ├─► Release GIL (py::gil_scoped_release)
   │      │
   │      ├─► Post Sync Query promise to taskQueueMutex_
   │      ├─► Wait on future (bounded sync_query_timeout_ms = 750 ms)
   │      │         ▲
   │      │         │ (Game Thread drains queue, sets promise)
   │      ◄─────────┘
   └─► Re-acquire GIL with snapshot copy
```

## 3. Bounded Queues & Frame Budget

- **`EventBridge` queue:** bounded by `[Performance] max_event_queue` (default `2048`). When full, oldest events are dropped and `Diagnostics::eventsDropped` increments. Engine event sinks (`TESHitEvent`, `TESCombatEvent`, etc.) only construct lightweight `EventSnapshot` structs and push in O(1).
- **`GameThreadDispatcher` queue:** bounded by `[Performance] max_task_queue` (default `1024`). When full, excess mutations are dropped cleanly and logged to `Diagnostics`.
- **Frame Budget:** `DrainOnGameThread()` enforces `[Performance] game_thread_budget_us` (default `1500` us = `1.5 ms` per frame). If tasks remain when the budget is reached, it stops draining and schedules a continuation via `SKSE::GetTaskInterface()->AddTask`.

## 4. Session Lifecycle & Stale Task Invalidation

Every `QueuedTask` and `EventSnapshot` stores `sessionGen = SessionManager::Generation()`.

- On `kPreLoadGame` or `Serialization::OnRevert`:
  - `SessionManager` increments `generation_`.
  - `GameThreadDispatcher::ClearSessionTasks()` purges all queued session-bound tasks.
  - Any remaining task whose `sessionGen != SessionManager::Generation()` is skipped without touching engine pointers.
- On shutdown (`RequestStop()`):
  - `FileWatcher::Stop()` signals its Win32 event and joins immediately.
  - `EventBridge::NotifyWake()` wakes the Python worker so it exits cleanly before process teardown.

## 5. Batched Reads

`spf.Batch` / `run_read_batch` parse all ops under the GIL, release it, and run every read inside **one** `RunSyncQuery` task. Because `DrainOnGameThread()` records the game thread id, nested `GameApi` sync queries run inline there. Results are converted back under the GIL. Up to 256 reads cost one frame; longer batches go in parts of 256.

## 6. Script Watchdog

`ScriptWatchdog` runs its own thread (25 ms tick). `spf.guard` runs user callbacks through `watchdog_call`; when one entry exceeds `handler_timeout_ms` the watchdog takes the GIL (`PyGILState_Ensure`), re-checks the entry sequence number (race-free because the worker cannot run while the GIL is held) and calls `PyThreadState_SetAsyncExc(worker, ScriptTimeout)`. Framework code outside the bracket is never interrupted. Code blocked inside a C call that holds the GIL is interrupted only after it returns. On shutdown the worker releases the GIL while joining the watchdog.


## 7. Worker wake-up

Each slice the worker pops up to `event_batch_size` events and passes them to `spf.runtime_loop.tick` as Python dicts (no JSON text). `tick` returns the seconds until the nearest timer that can fire; the next `PopBatch` waits that long, clamped to 1 ms to 250 ms. A new event wakes the worker at once. Hot-reload changes are picked up within 250 ms. The same loop answers stale `CallPython` requests once per second.
