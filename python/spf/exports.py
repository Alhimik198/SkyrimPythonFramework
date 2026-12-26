"""Expose Python functions to Papyrus (``SPF_Bridge.CallPython*``).

::

    import spf

    @spf.papyrus_callable()                 # Papyrus name: "<module_id>.bonus_damage"
    def bonus_damage(level: int, is_boss: bool) -> float:
        return level * (2.5 if is_boss else 1.0)

    @spf.papyrus_callable("Loot.Pick")      # explicit global name
    async def pick(actor_id: int) -> int:   # coroutines are awaited; Papyrus keeps waiting
        await spf.sleep(0.1)
        return 0x0001A66B

Papyrus::

    Float f = SPF_Bridge.CallPythonFloat("my_module.bonus_damage", "[12, true]")
    Form  o = SPF_Bridge.CallPythonForm("Loot.Pick", "[20]")

Names are case-insensitive. Exports are removed automatically when their module unloads.
"""

from __future__ import annotations

import inspect
import json
import math
from collections.abc import Callable
from typing import Any

from spf import guard
from spf._backend import get_backend, get_current_owner
from spf._backend import json_default as _to_json_default

__all__ = ["clear_owner", "handle_call", "list_exports", "papyrus_callable"]

_exports: dict[str, tuple[Callable[..., Any], str | None]] = {}


def papyrus_callable(name: str | None = None) -> Callable[[Callable[..., Any]], Callable[..., Any]]:
    """Register a function callable from Papyrus via ``SPF_Bridge.CallPython*``."""

    def _decorator(fn: Callable[..., Any]) -> Callable[..., Any]:
        owner = get_current_owner()
        key = name or (f"{owner}.{fn.__name__}" if owner else fn.__name__)
        _exports[key.lower()] = (fn, owner)
        return fn

    return _decorator


def list_exports() -> list[str]:
    return sorted(_exports)


def clear_all() -> None:
    _exports.clear()


def clear_owner(owner: str) -> int:
    keys = [k for k, (_, o) in _exports.items() if o == owner]
    for k in keys:
        del _exports[k]
    return len(keys)


def _finite(value: Any) -> Any:
    """Replace NaN/Infinity (not valid JSON, rejected by the C++ side) with None."""
    if isinstance(value, float):
        return value if math.isfinite(value) else None
    if isinstance(value, list | tuple):
        return [_finite(v) for v in value]
    if isinstance(value, dict):
        return {k: _finite(v) for k, v in value.items()}
    return value


def _respond(call_id: str, ok: bool, value: Any) -> None:
    try:
        payload = json.dumps(_finite(value), default=_to_json_default, allow_nan=False)
    except (TypeError, ValueError):
        payload = json.dumps(str(value))
    fn = getattr(get_backend(), "return_python_call", None)
    if callable(fn):
        fn(call_id, bool(ok), payload)


def handle_call(payload: dict[str, Any]) -> None:
    """Handle a ``_spf_python_call`` event: run the export, answer the waiting Papyrus stack."""
    call_id = str(payload.get("call_id", ""))
    name = str(payload.get("function", "")).strip()
    args = payload.get("args") or []
    entry = _exports.get(name.lower())
    if entry is None:
        get_backend().report_diagnostic(
            "warn", "PythonCall", f"SPF_Bridge.CallPython: no Python export named '{name}'"
        )
        _respond(call_id, False, None)
        return
    fn, owner = entry
    failed: list[bool] = []

    def _invoke() -> Any:
        try:
            return fn(**args) if isinstance(args, dict) else fn(*args)
        except BaseException:
            failed.append(True)
            raise

    result = guard.run(_invoke, f"Papyrus CallPython '{name}'", owner)
    if inspect.iscoroutine(result):
        from spf.tasks import task_runner

        task = task_runner.spawn(result, owner=owner, name=f"callpython:{name}")
        task.add_done_callback(lambda t: _respond(call_id, t.error is None, t.result))
        return
    _respond(call_id, not failed, result)
