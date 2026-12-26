"""Cooperative non-blocking async/await coroutine runner for SPF worker thread."""

from __future__ import annotations

import contextlib
import functools
import inspect
import time
from collections.abc import Awaitable, Callable, Coroutine, Generator
from dataclasses import dataclass, field
from typing import Any, ParamSpec, TypeVar

from spf._backend import get_backend, get_current_owner, module_owner_context
from spf.events import EventPredicate, bus
from spf.timers import scheduler
from spf.types import EventContext, PapyrusFuture

P = ParamSpec("P")
T = TypeVar("T")


@dataclass(frozen=True, slots=True)
class _SleepRequest:
    seconds: float
    pause_in_menus: bool = True


@dataclass(frozen=True, slots=True)
class _EventRequest:
    event_name: str
    predicate: EventPredicate | None = None
    timeout: float | None = None
    pause_in_menus: bool = True


class _SleepAwaitable:
    def __init__(self, seconds: float, pause_in_menus: bool = True) -> None:
        self._req = _SleepRequest(max(0.0, float(seconds)), bool(pause_in_menus))

    def __await__(self) -> Generator[_SleepRequest]:
        return (yield self._req)  # type: ignore[misc]


class _WaitForEventAwaitable:
    def __init__(
        self,
        event_name: str,
        predicate: EventPredicate | None = None,
        timeout: float | None = None,
        pause_in_menus: bool = True,
    ) -> None:
        self._req = _EventRequest(
            event_name=str(event_name),
            predicate=predicate,
            timeout=float(timeout) if timeout is not None else None,
            pause_in_menus=bool(pause_in_menus),
        )

    def __await__(self) -> Generator[_EventRequest, EventContext | None, EventContext | None]:
        return (yield self._req)


def sleep(seconds: float, *, pause_in_menus: bool = True) -> Awaitable[None]:
    """Pause the current async task without blocking the SPF worker thread."""
    return _SleepAwaitable(seconds, pause_in_menus=pause_in_menus)


def wait_for_event(
    event_name: str,
    *,
    predicate: EventPredicate | None = None,
    timeout: float | None = None,
    pause_in_menus: bool = True,
) -> Awaitable[EventContext | None]:
    """Suspend the current async task until `event_name` fires or `timeout` elapses."""
    return _WaitForEventAwaitable(
        event_name,
        predicate=predicate,
        timeout=timeout,
        pause_in_menus=pause_in_menus,
    )


@dataclass(slots=True)
class AsyncTask:
    """Handle for a coroutine scheduled on the SPF worker TaskRunner."""

    task_id: int
    owner: str | None
    name: str
    session_bound: bool
    _coro: Coroutine[Any, Any, Any]
    _runner: TaskRunner
    done: bool = False
    cancelled: bool = False
    result: Any = None
    error: str | None = None
    _timer_id: int | None = None
    _sub_id: int | None = None
    _stepping: bool = False
    _done_callbacks: list[Callable[[AsyncTask], Any]] = field(default_factory=list)

    def cancel(self) -> bool:
        if self.done:
            return False
        self.cancelled = True
        if not self._stepping:  # its code runs right now: it ends at its next await
            self._runner._finalize_cancelled(self)
        return True

    def add_done_callback(self, callback: Callable[[AsyncTask], Any]) -> None:
        if self.done:
            callback(self)
        else:
            self._done_callbacks.append(callback)


class TaskRunner:
    """Drives async coroutines via TimerScheduler, EventBus, and PapyrusFuture callbacks."""

    def __init__(self) -> None:
        self._tasks: dict[int, AsyncTask] = {}
        self._next_id: int = 1
        self._running: AsyncTask | None = None

    @property
    def current(self) -> AsyncTask | None:
        """The task whose code runs now."""
        return self._running

    def count(self) -> int:
        return len(self._tasks)

    def spawn(
        self,
        coro: Coroutine[Any, Any, Any],
        *,
        owner: str | None = None,
        name: str = "",
        session_bound: bool = True,
    ) -> AsyncTask:
        if not inspect.iscoroutine(coro):
            raise TypeError(f"Expected coroutine object, got {type(coro).__name__}")
        task_id = self._next_id
        self._next_id += 1
        resolved_owner = owner if owner is not None else get_current_owner()
        task = AsyncTask(
            task_id=task_id,
            owner=resolved_owner,
            name=name or getattr(coro, "__name__", f"task_{task_id}"),
            session_bound=bool(session_bound),
            _coro=coro,
            _runner=self,
        )
        self._tasks[task_id] = task
        self._step(task, value=None, exc=None)
        return task

    def _cleanup_waits(self, task: AsyncTask) -> None:
        if task._timer_id is not None:
            scheduler.cancel(task._timer_id)
            task._timer_id = None
        if task._sub_id is not None:
            bus.unsubscribe(task._sub_id)
            task._sub_id = None

    def _finish(
        self,
        task: AsyncTask,
        *,
        result: Any = None,
        error: str | None = None,
    ) -> None:
        if task.done:
            return
        self._cleanup_waits(task)
        task.done = True
        task.result = result
        task.error = error
        self._tasks.pop(task.task_id, None)
        callbacks = list(task._done_callbacks)
        task._done_callbacks.clear()
        for cb in callbacks:
            try:
                cb(task)
            except Exception as exc:  # noqa: BLE001
                get_backend().log_error(f"AsyncTask done callback error in '{task.name}': {exc}")

    def _finalize_cancelled(self, task: AsyncTask) -> None:
        """Close the coroutine as its own module: what its `finally` blocks give back is its own."""
        from spf import guard

        self._cleanup_waits(task)
        with module_owner_context(task.owner):
            for _ in range(20):  # an `await` in a `finally` stops the close: on to the outer ones
                try:
                    guard.call_guarded(task._coro.close)
                except RuntimeError as exc:
                    if "ignored GeneratorExit" in str(exc):
                        continue
                    guard.record_failure(task.owner, f"End of AsyncTask '{task.name}'", exc)
                except (Exception, guard.ScriptTimeout) as exc:  # noqa: BLE001
                    guard.record_failure(task.owner, f"End of AsyncTask '{task.name}'", exc)
                break
        self._finish(task, error="Cancelled")

    def _step(
        self,
        task: AsyncTask,
        *,
        value: Any = None,
        exc: BaseException | None = None,
    ) -> None:
        from spf import guard

        while not task.done and not task.cancelled:
            step_ok = True
            t0 = time.perf_counter()
            coro = task._coro
            pending_exc, send_value = exc, value

            def _resume(
                coro: Coroutine[Any, Any, Any] = coro,
                pending_exc: BaseException | None = pending_exc,
                send_value: Any = send_value,
            ) -> Any:
                return coro.throw(pending_exc) if pending_exc is not None else coro.send(send_value)

            outer, self._running, task._stepping = self._running, task, True
            try:
                with module_owner_context(task.owner):
                    yielded = guard.call_guarded(_resume)
                exc = None
            except StopIteration as stop:
                error = "Cancelled" if task.cancelled else None
                self._finish(task, result=stop.value, error=error)
                return
            except (Exception, guard.ScriptTimeout) as run_exc:  # noqa: BLE001
                step_ok = False
                guard.record_failure(task.owner, f"AsyncTask '{task.name}'", run_exc)
                with contextlib.suppress(BaseException):
                    task._coro.close()
                self._finish(task, error=str(run_exc) or type(run_exc).__name__)
                return
            finally:
                self._running, task._stepping = outer, False
                guard.record_call(task.owner, (time.perf_counter() - t0) * 1_000_000.0, step_ok)

            if task.cancelled:  # by its own code, or by something it has called
                self._finalize_cancelled(task)
                return

            if isinstance(yielded, PapyrusFuture):
                if yielded.done:
                    if yielded.ok:
                        value = None
                    else:
                        exc = RuntimeError(
                            yielded.error
                            or f"Papyrus call '{yielded.script_name}.{yielded.func_name}' failed"
                        )
                    continue

                def _on_future_done(fut: PapyrusFuture, _task: AsyncTask = task) -> None:
                    if _task.done or _task.cancelled:
                        return
                    if fut.ok:
                        self._step(_task, value=None)
                    else:
                        err = RuntimeError(
                            fut.error or f"Papyrus call '{fut.script_name}.{fut.func_name}' failed"
                        )
                        self._step(_task, exc=err)

                yielded.add_done_callback(_on_future_done)
                return

            if isinstance(yielded, _SleepRequest):

                def _on_sleep_done(_task: AsyncTask = task) -> None:
                    _task._timer_id = None
                    if not _task.done and not _task.cancelled:
                        self._step(_task, value=None)

                task._timer_id = scheduler.after(
                    yielded.seconds,
                    _on_sleep_done,
                    owner=task.owner,
                    pause_in_menus=yielded.pause_in_menus,
                )
                return

            if isinstance(yielded, _EventRequest):

                def _on_event(ev: EventContext, _task: AsyncTask = task) -> None:
                    _task._sub_id = None
                    if _task._timer_id is not None:
                        scheduler.cancel(_task._timer_id)
                        _task._timer_id = None
                    if not _task.done and not _task.cancelled:
                        self._step(_task, value=ev)

                task._sub_id = bus.subscribe(
                    yielded.event_name,
                    _on_event,
                    once=True,
                    owner=task.owner,
                    predicate=yielded.predicate,
                )
                if yielded.timeout is not None:

                    def _on_timeout(_task: AsyncTask = task) -> None:
                        _task._timer_id = None
                        if _task._sub_id is not None:
                            bus.unsubscribe(_task._sub_id)
                            _task._sub_id = None
                        if not _task.done and not _task.cancelled:
                            self._step(_task, value=None)

                    task._timer_id = scheduler.after(
                        yielded.timeout,
                        _on_timeout,
                        owner=task.owner,
                        pause_in_menus=yielded.pause_in_menus,
                    )
                return

            exc = TypeError(
                f"SPF TaskRunner cannot await {type(yielded).__name__!r}; "
                "supported awaitables: PapyrusFuture, spf.sleep(), spf.wait_for_event()"
            )
            value = None

    def clear_owner(self, owner: str) -> int:
        targets = [t for t in self._tasks.values() if t.owner == owner]
        for t in targets:
            t.cancel()
        return len(targets)

    def clear_session_tasks(self) -> int:
        targets = [t for t in self._tasks.values() if t.session_bound]
        for t in targets:
            t.cancel()
        return len(targets)

    def clear_all(self) -> None:
        for t in list(self._tasks.values()):
            t.cancel()
        self._tasks.clear()


task_runner = TaskRunner()


def spawn_task(
    coro: Coroutine[Any, Any, Any],
    *,
    owner: str | None = None,
    name: str = "",
    session_bound: bool = True,
) -> AsyncTask:
    """Spawn a coroutine onto SPF's cooperative non-blocking TaskRunner."""
    return task_runner.spawn(coro, owner=owner, name=name, session_bound=session_bound)


async def together(*coros: Coroutine[Any, Any, Any]) -> list[Any]:
    """Run coroutines at the same time and wait for all of them; returns their results in order.

    When one raises, the others are cancelled and the exception is raised here.
    """
    results: list[Any] = [None] * len(coros)
    errors: list[Exception] = []

    async def run(index: int, coro: Coroutine[Any, Any, Any]) -> None:
        try:
            results[index] = await coro
        except Exception as exc:  # noqa: BLE001 - handed over to the caller
            errors.append(exc)

    parent = task_runner.current
    bound = parent is None or parent.session_bound
    tasks: list[AsyncTask] = []
    try:
        for i, coro in enumerate(coros):
            tasks.append(spawn_task(run(i, coro), name="together", session_bound=bound))
        while not errors and any(not t.done for t in tasks):
            await sleep(0.05, pause_in_menus=False)
    finally:
        lost = next((t.error for t in tasks if t.error), "")  # timed out, or cancelled by others
        for task in tasks:
            task.cancel()
        for coro in coros[len(tasks) :]:
            coro.close()
    if errors:
        raise errors[0]
    if lost:
        raise RuntimeError(f"a coroutine of together() did not end: {lost}")
    return results


def async_task(
    *,
    owner: str | None = None,
    name: str = "",
    session_bound: bool = True,
) -> Callable[[Callable[P, Coroutine[Any, Any, T]]], Callable[P, AsyncTask]]:
    """Decorator converting an `async def` function into an auto-spawned AsyncTask factory."""

    def _decorator(fn: Callable[P, Coroutine[Any, Any, T]]) -> Callable[P, AsyncTask]:
        resolved_owner = owner if owner is not None else get_current_owner()
        task_name = name or fn.__name__

        @functools.wraps(fn)
        def _wrapper(*args: P.args, **kwargs: P.kwargs) -> AsyncTask:
            return task_runner.spawn(
                fn(*args, **kwargs),
                owner=resolved_owner,
                name=task_name,
                session_bound=session_bound,
            )

        return _wrapper

    return _decorator
