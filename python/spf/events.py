"""Typed, priority-ordered, owner-scoped EventBus with filters, throttling, and history."""

from __future__ import annotations

import inspect
import time
from collections import deque
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

from spf import module_log, module_settings
from spf._backend import get_backend, get_current_owner, safe_call
from spf.types import EventContext

KEY_VK_MAP: dict[str, int] = {
    **{f"F{i}": 0x6F + i for i in range(1, 13)},
    **{chr(c): c for c in range(ord("A"), ord("Z") + 1)},
    **{str(i): ord("0") + i for i in range(10)},
    "ESC": 0x1B,
    "ESCAPE": 0x1B,
    "SPACE": 0x20,
    "TAB": 0x09,
    "ENTER": 0x0D,
    "RETURN": 0x0D,
    "INSERT": 0x2D,
    "DELETE": 0x2E,
    "HOME": 0x24,
    "END": 0x23,
}


def resolve_key_vk(key: str | int) -> int:
    """Resolve a key name (e.g. 'F6', 'K') or Win32 virtual-key code to VK int."""
    if isinstance(key, int):
        return int(key)
    norm = key.strip().upper()
    if norm in KEY_VK_MAP:
        return KEY_VK_MAP[norm]
    raise ValueError(f"Unsupported key name: {key!r}")


EventHandler = Callable[[EventContext], Any]
EventPredicate = Callable[[EventContext], bool]


@dataclass(order=True, slots=True)
class _Subscription:
    sort_key: tuple[int, int]
    callback: EventHandler = field(compare=False)
    owner: str | None = field(compare=False)
    once: bool = field(compare=False)
    sub_id: int = field(compare=False)
    predicate: EventPredicate | None = field(compare=False, default=None)
    throttle_sec: float = field(compare=False, default=0.0)
    last_called_at: float = field(compare=False, default=-1e9)
    calls: int = field(compare=False, default=0)
    total_us: float = field(compare=False, default=0.0)
    active: bool = field(compare=False, default=True)


class EventBus:
    """In-process pub/sub event bus with filters, throttling, profiling, and owner cleanup."""

    def __init__(self, history_limit: int = 256) -> None:
        self._listeners: dict[str, list[_Subscription]] = {}
        self._history: deque[EventContext] = deque(maxlen=max(1, history_limit))
        self._next_id: int = 1
        self._synced: tuple[Any, list[str]] | None = None

    def active_event_names(self) -> list[str]:
        return sorted(self._listeners.keys())

    def _sync_subscriptions(self) -> None:
        """Tell the native side which events anybody listens to, when that has changed."""
        backend, names = get_backend(), self.active_event_names()
        if self._synced is not None and self._synced[0] is backend and self._synced[1] == names:
            return
        sync_fn = getattr(backend, "set_subscribed_events", None)
        if callable(sync_fn):
            sync_fn(names)
        self._synced = backend, names

    def subscribe(
        self,
        event_name: str,
        callback: EventHandler,
        *,
        priority: int = 0,
        once: bool = False,
        owner: str | None = None,
        predicate: EventPredicate | None = None,
        throttle_sec: float = 0.0,
    ) -> int:
        resolved_owner = owner if owner is not None else get_current_owner()
        sub_id = self._next_id
        self._next_id += 1

        entry = _Subscription(
            sort_key=(-priority, sub_id),
            callback=callback,
            owner=resolved_owner,
            once=once,
            sub_id=sub_id,
            predicate=predicate,
            throttle_sec=max(0.0, float(throttle_sec)),
        )
        bucket = self._listeners.setdefault(event_name, [])
        bucket.append(entry)
        bucket.sort()
        self._sync_subscriptions()
        return sub_id

    def unsubscribe(self, callback_or_id: EventHandler | int) -> int:
        removed = 0
        for name in list(self._listeners.keys()):
            before = self._listeners[name]
            if isinstance(callback_or_id, int):
                after = [s for s in before if s.sub_id != callback_or_id]
            else:
                after = [
                    s for s in before if s.callback != callback_or_id
                ]  # == so bound methods match
            self._retire(before, after)
            removed += len(before) - len(after)
            if after:
                self._listeners[name] = after
            else:
                del self._listeners[name]
        if removed:
            self._sync_subscriptions()
        return removed

    def clear_owner(self, owner: str) -> int:
        removed = 0
        for name in list(self._listeners.keys()):
            before = self._listeners[name]
            after = [s for s in before if s.owner != owner]
            self._retire(before, after)
            removed += len(before) - len(after)
            if after:
                self._listeners[name] = after
            else:
                del self._listeners[name]
        if removed:
            self._sync_subscriptions()
        return removed

    @staticmethod
    def _retire(before: list[_Subscription], after: list[_Subscription]) -> None:
        """Those removed while their event is being handed out are not called any more."""
        if len(before) != len(after):
            kept = {s.sub_id for s in after}
            for sub in before:
                sub.active = sub.sub_id in kept

    def clear_all(self) -> None:
        for subs in self._listeners.values():
            self._retire(subs, [])
        self._listeners.clear()
        self._history.clear()
        self._sync_subscriptions()

    def subscriber_count(self, event_name: str | None = None) -> int:
        if event_name is not None:
            return len(self._listeners.get(event_name, ()))
        return sum(len(items) for items in self._listeners.values())

    def recent_events(self, limit: int = 64) -> list[EventContext]:
        items = list(self._history)
        return items[-max(0, limit) :] if limit > 0 else []

    def handler_stats(self) -> list[dict[str, Any]]:
        stats: list[dict[str, Any]] = []
        for event_name, subs in self._listeners.items():
            for sub in subs:
                stats.append(
                    {
                        "sub_id": sub.sub_id,
                        "event": event_name,
                        "owner": sub.owner,
                        "calls": sub.calls,
                        "total_us": round(sub.total_us, 2),
                    }
                )
        return stats

    def dispatch(self, event: EventContext, *, now: float | None = None) -> int:
        self._history.append(event)
        subs = list(self._listeners.get(event.name, ()))
        if event.name.startswith("papyrus:") and event.name != "papyrus:*":
            wildcard = self._listeners.get("papyrus:*")
            if wildcard:
                subs.extend(wildcard)
                subs.sort(key=lambda s: s.sort_key)
        if not subs:
            return 0

        current = time.monotonic() if now is None else float(now)
        executed = 0

        for sub in subs:
            if not sub.active:
                continue
            if sub.predicate is not None:
                matched = safe_call(
                    lambda fn=sub.predicate: bool(fn(event)),
                    f"Event '{event.name}' predicate",
                    sub.owner,
                )
                if not matched or not sub.active:
                    continue

            if sub.throttle_sec > 0.0 and (current - sub.last_called_at) < sub.throttle_sec:
                continue

            sub.last_called_at = current
            if sub.once:  # before the call: it may bring about the same event
                self.unsubscribe(sub.sub_id)

            if sub.owner:
                module_log.record(
                    sub.owner, "event", module_log.event_preview(event.name, event.payload)
                )
            t0 = time.perf_counter()
            res = safe_call(
                lambda fn=sub.callback: fn(event), f"Event '{event.name}' handler", sub.owner
            )
            if inspect.iscoroutine(res):
                from spf.tasks import task_runner

                task_runner.spawn(
                    res,
                    owner=sub.owner,
                    name=f"event:{event.name}",
                )
            sub.total_us += (time.perf_counter() - t0) * 1_000_000.0
            sub.calls += 1
            executed += 1

        return executed


bus = EventBus()


def on(
    event_name: str,
    *,
    priority: int = 0,
    once: bool = False,
    owner: str | None = None,
    predicate: EventPredicate | None = None,
    throttle_sec: float = 0.0,
) -> Callable[[EventHandler], EventHandler]:
    """Decorator registering a handler function on the global SPF EventBus."""

    def _decorator(fn: EventHandler) -> EventHandler:
        bus.subscribe(
            event_name,
            fn,
            priority=priority,
            once=once,
            owner=owner,
            predicate=predicate,
            throttle_sec=throttle_sec,
        )
        return fn

    return _decorator


def off(callback_or_id: EventHandler | int) -> int:
    """Unregister a handler callback or subscription ID from the global EventBus. The key of an
    `on_hotkey` handler goes back to the game."""
    removed = bus.unsubscribe(callback_or_id)
    for owner, taken in list(_hotkey_handlers.items()):
        left = [(fn, entry) for fn, entry in taken if fn != callback_or_id]
        if len(left) != len(taken):
            _hotkey_handlers[owner] = left
            get_backend().clear_hotkeys_for_owner(owner)
            _hotkey_registry[owner] = []
            for _, entry in left:
                _take_key(owner, entry)
    return removed


# owner -> hotkeys the module registered (original combo + the effective one after user remap).
_hotkey_registry: dict[str, list[dict[str, Any]]] = {}


_hotkey_handlers: dict[str, list[tuple[EventHandler, dict[str, Any]]]] = {}


def _take_key(owner: str, entry: dict[str, Any]) -> None:
    keys = entry["vk"], entry["shift"], entry["ctrl"], entry["alt"]
    get_backend().register_hotkey(*keys, owner)
    if owner:
        owned = _hotkey_registry.setdefault(owner, [])
        if entry not in owned:
            owned.append(entry)


def module_hotkeys(owner: str) -> list[dict[str, Any]]:
    return list(_hotkey_registry.get(owner, ()))


def forget_hotkeys(owner: str | None = None) -> None:
    if owner is None:
        _hotkey_registry.clear()
        _hotkey_handlers.clear()
    else:
        _hotkey_registry.pop(owner, None)
        _hotkey_handlers.pop(owner, None)


def on_hotkey(
    key: str | int,
    *,
    shift: bool = False,
    ctrl: bool = False,
    alt: bool = False,
    throttle_sec: float = 0.25,
    priority: int = 0,
    owner: str | None = None,
) -> Callable[[EventHandler], EventHandler]:
    """Register and subscribe to a global Skyrim DirectInput hotkey combo."""
    vk = resolve_key_vk(key)
    req_shift = bool(shift)
    req_ctrl = bool(ctrl)
    req_alt = bool(alt)
    resolved_owner = owner if owner is not None else (get_current_owner() or "")
    orig = module_settings.combo_key(vk, req_shift, req_ctrl, req_alt)
    settings = module_settings.active_settings
    remap = settings.hotkey_override(resolved_owner, orig) if settings and resolved_owner else None
    parsed = module_settings.parse_combo_key(remap) if remap else None
    if parsed is not None:
        vk, req_shift, req_ctrl, req_alt = parsed
    entry = {
        "orig": orig,
        "vk": vk,
        "shift": req_shift,
        "ctrl": req_ctrl,
        "alt": req_alt,
        "remapped": parsed is not None,
    }
    _take_key(resolved_owner, entry)

    def _matches(ev: EventContext) -> bool:
        return (
            int(ev.payload.get("vk", 0)) == vk
            and bool(ev.payload.get("shift", False)) is req_shift
            and bool(ev.payload.get("ctrl", False)) is req_ctrl
            and bool(ev.payload.get("alt", False)) is req_alt
        )

    listen = on(
        "key_down",
        priority=priority,
        owner=owner,
        predicate=_matches,
        throttle_sec=throttle_sec,
    )

    def _decorator(fn: EventHandler) -> EventHandler:
        _hotkey_handlers.setdefault(resolved_owner, []).append((fn, entry))
        return listen(fn)

    return _decorator


def on_mod_event(
    event_name: str,
    *,
    priority: int = 0,
    once: bool = False,
    owner: str | None = None,
    throttle_sec: float = 0.0,
) -> Callable[[EventHandler], EventHandler]:
    """Subscribe to an SKSE ModCallbackEvent matching `event_name` (case-insensitive)."""
    expected = event_name.strip().lower()

    def _matches(ev: EventContext) -> bool:
        return str(ev.payload.get("event_name", "")).lower() == expected

    return on(
        "mod_event",
        priority=priority,
        once=once,
        owner=owner,
        predicate=_matches,
        throttle_sec=throttle_sec,
    )
