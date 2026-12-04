"""Main runtime tick entrypoint driven by C++ PythonRuntime worker thread."""

from __future__ import annotations

import json
from pathlib import Path

from spf._backend import get_backend
from spf.api import clear_pending_papyrus_futures, resolve_papyrus_future
from spf.behaviors import behavior_manager
from spf.events import bus
from spf.hot_reload import ModuleManager
from spf.mechanics import registry
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext
from spf.ui import ui_manager

_manager: ModuleManager | None = None
_last_state_pub_sec: float = -1.0


def get_module_manager() -> ModuleManager | None:
    return _manager


def _publish_state_snapshot() -> None:
    mods_json = json.dumps(_manager.summarize_states() if _manager else [], ensure_ascii=False)
    mechs_json = json.dumps(registry.list_mechanics(), ensure_ascii=False)
    get_backend().publish_runtime_state(mods_json, mechs_json)


def _handle_control_event(event: EventContext) -> bool:
    if event.name == "_spf_reload_module":
        mod_id = str(event.payload.get("module_id", ""))
        if _manager is not None and mod_id:
            _manager.reload_module(mod_id)
            _publish_state_snapshot()
        return True

    if event.name == "_spf_toggle_mechanic":
        mech_id = str(event.payload.get("mechanic_id", ""))
        enable = bool(event.payload.get("enable", True))
        mech = registry.get(mech_id)
        if mech is not None:
            if enable:
                mech.activate()
            else:
                mech.deactivate()
            _publish_state_snapshot()
        return True

    if event.name == "_spf_eval":
        code = str(event.payload.get("code", "")).strip()
        if not code:
            return True
        backend = get_backend()
        try:
            import spf

            ns = {"spf": spf}
            try:
                val = eval(code, ns, ns)  # noqa: S307
                msg = f">>> {code} => {val!r}"
            except SyntaxError:
                exec(code, ns, ns)  # noqa: S102
                msg = f">>> {code} (executed)"
            backend.log_info(msg)
            backend.report_diagnostic("info", "Repl", msg)
        except Exception as exc:  # noqa: BLE001
            err = f"REPL error for '{code}': {exc}"
            backend.log_error(err)
            backend.report_diagnostic("error", "PythonError", err)
        return True

    return False


def bootstrap(scripts_dir: str) -> None:
    """Discover and load all enabled SPF modules from `scripts_dir`."""
    global _manager, _last_state_pub_sec
    path = Path(scripts_dir)
    path.mkdir(parents=True, exist_ok=True)
    _manager = ModuleManager(path)
    loaded = _manager.load_all()
    bus._sync_subscriptions()
    _last_state_pub_sec = -1.0
    _publish_state_snapshot()
    get_backend().log_info(
        f"SPF Python bootstrap completed: {loaded} module(s) loaded from {path}"
    )


def tick(
    events_json: str,
    changed_files: list[str],
    now_sec: float,
    force_reload: bool = False,
    game_paused: bool = False,
) -> None:
    """Process hot reloads, timer callbacks, and native event batches on each worker slice."""
    global _last_state_pub_sec
    state_dirty = False

    if _manager is not None:
        if force_reload:
            reloaded = _manager.reload_all()
            get_backend().log_info(f"Full reload requested: {reloaded} module(s) reloaded")
            state_dirty = True
        elif changed_files:
            reloaded_list = _manager.handle_changed_files(changed_files)
            if reloaded_list:
                state_dirty = True

    scheduler.tick(now_sec, paused=bool(game_paused))

    if events_json:
        try:
            raw_events = json.loads(events_json)
        except json.JSONDecodeError as exc:
            get_backend().log_error(f"Invalid events JSON batch: {exc}")
            raw_events = []

        if isinstance(raw_events, list):
            for item in raw_events:
                if not isinstance(item, dict):
                    continue
                ev = EventContext.from_dict(item)
                if ev.name == "game_pre_load":
                    clear_pending_papyrus_futures()
                    task_runner.clear_session_tasks()
                    behavior_manager.clear_instance_cache()
                if ev.name == "papyrus_call_result":
                    resolve_papyrus_future(ev.payload)
                if _handle_control_event(ev):
                    continue
                bus.dispatch(ev, now=now_sec)

    if state_dirty or _last_state_pub_sec < 0.0 or (now_sec - _last_state_pub_sec) >= 1.0:
        _publish_state_snapshot()
        _last_state_pub_sec = now_sec


def shutdown() -> None:
    """Cleanly unload all modules, mechanics, timers, tasks, behaviors, UI, and subscriptions."""
    global _manager
    clear_pending_papyrus_futures()
    if _manager is not None:
        _manager.shutdown()
        _manager = None
    registry.deactivate_all()
    behavior_manager.clear_all()
    task_runner.clear_all()
    ui_manager.clear_all()
    scheduler.clear_all()
    bus.clear_all()
