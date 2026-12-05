"""Non-blocking monotonic timers running on the SPF Python worker thread."""

from __future__ import annotations

import time
from collections.abc import Callable
from dataclasses import dataclass

from spf._backend import get_current_owner, safe_call

TimerCallback = Callable[[], None]


@dataclass(slots=True)
class _TimerEntry:
    timer_id: int
    next_fire: float
    interval: float | None
    callback: TimerCallback
    owner: str | None
    pause_in_menus: bool = True


class TimerScheduler:
    """Manages one-shot and repeating timers driven by the runtime loop clock."""

    def __init__(self, clock: Callable[[], float] | None = None) -> None:
        self._clock = clock or time.monotonic
        self._timers: dict[int, _TimerEntry] = {}
        self._next_id: int = 1
        self._last_real_now: float | None = None
        self._paused_offset: float = 0.0
        self._is_paused: bool = False

    def _resolve_real_now(self, now: float | None) -> float:
        if now is not None:
            return float(now)
        if self._clock is time.monotonic and self._last_real_now is not None:
            return self._last_real_now
        return float(self._clock())

    def after(
        self,
        delay_seconds: float,
        callback: TimerCallback,
        *,
        owner: str | None = None,
        pause_in_menus: bool = True,
        now: float | None = None,
    ) -> int:
        delay = max(0.0, float(delay_seconds))
        current_real = self._resolve_real_now(now)
        base = (current_real - self._paused_offset) if pause_in_menus else current_real
        return self._add_timer(base + delay, None, callback, owner, pause_in_menus)

    def every(
        self,
        interval_seconds: float,
        callback: TimerCallback,
        *,
        owner: str | None = None,
        pause_in_menus: bool = True,
        now: float | None = None,
    ) -> int:
        interval = max(0.01, float(interval_seconds))
        current_real = self._resolve_real_now(now)
        base = (current_real - self._paused_offset) if pause_in_menus else current_real
        return self._add_timer(base + interval, interval, callback, owner, pause_in_menus)

    def _add_timer(
        self,
        next_fire: float,
        interval: float | None,
        callback: TimerCallback,
        owner: str | None,
        pause_in_menus: bool,
    ) -> int:
        timer_id = self._next_id
        self._next_id += 1
        resolved_owner = owner if owner is not None else get_current_owner()
        self._timers[timer_id] = _TimerEntry(
            timer_id=timer_id,
            next_fire=next_fire,
            interval=interval,
            callback=callback,
            owner=resolved_owner,
            pause_in_menus=bool(pause_in_menus),
        )
        return timer_id

    def cancel(self, timer_id: int) -> bool:
        return self._timers.pop(timer_id, None) is not None

    def clear_owner(self, owner: str) -> int:
        to_remove = [tid for tid, entry in self._timers.items() if entry.owner == owner]
        for tid in to_remove:
            del self._timers[tid]
        return len(to_remove)

    def clear_all(self) -> None:
        self._timers.clear()
        self._last_real_now = None
        self._paused_offset = 0.0
        self._is_paused = False

    def count(self) -> int:
        return len(self._timers)

    def seconds_until_next(self, now: float | None = None, *, paused: bool = False) -> float | None:
        """Seconds until the earliest timer that can fire, or None when nothing is armed."""
        if not self._timers:
            return None
        current_real = float(self._clock() if now is None else now)
        offset = self._paused_offset
        if self._last_real_now is not None and paused:
            offset += max(0.0, current_real - self._last_real_now)
        current_game = current_real - offset
        best: float | None = None
        for entry in self._timers.values():
            if paused and entry.pause_in_menus:
                continue
            base = current_game if entry.pause_in_menus else current_real
            delta = max(0.0, entry.next_fire - base)
            if best is None or delta < best:
                best = delta
        return best

    def tick(self, now: float | None = None, *, paused: bool = False) -> int:
        current_real = float(self._clock() if now is None else now)
        if self._last_real_now is not None:
            dt = max(0.0, current_real - self._last_real_now)
            if paused:
                self._paused_offset += dt
        self._last_real_now = current_real
        self._is_paused = bool(paused)

        current_game = current_real - self._paused_offset
        due = [
            entry
            for entry in self._timers.values()
            if not (paused and entry.pause_in_menus)
            and entry.next_fire <= (current_game if entry.pause_in_menus else current_real)
        ]
        due.sort(key=lambda item: (item.next_fire, item.timer_id))

        fired = 0
        for entry in due:
            if entry.timer_id not in self._timers:
                continue
            clock_now = current_game if entry.pause_in_menus else current_real
            if entry.interval is None:
                self._timers.pop(entry.timer_id, None)
            else:
                next_t = entry.next_fire + entry.interval
                if next_t <= clock_now:
                    next_t = clock_now + entry.interval
                entry.next_fire = next_t

            safe_call(entry.callback, f"Timer #{entry.timer_id}", entry.owner)
            fired += 1
        return fired


scheduler = TimerScheduler()


def after(
    delay_seconds: float,
    callback: TimerCallback,
    *,
    owner: str | None = None,
    pause_in_menus: bool = True,
) -> int:
    """Schedule a one-shot callback after `delay_seconds`."""
    return scheduler.after(delay_seconds, callback, owner=owner, pause_in_menus=pause_in_menus)


def every(
    interval_seconds: float,
    callback: TimerCallback,
    *,
    owner: str | None = None,
    pause_in_menus: bool = True,
) -> int:
    """Schedule a repeating callback every `interval_seconds`."""
    return scheduler.every(interval_seconds, callback, owner=owner, pause_in_menus=pause_in_menus)


def cancel_timer(timer_id: int) -> bool:
    """Cancel a previously scheduled timer by ID."""
    return scheduler.cancel(timer_id)
