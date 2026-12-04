from __future__ import annotations

from collections.abc import Callable
from typing import Any

from spf.types import EventContext

EventHandler = Callable[[EventContext], Any]
EventPredicate = Callable[[EventContext], bool]

class EventBus:
    def __init__(self, history_limit: int = ...) -> None: ...
    def subscribe(
        self,
        event_name: str,
        callback: EventHandler,
        *,
        priority: int = ...,
        once: bool = ...,
        owner: str | None = ...,
        predicate: EventPredicate | None = ...,
        throttle_sec: float = ...,
    ) -> int: ...
    def unsubscribe(self, callback_or_id: EventHandler | int) -> int: ...
    def clear_owner(self, owner: str) -> int: ...
    def clear_all(self) -> None: ...
    def subscriber_count(self, event_name: str | None = ...) -> int: ...
    def recent_events(self, limit: int = ...) -> list[EventContext]: ...
    def handler_stats(self) -> list[dict[str, Any]]: ...
    def dispatch(self, event: EventContext, *, now: float | None = ...) -> int: ...

bus: EventBus

def on(
    event_name: str,
    *,
    priority: int = ...,
    once: bool = ...,
    owner: str | None = ...,
    predicate: EventPredicate | None = ...,
    throttle_sec: float = ...,
) -> Callable[[EventHandler], EventHandler]: ...
def off(callback_or_id: EventHandler | int) -> int: ...
def resolve_key_vk(key: str | int) -> int: ...
def on_hotkey(
    key: str | int,
    *,
    shift: bool = ...,
    ctrl: bool = ...,
    alt: bool = ...,
    throttle_sec: float = ...,
    priority: int = ...,
    owner: str | None = ...,
) -> Callable[[EventHandler], EventHandler]: ...
def on_mod_event(
    event_name: str,
    *,
    priority: int = ...,
    once: bool = ...,
    owner: str | None = ...,
    throttle_sec: float = ...,
) -> Callable[[EventHandler], EventHandler]: ...
