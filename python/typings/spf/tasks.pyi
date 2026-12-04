from __future__ import annotations

from collections.abc import Awaitable, Callable, Coroutine
from typing import Any, ParamSpec, TypeVar

from spf.events import EventPredicate
from spf.types import EventContext

P = ParamSpec("P")
T = TypeVar("T")

def sleep(seconds: float, *, pause_in_menus: bool = ...) -> Awaitable[None]: ...
def wait_for_event(
    event_name: str,
    *,
    predicate: EventPredicate | None = ...,
    timeout: float | None = ...,
    pause_in_menus: bool = ...,
) -> Awaitable[EventContext | None]: ...

class AsyncTask:
    task_id: int
    owner: str | None
    name: str
    session_bound: bool
    done: bool
    cancelled: bool
    result: Any
    error: str | None
    def cancel(self) -> bool: ...
    def add_done_callback(self, callback: Callable[[AsyncTask], Any]) -> None: ...

class TaskRunner:
    def count(self) -> int: ...
    def spawn(
        self,
        coro: Coroutine[Any, Any, Any],
        *,
        owner: str | None = ...,
        name: str = ...,
        session_bound: bool = ...,
    ) -> AsyncTask: ...
    def clear_owner(self, owner: str) -> int: ...
    def clear_session_tasks(self) -> int: ...
    def clear_all(self) -> None: ...

task_runner: TaskRunner

def spawn_task(
    coro: Coroutine[Any, Any, Any],
    *,
    owner: str | None = ...,
    name: str = ...,
    session_bound: bool = ...,
) -> AsyncTask: ...
def async_task(
    *,
    owner: str | None = ...,
    name: str = ...,
    session_bound: bool = ...,
) -> Callable[[Callable[P, Coroutine[Any, Any, T]]], Callable[P, AsyncTask]]: ...
