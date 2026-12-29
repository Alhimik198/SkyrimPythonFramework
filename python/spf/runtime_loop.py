"""Main runtime tick entrypoint driven by C++ PythonRuntime worker thread."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from spf import (
    _agent_link,
    _self_reload,
    _undo,
    acting,
    exports,
    guard,
    module_log,
    module_texts,
    reservations,
    sandbox,
)
from spf._backend import get_backend
from spf._release import let_go
from spf.api import (
    clear_pending_papyrus_futures,
    expire_papyrus_futures,
    resolve_papyrus_future,
)
from spf.behaviors import behavior_manager
from spf.events import bus
from spf.hot_reload import ModuleManager
from spf.mechanics import registry
from spf.module_settings import combo_key
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext
from spf.ui import ui_manager

_manager: ModuleManager | None = None
_last_state_pub_sec: float = -1.0
_last_folder_scan_sec: float = 0.0
FOLDER_SCAN_SEC = 2.0


def get_module_manager() -> ModuleManager | None:
    return _manager


def _publish_state_snapshot() -> None:
    mods_json = json.dumps(_manager.summarize_states() if _manager else [], ensure_ascii=False)
    mechs_json = json.dumps(registry.list_mechanics(), ensure_ascii=False)
    cats_json = json.dumps(_manager.settings.categories if _manager else [], ensure_ascii=False)
    get_backend().publish_runtime_state(mods_json, mechs_json, cats_json)
    module_texts.refresh(_manager)


def _handle_control_event(event: EventContext) -> bool:
    if event.name == "_spf_reload_module":
        mod_id = str(event.payload.get("module_id", ""))
        if _manager is not None and mod_id:
            _manager.reload_module(mod_id)
            _publish_state_snapshot()
        return True

    if event.name == "_spf_module_enable":
        mod_id = str(event.payload.get("module_id", ""))
        if _manager is not None and mod_id:
            _manager.set_module_enabled(mod_id, bool(event.payload.get("enable", True)))
            bus._sync_subscriptions()
            _publish_state_snapshot()
        return True

    if event.name == "_spf_module_delete":
        mod_id = str(event.payload.get("module_id", ""))
        if _manager is not None and mod_id:
            ok, info = _manager.delete_module(mod_id)
            if not ok:
                get_backend().report_diagnostic(
                    "error", "Modules", f"Cannot delete '{mod_id}': {info}"
                )
            bus._sync_subscriptions()
            _publish_state_snapshot()
        return True

    if event.name == "_spf_module_export":
        if _manager is not None:
            p = event.payload
            group = str(p["category"]) if "category" in p else None
            _manager.save_as_mod(str(p["module_id"]), Path(str(p["folder"])), str(p["name"]), group)
            _publish_state_snapshot()
        return True

    if event.name == "_spf_module_hotkey":
        if _manager is not None:
            p = event.payload
            new = None
            if not p.get("reset") and int(p.get("vk", 0) or 0) > 0:
                new = combo_key(
                    int(p["vk"]), bool(p.get("shift")), bool(p.get("ctrl")), bool(p.get("alt"))
                )
            _manager.set_module_hotkey(str(p.get("module_id", "")), str(p.get("orig", "")), new)
            bus._sync_subscriptions()
            _publish_state_snapshot()
        return True

    if event.name == "_spf_module_category":
        if _manager is not None:
            _manager.settings.set_category(
                str(event.payload.get("module_id", "")), str(event.payload.get("category", ""))
            )
            _publish_state_snapshot()
        return True

    if event.name == "_spf_category":
        if _manager is not None:
            st = _manager.settings
            action = str(event.payload.get("action", ""))
            name = str(event.payload.get("name", ""))
            if action == "add":
                st.add_category(name)
            elif action == "rename":
                st.rename_category(name, str(event.payload.get("new_name", "")))
            elif action == "remove":
                st.remove_category(name)
            elif action in ("up", "down"):
                st.move_category(name, -1 if action == "up" else 1)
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

    if event.name == "_spf_python_call":
        exports.handle_call(event.payload)
        return True

    if event.name == "_spf_page_reset":
        ui_manager.reset_page(str(event.payload.get("surface_id", "")))
        return True

    if _agent_link.handle(event):
        return True

    if event.name == "_spf_eval":
        code = str(event.payload.get("code", "")).strip()
        if code:
            _run_repl(code)
        return True

    return False


_repl_ns: dict[str, Any] = {}


def _run_repl(code: str) -> None:
    """Execute Control Center console input in a persistent namespace, capturing stdout.

    Awaitables (e.g. ``spf.papyrus.script("Game").GetPlayer()``) are reported when they resolve.
    """
    import contextlib
    import io

    import spf
    from spf.types import PapyrusFuture

    backend = get_backend()
    if not _repl_ns:
        _repl_ns.update({"spf": spf, "papyrus": spf.papyrus, "__name__": "__spf_repl__"})

    def report(level: str, msg: str) -> None:
        (backend.log_error if level == "error" else backend.log_info)(msg)
        backend.report_diagnostic(level, "Repl" if level != "error" else "PythonError", msg)

    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            try:
                compiled = compile(code, "<console>", "eval")
            except SyntaxError:
                exec_code = compile(code, "<console>", "exec")
                guard.run_strict(lambda: exec(exec_code, _repl_ns))  # noqa: S102
                val, is_expr = None, False
            else:
                val, is_expr = guard.run_strict(lambda: eval(compiled, _repl_ns)), True  # noqa: S307
    except (Exception, guard.ScriptTimeout) as exc:  # noqa: BLE001
        report("error", f">>> {code}  !! {type(exc).__name__}: {exc}")
        return
    printed = out.getvalue().rstrip()
    if printed:
        report("info", printed)
    if is_expr and val is not None:
        _repl_ns["_"] = val
        if isinstance(val, PapyrusFuture) and not val.done:
            report("info", f">>> {code}  (pending Papyrus call...)")

            def _done(f: PapyrusFuture) -> None:
                if f.ok:
                    report("info", f"<<< {f.script_name}.{f.func_name} => {f.result!r}")
                else:
                    report("error", f"<<< {f.error}")

            val.add_done_callback(_done)
        else:
            report("info", f">>> {code}  => {val!r}")
    elif not printed:
        report("info", f">>> {code}")


def bootstrap(scripts_dir: str, settings_dir: str = "") -> None:
    """Discover and load all enabled SPF modules from `scripts_dir`.

    ``settings_dir`` holds ``module_settings.json`` (the plugin data folder); by default the
    parent of ``scripts_dir``.
    """
    global _manager, _last_state_pub_sec
    path = Path(scripts_dir)
    path.mkdir(parents=True, exist_ok=True)
    guard.configure()
    sandbox.install()
    _self_reload.remember(scripts_dir, settings_dir)
    module_log.wrap_std_streams()
    _manager = ModuleManager(path, settings_dir=Path(settings_dir) if settings_dir else None)
    loaded = _manager.load_all()
    bus._sync_subscriptions()
    _last_state_pub_sec = -1.0
    _publish_state_snapshot()
    _agent_link.start()
    get_backend().log_info(f"SPF Python bootstrap completed: {loaded} module(s) loaded from {path}")


IDLE_WAIT_SEC = 0.25
"""Longest worker sleep when nothing is scheduled (also bounds state publish latency)."""


def tick(
    events_json: str | list[dict[str, Any]],
    changed_files: list[str],
    now_sec: float,
    force_reload: bool = False,
    game_paused: bool = False,
) -> float:
    """Process hot reloads, timer callbacks, and native event batches on each worker slice.

    ``events_json`` is a list of event dicts (native path, no JSON) or a JSON string (legacy).
    Returns the number of seconds until the next timer is due, capped at ``IDLE_WAIT_SEC``;
    the native worker uses it as its wait timeout instead of polling.
    """
    global _last_state_pub_sec, _last_folder_scan_sec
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
        elif not 0.0 <= now_sec - _last_folder_scan_sec < FOLDER_SCAN_SEC:
            _last_folder_scan_sec = now_sec
            if get_backend().get_config().get("hot_reload", True):
                if _self_reload.library_changed():
                    fresh = _self_reload.reload_library()
                    return float(fresh.tick(events_json, [], now_sec, False, game_paused))
                if _manager.scan_real_folders():
                    state_dirty = True

    scheduler.tick(now_sec, paused=bool(game_paused))
    expire_papyrus_futures()

    raw_events: Any = []
    if isinstance(events_json, list):
        raw_events = events_json
    elif events_json:
        try:
            raw_events = json.loads(events_json)
        except json.JSONDecodeError as exc:
            get_backend().log_error(f"Invalid events JSON batch: {exc}")
            raw_events = []
    if raw_events and isinstance(raw_events, list):
        for item in raw_events:
            if not isinstance(item, dict):
                continue
            ev = EventContext.from_dict(item)
            # New Game from a running session never sends game_pre_load; a failed load leaves
            # nothing of the previous session valid either.
            if ev.name in ("game_pre_load", "new_game") or (
                ev.name == "game_loaded" and not ev.payload.get("success", True)
            ):
                # The tasks first: a failed call would wake them for a last deed in a dead session.
                task_runner.clear_session_tasks()
                clear_pending_papyrus_futures("Game load cancelled pending Papyrus call")
                acting.forget_all()
                reservations.forget_all()
                let_go()
                _undo.end_session()
                behavior_manager.clear_instance_cache()
            if ev.name == "papyrus_call_result":
                resolve_papyrus_future(ev.payload)
            if _handle_control_event(ev):
                continue
            bus.dispatch(ev, now=now_sec)

    if _manager is not None:
        for mod_id, reason in guard.pending_quarantine().items():
            if _manager.quarantine(mod_id, reason):
                state_dirty = True

    if state_dirty or _last_state_pub_sec < 0.0 or (now_sec - _last_state_pub_sec) >= 1.0:
        _publish_state_snapshot()
        _last_state_pub_sec = now_sec

    wait = scheduler.seconds_until_next(now_sec, paused=bool(game_paused))
    if wait is None or wait > IDLE_WAIT_SEC:
        wait = IDLE_WAIT_SEC
    return max(0.0, wait)


def shutdown() -> None:
    """Cleanly unload all modules, mechanics, timers, tasks, behaviors, UI, and subscriptions."""
    global _manager
    _agent_link.stop()
    if _manager is not None:
        _manager.shutdown()
        _manager = None
    task_runner.clear_all()
    clear_pending_papyrus_futures("SPF runtime shutting down")
    acting.forget_all()
    reservations.forget_all()
    let_go()
    exports.clear_all()
    module_texts.forget()
    sandbox.uninstall()
    registry.deactivate_all()
    behavior_manager.clear_all()
    ui_manager.clear_all()
    scheduler.clear_all()
    bus.clear_all()
