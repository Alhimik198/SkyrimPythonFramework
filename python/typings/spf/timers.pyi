from __future__ import annotations

from collections.abc import Callable

TimerCallback = Callable[[], None]

class TimerScheduler:
    def __init__(self, clock: Callable[[], float] | None = ...) -> None: ...
    def after(
        self,
        delay_seconds: float,
        callback: TimerCallback,
        *,
        owner: str | None = ...,
        pause_in_menus: bool = ...,
        now: float | None = ...,
    ) -> int: ...
    def every(
        self,
        interval_seconds: float,
        callback: TimerCallback,
        *,
        owner: str | None = ...,
        pause_in_menus: bool = ...,
        now: float | None = ...,
    ) -> int: ...
    def cancel(self, timer_id: int) -> bool: ...
    def clear_owner(self, owner: str) -> int: ...
    def clear_all(self) -> None: ...
    def count(self) -> int: ...
    def tick(self, now: float | None = ..., *, paused: bool = ...) -> int: ...

scheduler: TimerScheduler

def after(
    delay_seconds: float,
    callback: TimerCallback,
    *,
    owner: str | None = ...,
    pause_in_menus: bool = ...,
) -> int: ...
def every(
    interval_seconds: float,
    callback: TimerCallback,
    *,
    owner: str | None = ...,
    pause_in_menus: bool = ...,
) -> int: ...
def cancel_timer(timer_id: int) -> bool: ...
