"""Per-module activity log for the Control Center "Module Log" window.

Every line a module writes (``spf.log_*``, ``print``), every event its handlers receive, its
errors and the framework's load / reload / quarantine notes about it go to a ring buffer kept
on the C++ side, one per module. The owner is taken from the running module's context.
"""

from __future__ import annotations

import contextlib
from typing import Any

from spf._backend import get_backend, get_current_owner

_PREVIEW_CHARS = 240
_SKIP_KEYS = {"session_gen", "timestamp_ms"}


def record(owner: str | None, kind: str, text: str) -> None:
    """Append one line to ``owner``'s log; no-op outside a module or without a native backend."""
    if not owner:
        return
    push = getattr(get_backend(), "module_log_push", None)
    if callable(push):
        # Logging must never break the caller.
        with contextlib.suppress(Exception):
            push(owner, kind, str(text))


def record_current(kind: str, text: str) -> None:
    record(get_current_owner(), kind, text)


def clear(owner: str = "") -> None:
    fn = getattr(get_backend(), "module_log_clear", None)
    if callable(fn):
        fn(owner)


def _short(value: Any) -> str:
    if isinstance(value, float):
        return f"{value:.1f}"
    if isinstance(value, dict):
        if set(value) <= {"x", "y", "z"}:
            return "(" + ", ".join(_short(value.get(k, 0)) for k in ("x", "y", "z")) + ")"
        return "{" + ", ".join(f"{k}={_short(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list | tuple):
        return (
            "["
            + ", ".join(_short(v) for v in value[:6])
            + (", ..." if len(value) > 6 else "")
            + "]"
        )
    if isinstance(value, int) and not isinstance(value, bool) and value > 0xFFFF:
        return f"0x{value:08X}"
    return str(value)


def event_preview(name: str, payload: Any) -> str:
    """Compact one-line ``name key=value ...`` form of an event, form IDs in hex."""
    if not isinstance(payload, dict) or not payload:
        return name
    parts = [f"{k}={_short(v)}" for k, v in payload.items() if k not in _SKIP_KEYS]
    text = f"{name}  " + " ".join(parts)
    return text if len(text) <= _PREVIEW_CHARS else text[: _PREVIEW_CHARS - 3] + "..."


def wrap_std_streams() -> None:
    """Make ``print`` inside a module also land in that module's log."""
    import sys

    for stream, kind in ((sys.stdout, "info"), (sys.stderr, "error")):
        fn = getattr(stream, "_log_fn", None)
        if not callable(fn):
            continue
        fn = getattr(fn, "_spf_plain", fn)  # wrapped by the library before it was reloaded

        def wrapped(line: str, _fn: Any = fn, _kind: str = kind) -> None:
            _fn(line)
            record_current(_kind, line)

        wrapped._spf_plain = fn  # type: ignore[attr-defined]
        stream._log_fn = wrapped
