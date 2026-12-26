"""High-level `Mechanic`, `StateMachine`, `StackCounter`, and registry for Skyrim mechanics."""

from __future__ import annotations

import contextlib
import time
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend, get_current_owner
from spf.api import emit_event
from spf.events import EventHandler, bus
from spf.storage import ScopedStorage, get_global_storage, get_save_storage
from spf.timers import TimerCallback, scheduler


@dataclass(frozen=True, slots=True)
class _Transition:
    event: str
    source: str
    target: str
    guard: Callable[[Any], bool] | None = None
    action: Callable[[Any], None] | None = None


class StateMachine:
    """Deterministic finite state machine for multi-phase gameplay mechanics."""

    def __init__(self, initial_state: str, *, max_history: int = 32) -> None:
        self._state: str = initial_state
        self._transitions: dict[tuple[str, str], list[_Transition]] = {}
        self._wildcard: dict[str, list[_Transition]] = {}
        self._history: list[str] = [initial_state]
        self._max_history = max(1, max_history)

    @property
    def state(self) -> str:
        return self._state

    @property
    def history(self) -> list[str]:
        return list(self._history)

    def add_transition(
        self,
        event: str,
        source: str,
        target: str,
        *,
        guard: Callable[[Any], bool] | None = None,
        action: Callable[[Any], None] | None = None,
    ) -> None:
        tr = _Transition(event=event, source=source, target=target, guard=guard, action=action)
        if source == "*":
            self._wildcard.setdefault(event, []).append(tr)
        else:
            self._transitions.setdefault((source, event), []).append(tr)

    def _find_match(self, event: str, payload: Any = None) -> _Transition | None:
        candidates = list(self._transitions.get((self._state, event), ()))
        candidates.extend(self._wildcard.get(event, ()))
        for tr in candidates:
            if tr.guard is None or tr.guard(payload):
                return tr
        return None

    def can_trigger(self, event: str, payload: Any = None) -> bool:
        return self._find_match(event, payload) is not None

    def trigger(self, event: str, payload: Any = None) -> bool:
        tr = self._find_match(event, payload)
        if tr is None:
            return False
        self._state = tr.target
        self._history.append(tr.target)
        if len(self._history) > self._max_history:
            del self._history[0]
        if tr.action is not None:
            tr.action(payload)
        return True


class StackCounter:
    """Bounded stack counter with optional monotonic decay duration."""

    def __init__(self, max_stacks: int = 5, decay_seconds: float = 0.0) -> None:
        self.max_stacks = max(1, int(max_stacks))
        self.decay_seconds = max(0.0, float(decay_seconds))
        self._count: int = 0
        self._expires_at: float = 0.0

    def _sync_decay(self, now: float | None = None) -> None:
        if self.decay_seconds > 0.0 and self._count > 0:
            current = time.monotonic() if now is None else float(now)
            if current >= self._expires_at:
                self._count = 0
                self._expires_at = 0.0

    def count(self, *, now: float | None = None) -> int:
        self._sync_decay(now)
        return self._count

    def add(self, amount: int = 1, *, now: float | None = None) -> int:
        self._sync_decay(now)
        if amount <= 0:
            return self._count
        self._count = min(self.max_stacks, self._count + int(amount))
        if self.decay_seconds > 0.0:
            current = time.monotonic() if now is None else float(now)
            self._expires_at = current + self.decay_seconds
        return self._count

    def consume(self, amount: int = 1, *, now: float | None = None) -> bool:
        self._sync_decay(now)
        if amount <= 0 or self._count < amount:
            return False
        self._count -= int(amount)
        if self._count == 0:
            self._expires_at = 0.0
        return True

    def clear(self) -> None:
        self._count = 0
        self._expires_at = 0.0


class Mechanic:
    """Base class for modular Skyrim mechanics with scoped events, timers, and storage."""

    mechanic_id: str = ""
    tick_interval: float | None = None
    pause_tick_in_menus: bool = True

    def __init__(self, mechanic_id: str | None = None, *, owner: str | None = None) -> None:
        resolved_owner = owner or get_current_owner()
        self.id: str = mechanic_id or self.mechanic_id or self.__class__.__name__
        self.owner: str = resolved_owner or self.id
        self.enabled: bool = False
        self._sub_ids: list[int] = []
        self._timer_ids: list[int] = []
        self._cooldowns: dict[str, float] = {}
        self.save_storage: ScopedStorage = get_save_storage(self.owner)
        self.global_storage: ScopedStorage = get_global_storage(self.owner)

    def on(self, event_name: str, handler: EventHandler, *, priority: int = 0) -> int:
        sub_id = bus.subscribe(event_name, handler, priority=priority, owner=self.owner)
        self._sub_ids.append(sub_id)
        return sub_id

    def after(
        self,
        delay_seconds: float,
        callback: TimerCallback,
        *,
        pause_in_menus: bool = True,
    ) -> int:
        tid = 0

        def _fire() -> None:
            # One-shot: forget the id once it fired so long sessions do not accumulate ids.
            with contextlib.suppress(ValueError):
                self._timer_ids.remove(tid)
            callback()

        tid = scheduler.after(delay_seconds, _fire, owner=self.owner, pause_in_menus=pause_in_menus)
        self._timer_ids.append(tid)
        return tid

    def every(
        self,
        interval_seconds: float,
        callback: TimerCallback,
        *,
        pause_in_menus: bool = True,
    ) -> int:
        tid = scheduler.every(
            interval_seconds, callback, owner=self.owner, pause_in_menus=pause_in_menus
        )
        self._timer_ids.append(tid)
        return tid

    def cooldown(self, key: str, duration_seconds: float, *, now: float | None = None) -> bool:
        """Return True and start cooldown if ready; False if still cooling down."""
        current = time.monotonic() if now is None else float(now)
        expires = self._cooldowns.get(key, 0.0)
        if current < expires:
            return False
        if len(self._cooldowns) >= 256:  # keys made of NPC ids would pile up all session
            self._cooldowns = {k: end for k, end in self._cooldowns.items() if end > current}
        self._cooldowns[key] = current + max(0.0, float(duration_seconds))
        return True

    def clear_cooldown(self, key: str) -> None:
        self._cooldowns.pop(key, None)

    def activate(self) -> None:
        if self.enabled:
            return
        self.enabled = True
        if self.tick_interval is not None and self.tick_interval > 0:
            self.every(
                self.tick_interval,
                self._dispatch_tick,
                pause_in_menus=self.pause_tick_in_menus,
            )
        from spf import guard

        before = guard._owner_stats(self.owner).errors
        guard.run(self.on_enable, f"Mechanic '{self.id}'.on_enable", self.owner)
        if guard._owner_stats(self.owner).errors > before:  # half made, it must not tick
            self.deactivate()
            return
        emit_event(
            "mechanic_activated",
            {"mechanic_id": self.id, "owner": self.owner},
            source="spf",
        )

    def deactivate(self) -> None:
        if not self.enabled:
            return
        self.enabled = False
        try:
            from spf import guard

            guard.run(self.on_disable, f"Mechanic '{self.id}'.on_disable", self.owner)
        finally:
            for sid in self._sub_ids:
                bus.unsubscribe(sid)
            self._sub_ids.clear()
            for tid in self._timer_ids:
                scheduler.cancel(tid)
            self._timer_ids.clear()
            emit_event(
                "mechanic_deactivated",
                {"mechanic_id": self.id, "owner": self.owner},
                source="spf",
            )

    def _dispatch_tick(self) -> None:
        if self.enabled:
            self.on_tick()

    def on_enable(self) -> None:
        """Override to subscribe to events or initialize mechanic state."""

    def on_disable(self) -> None:
        """Override to clean up custom resources when disabled or reloaded."""

    def on_tick(self) -> None:
        """Override to run periodic logic when `tick_interval` is set."""


class MechanicRegistry:
    """Tracks registered Mechanic instances keyed by owning SPF module."""

    def __init__(self) -> None:
        self._mechanics: dict[str, Mechanic] = {}

    def register(self, mechanic: Mechanic, *, auto_activate: bool = True) -> Mechanic:
        existing = self._mechanics.get(mechanic.id)
        if existing is not None and existing is not mechanic:
            existing.deactivate()
        self._mechanics[mechanic.id] = mechanic
        if auto_activate:
            mechanic.activate()
        return mechanic

    def get(self, mechanic_id: str) -> Mechanic | None:
        return self._mechanics.get(mechanic_id)

    def list_mechanics(self) -> list[dict[str, Any]]:
        return [
            {
                "id": m.id,
                "owner": m.owner,
                "enabled": m.enabled,
                "class": type(m).__name__,
            }
            for m in self._mechanics.values()
        ]

    def deactivate_owner(self, owner: str) -> int:
        to_remove = [mid for mid, mech in self._mechanics.items() if mech.owner == owner]
        count = 0
        for mid in to_remove:
            mech = self._mechanics.pop(mid)
            try:
                mech.deactivate()
            except Exception as exc:  # noqa: BLE001
                get_backend().log_error(f"Error deactivating mechanic '{mid}': {exc}")
            count += 1
        return count

    def deactivate_all(self) -> None:
        for mid in list(self._mechanics.keys()):
            mech = self._mechanics.pop(mid)
            try:
                mech.deactivate()
            except Exception as exc:  # noqa: BLE001
                get_backend().log_error(f"Error deactivating mechanic '{mid}': {exc}")


registry = MechanicRegistry()


def register_mechanic(mechanic: Mechanic, *, auto_activate: bool = True) -> Mechanic:
    """Register and optionally activate a Mechanic instance under the current module owner."""
    return registry.register(mechanic, auto_activate=auto_activate)


def mechanic(mechanic_id: str | None = None) -> Callable[[type[Mechanic]], type[Mechanic]]:
    """Class decorator to instantiate and register a Mechanic subclass immediately."""

    def _decorator(cls: type[Mechanic]) -> type[Mechanic]:
        instance = cls(mechanic_id=mechanic_id)
        register_mechanic(instance, auto_activate=True)
        return cls

    return _decorator
