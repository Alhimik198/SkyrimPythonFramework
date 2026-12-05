"""Runtime guard rails for user scripts: watchdog timeouts, per-module stats, quarantine.

* Every user callback (event handlers, predicates, timers, UI actions, async task steps,
  module ``on_load``) runs through :func:`run`, which brackets it with the native watchdog.
  If it runs longer than ``[Security] handler_timeout_ms`` the C++ watchdog raises
  :class:`ScriptTimeout` *inside* that callback (it derives from ``BaseException`` so a
  careless ``except Exception`` in the script cannot swallow it).
* Failures and timeouts are counted per owner (module id). A module exceeding
  ``quarantine_error_streak`` consecutive failures or ``quarantine_timeouts`` timeouts is
  queued for quarantine; ``runtime_loop`` unloads it at the end of the tick (never mid-dispatch).
"""

from __future__ import annotations

import time
import traceback
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend, get_current_owner

__all__ = [
    "OwnerStats",
    "ScriptTimeout",
    "configure",
    "pending_quarantine",
    "record_call",
    "record_failure",
    "reset_stats",
    "run",
    "run_strict",
    "stats_snapshot",
]


class ScriptTimeout(BaseException):  # noqa: N818 - public name, mirrors TimeoutError semantics
    """Raised inside user code by the SPF watchdog when a callback runs too long."""


@dataclass(slots=True)
class OwnerStats:
    calls: int = 0
    errors: int = 0
    error_streak: int = 0
    timeouts: int = 0
    total_us: float = 0.0
    max_us: float = 0.0
    last_error: str = ""


_stats: dict[str, OwnerStats] = {}
_pending: dict[str, str] = {}
_limits = {"error_streak": 10, "timeouts": 3}
_native_enter: Callable[[], Any] | None = None
_native_exit: Callable[[], Any] | None = None


def configure() -> None:
    """Read limits from the runtime config and arm the native watchdog (if available)."""
    global _native_enter, _native_exit
    backend = get_backend()
    try:
        cfg = dict(backend.get_config())
    except Exception:  # noqa: BLE001
        cfg = {}
    _limits["error_streak"] = int(cfg.get("quarantine_error_streak", 10))
    _limits["timeouts"] = int(cfg.get("quarantine_timeouts", 3))
    configure_fn = getattr(backend, "watchdog_configure", None)
    if callable(configure_fn):
        configure_fn(ScriptTimeout, int(cfg.get("handler_timeout_ms", 2000)))
        _native_enter = getattr(backend, "watchdog_enter", None)
        _native_exit = getattr(backend, "watchdog_exit", None)


def _owner_stats(owner: str | None) -> OwnerStats:
    key = owner or "<framework>"
    st = _stats.get(key)
    if st is None:
        st = _stats[key] = OwnerStats()
    return st


def record_failure(owner: str | None, context: str, exc: BaseException) -> None:
    """Count a failure (exception or timeout) and queue quarantine when limits are hit."""
    st = _owner_stats(owner)
    timeout = isinstance(exc, ScriptTimeout)
    if timeout:
        st.timeouts += 1
    st.errors += 1
    st.error_streak += 1
    st.last_error = f"{context}: {'timed out (watchdog)' if timeout else exc}"
    backend = get_backend()
    if timeout:
        msg = f"{context} [{owner or '?'}] exceeded the handler time limit and was interrupted"
        backend.log_error(msg)
        backend.report_diagnostic("error", "Watchdog", msg)
    else:
        backend.log_error(f"{context}: {exc}\n{traceback.format_exc()}")
        backend.report_diagnostic("error", "PythonError", f"{context}: {exc}")
    if not owner:
        return
    if _limits["timeouts"] and st.timeouts >= _limits["timeouts"]:
        _pending.setdefault(owner, f"{st.timeouts} watchdog timeout(s)")
    elif _limits["error_streak"] and st.error_streak >= _limits["error_streak"]:
        _pending.setdefault(owner, f"{st.error_streak} consecutive failures")


def record_call(owner: str | None, elapsed_us: float, ok: bool) -> None:
    """Account one user-code slice run outside :func:`run` (async task steps)."""
    st = _owner_stats(owner)
    st.calls += 1
    st.total_us += elapsed_us
    st.max_us = max(st.max_us, elapsed_us)
    if ok:
        st.error_streak = 0


def run(fn: Callable[[], Any], context: str, owner: str | None = None) -> Any:
    """Run user code under the watchdog; isolate errors; return ``None`` on failure."""
    owner = owner if owner is not None else get_current_owner()
    st = _owner_stats(owner)
    t0 = time.perf_counter()
    entered = False
    try:
        if _native_enter is not None:
            _native_enter()
            entered = True
        result = fn()
    except (Exception, ScriptTimeout) as exc:  # noqa: BLE001
        if entered and _native_exit is not None:
            _native_exit()
            entered = False
        record_failure(owner, context, exc)
        return None
    finally:
        if entered and _native_exit is not None:
            _native_exit()
        elapsed = (time.perf_counter() - t0) * 1_000_000.0
        st.calls += 1
        st.total_us += elapsed
        st.max_us = max(st.max_us, elapsed)
    st.error_streak = 0
    return result


def run_strict(fn: Callable[[], Any]) -> Any:
    """Run under the watchdog but let exceptions (incl. ScriptTimeout) propagate to the caller."""
    entered = False
    try:
        if _native_enter is not None:
            _native_enter()
            entered = True
        return fn()
    finally:
        if entered and _native_exit is not None:
            _native_exit()


def pending_quarantine() -> dict[str, str]:
    """Pop owners waiting for quarantine -> reason."""
    out = dict(_pending)
    _pending.clear()
    return out


def stats_snapshot() -> list[dict[str, Any]]:
    return [
        {
            "owner": owner,
            "calls": st.calls,
            "errors": st.errors,
            "timeouts": st.timeouts,
            "avg_us": round(st.total_us / st.calls, 1) if st.calls else 0.0,
            "max_us": round(st.max_us, 1),
            "total_ms": round(st.total_us / 1000.0, 2),
            "last_error": st.last_error,
        }
        for owner, st in sorted(_stats.items())
    ]


def reset_stats(owner: str | None = None) -> None:
    if owner is None:
        _stats.clear()
        _pending.clear()
    else:
        _stats.pop(owner, None)
        _pending.pop(owner, None)
