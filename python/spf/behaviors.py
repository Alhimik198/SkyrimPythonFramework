"""Zero-CK Virtual Script Attachment engine (`FormBehavior`) with per-instance persistence."""

from __future__ import annotations

import inspect
import time
from collections.abc import Callable, Sequence
from dataclasses import dataclass, field
from typing import Any, TypeVar

from spf import api
from spf._backend import get_current_owner, safe_call
from spf.events import bus
from spf.storage import ScopedStorage
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext

B = TypeVar("B", bound="FormBehavior")


class BehaviorState:
    """Save-bound per-instance state container backed by `ScopedStorage` via stable_key."""

    def __init__(self, behavior_id: str, instance_key: str) -> None:
        self._storage = ScopedStorage(f"behavior_{behavior_id}", kind="save")
        self._key = instance_key
        self._loaded = False
        self._data: dict[str, Any] = {}

    def _ensure_loaded(self) -> dict[str, Any]:
        if not self._loaded:
            raw = self._storage.get(self._key, {})
            self._data = dict(raw) if isinstance(raw, dict) else {}
            self._loaded = True
        return self._data

    def _flush(self) -> None:
        self._storage.set(self._key, self._data)

    def get(self, key: str, default: Any = None) -> Any:
        return self._ensure_loaded().get(key, default)

    def set(self, key: str, value: Any) -> Any:
        data = self._ensure_loaded()
        data[str(key)] = value
        self._flush()
        return value

    def update(self, mapping: dict[str, Any]) -> None:
        data = self._ensure_loaded()
        data.update({str(k): v for k, v in mapping.items()})
        self._flush()

    def delete(self, key: str) -> bool:
        data = self._ensure_loaded()
        if key in data:
            del data[key]
            self._flush()
            return True
        return False

    def clear(self) -> None:
        self._data = {}
        self._loaded = True
        self._storage.delete(self._key)

    def to_dict(self) -> dict[str, Any]:
        return dict(self._ensure_loaded())


class FormBehavior:
    """Base class for Python scripts virtually attached to Skyrim Forms without CK ESP edits."""

    form_id: int
    stable_key: str
    behavior_id: str
    owner: str | None
    state: BehaviorState

    def __init__(
        self,
        *,
        form_id: int,
        stable_key: str,
        behavior_id: str,
        owner: str | None,
        state: BehaviorState,
    ) -> None:
        self.form_id = int(form_id)
        self.stable_key = stable_key
        self.behavior_id = behavior_id
        self.owner = owner
        self.state = state

    def on_attach(self) -> Any:
        pass

    def on_activate(self, activator_id: int, event: EventContext) -> Any:
        pass

    def on_hit(self, cause_id: int, source_id: int, event: EventContext) -> Any:
        pass

    def on_equip(self, actor_id: int, equipped: bool, event: EventContext) -> Any:
        pass

    def on_death(self, killer_id: int, event: EventContext) -> Any:
        pass

    def on_combat_state(self, target_id: int, state: str, event: EventContext) -> Any:
        pass

    def on_magic_effect(self, caster_id: int, effect_id: int, event: EventContext) -> Any:
        pass

    def on_cell_attach(self, attached: bool, event: EventContext) -> Any:
        pass

    def on_object_loaded(self, loaded: bool, event: EventContext) -> Any:
        pass

    def on_lock_changed(self, event: EventContext) -> Any:
        pass

    def on_crosshair_focus(self, focused: bool, event: EventContext) -> Any:
        pass

    def on_tick(self) -> Any:
        pass


_HOOK_TO_EVENT: dict[str, str] = {
    "on_activate": "actor_activate",
    "on_hit": "actor_hit",
    "on_equip": "actor_equip",
    "on_death": "actor_death",
    "on_combat_state": "combat_state",
    "on_magic_effect": "magic_effect_apply",
    "on_cell_attach": "cell_attach_detach",
    "on_object_loaded": "object_loaded",
    "on_lock_changed": "lock_changed",
    "on_crosshair_focus": "crosshair_ref",
}


def _is_overridden(cls: type[FormBehavior], method_name: str) -> bool:
    return getattr(cls, method_name, None) is not getattr(FormBehavior, method_name, None)


@dataclass(slots=True)
class _BehaviorRegistration:
    reg_id: int
    behavior_id: str
    behavior_cls: type[FormBehavior]
    owner: str | None
    form_ids: set[int]
    stable_keys: tuple[str, ...]
    editor_ids: tuple[str, ...]
    keywords_lower: tuple[str, ...]
    form_types: set[int]
    predicate: Callable[[int, EventContext], bool] | None
    tick_interval: float | None
    pause_in_menus: bool
    has_static_filter: bool
    instances: dict[int, FormBehavior] = field(default_factory=dict)
    resolved_static_ids: set[int] = field(default_factory=set)
    resolved_keys: set[str] = field(default_factory=set)
    resolved_edids: set[str] = field(default_factory=set)
    ask_again: float = 0.0  # when to look anew for ids that were not found
    patience: float = 2.0
    last_crosshair_id: int = 0
    sub_ids: list[int] = field(default_factory=list)
    timer_id: int | None = None


class BehaviorManager:
    """Matches live Skyrim events to FormBehavior classes with minimal IPC and owner cleanup."""

    def __init__(self) -> None:
        self._regs: dict[int, _BehaviorRegistration] = {}
        self._next_id: int = 1
        self._meta_cache: dict[int, Any] = {}

    def registration_count(self) -> int:
        return len(self._regs)

    def clear_instance_cache(self) -> None:
        self._meta_cache.clear()
        for reg in self._regs.values():
            reg.instances.clear()
            reg.resolved_static_ids = set(reg.form_ids)
            reg.resolved_keys.clear()
            reg.resolved_edids.clear()
            reg.ask_again, reg.patience = 0.0, 2.0
            reg.last_crosshair_id = 0

    def register(
        self,
        behavior_cls: type[FormBehavior],
        *,
        behavior_id: str | None = None,
        form_ids: Sequence[int] | None = None,
        stable_keys: Sequence[str] | None = None,
        editor_ids: Sequence[str] | None = None,
        keywords: Sequence[str] | None = None,
        form_types: Sequence[int] | None = None,
        predicate: Callable[[int, EventContext], bool] | None = None,
        tick_interval: float | None = None,
        pause_in_menus: bool = True,
        owner: str | None = None,
    ) -> int:
        reg_id = self._next_id
        self._next_id += 1
        resolved_owner = owner if owner is not None else get_current_owner()
        bid = (behavior_id or behavior_cls.__name__).strip() or f"behavior_{reg_id}"

        fids = {int(fid) for fid in (form_ids or ()) if int(fid) > 0}
        skeys = tuple(str(k).strip() for k in (stable_keys or ()) if str(k).strip())
        edids = tuple(str(e).strip() for e in (editor_ids or ()) if str(e).strip())
        kws = tuple(str(kw).strip().lower() for kw in (keywords or ()) if str(kw).strip())
        ftypes = {int(ft) for ft in (form_types or ())}
        has_static = bool(fids or skeys or edids)

        reg = _BehaviorRegistration(
            reg_id=reg_id,
            behavior_id=bid,
            behavior_cls=behavior_cls,
            owner=resolved_owner,
            form_ids=fids,
            stable_keys=skeys,
            editor_ids=edids,
            keywords_lower=kws,
            form_types=ftypes,
            predicate=predicate,
            tick_interval=float(tick_interval) if tick_interval is not None else None,
            pause_in_menus=bool(pause_in_menus),
            has_static_filter=has_static,
            resolved_static_ids=set(fids),
        )
        self._regs[reg_id] = reg

        for hook_name, event_name in _HOOK_TO_EVENT.items():
            if not _is_overridden(behavior_cls, hook_name):
                continue
            sub_id = bus.subscribe(
                event_name,
                lambda ev, _reg=reg, _hook=hook_name: self._dispatch_event(_reg, _hook, ev),
                owner=resolved_owner,
            )
            reg.sub_ids.append(sub_id)

        if (
            reg.tick_interval is not None
            and reg.tick_interval > 0.0
            and _is_overridden(behavior_cls, "on_tick")
        ):
            reg.timer_id = scheduler.every(
                reg.tick_interval,
                lambda _reg=reg: self._dispatch_tick(_reg),
                owner=resolved_owner,
                pause_in_menus=reg.pause_in_menus,
            )

        return reg_id

    def _run_hook(
        self,
        reg: _BehaviorRegistration,
        inst: FormBehavior,
        method_name: str,
        *args: Any,
    ) -> None:
        fn = getattr(inst, method_name)
        res = fn(*args)
        if inspect.iscoroutine(res):
            task_runner.spawn(
                res,
                owner=reg.owner,
                name=f"behavior:{reg.behavior_id}.{method_name}",
            )

    def _refresh_static_ids(self, reg: _BehaviorRegistration) -> None:
        """Each question waits for a frame of the game, so what is not found (a plugin that is not
        installed) is asked for ever more rarely."""
        found = len(reg.resolved_keys) + len(reg.resolved_edids)
        if found == len(set(reg.stable_keys)) + len(set(reg.editor_ids)):
            return
        now = time.monotonic()
        if now < reg.ask_again:
            return
        reg.ask_again, reg.patience = now + reg.patience, min(reg.patience * 2.0, 60.0)
        for key in reg.stable_keys:
            if key in reg.resolved_keys:
                continue
            snap = api.resolve_stable_key(key)
            if snap is not None and snap.valid and snap.form_id > 0:
                reg.resolved_static_ids.add(snap.form_id)
                reg.resolved_keys.add(key)

        for edid in reg.editor_ids:
            if edid in reg.resolved_edids:
                continue
            snap = api.lookup_form_by_editor_id(edid)
            if snap is not None and snap.valid and snap.form_id > 0:
                reg.resolved_static_ids.add(snap.form_id)
                reg.resolved_edids.add(edid)

    _META_CACHE_MAX = 4096

    def invalidate_form(self, form_id: int) -> None:
        """Forget cached metadata (keywords/type) of a form after it was edited."""
        self._meta_cache.pop(int(form_id), None)

    def _get_details_cached(self, form_id: int) -> Any:
        if form_id not in self._meta_cache:
            if len(self._meta_cache) >= self._META_CACHE_MAX:
                self._meta_cache.clear()
            details = api.get_form_details(form_id)
            if details is None:  # the game may just have been too busy to answer
                return None
            self._meta_cache[form_id] = details
        return self._meta_cache[form_id]

    def _matches(self, reg: _BehaviorRegistration, form_id: int, ev: EventContext) -> bool:
        if form_id <= 0:
            return False
        if reg.has_static_filter:
            if form_id not in reg.resolved_static_ids:
                self._refresh_static_ids(reg)
            if form_id not in reg.resolved_static_ids:
                return False

        if reg.keywords_lower or reg.form_types:
            details = self._get_details_cached(form_id)
            if details is None:
                return False
            # A placed item is a REFR: accept the reference type or its base object type.
            if reg.form_types and not (
                {details.form_type, details.base_form_type} & reg.form_types
            ):
                return False
            if reg.keywords_lower:
                det_kws = {kw.lower() for kw in details.keywords}
                if not any(req in det_kws for req in reg.keywords_lower):
                    return False

        if reg.predicate is not None and not reg.predicate(form_id, ev):
            return False

        return bool(reg.has_static_filter or reg.keywords_lower or reg.form_types or reg.predicate)

    def _get_or_attach(self, reg: _BehaviorRegistration, form_id: int) -> FormBehavior:
        existing = reg.instances.get(form_id)
        if existing is not None:
            return existing

        stable_key = ""
        details = self._meta_cache.get(form_id)
        if details is not None and details.stable_key:
            stable_key = details.stable_key
        else:
            snap = api.lookup_form(form_id)
            if snap is not None and snap.stable_key:
                stable_key = snap.stable_key
        if not stable_key:
            stable_key = f"form:0x{form_id:08X}"

        state = BehaviorState(reg.behavior_id, stable_key)
        inst = reg.behavior_cls(
            form_id=form_id,
            stable_key=stable_key,
            behavior_id=reg.behavior_id,
            owner=reg.owner,
            state=state,
        )
        reg.instances[form_id] = inst
        try:
            self._run_hook(reg, inst, "on_attach")
        except BaseException:
            # A failed attach must not leave a half-initialised instance receiving hooks.
            reg.instances.pop(form_id, None)
            raise
        return inst

    def _extract_candidate_ids(self, hook_name: str, ev: EventContext) -> list[int]:
        p = ev.payload
        if hook_name == "on_equip":
            candidates = (p.get("base_id", 0), p.get("original_ref_id", 0), p.get("actor_id", 0))
            return [int(c) for c in candidates if int(c or 0) > 0]
        if hook_name in ("on_activate", "on_hit", "on_magic_effect"):
            fid = int(p.get("target_id", 0) or 0)
            return [fid] if fid > 0 else []
        if hook_name in ("on_death", "on_combat_state"):
            fid = int(p.get("actor_id", 0) or 0)
            return [fid] if fid > 0 else []
        fid = int(p.get("ref_id", 0) or 0)
        return [fid] if fid > 0 else []

    def _dispatch_event(self, reg: _BehaviorRegistration, hook_name: str, ev: EventContext) -> None:
        if hook_name == "on_crosshair_focus":
            new_id = int(ev.payload.get("ref_id", 0) or 0)
            old_id = reg.last_crosshair_id
            reg.last_crosshair_id = new_id
            if old_id > 0 and old_id != new_id and old_id in reg.instances:
                self._run_hook(reg, reg.instances[old_id], "on_crosshair_focus", False, ev)
            if new_id > 0 and self._matches(reg, new_id, ev):
                inst = self._get_or_attach(reg, new_id)
                self._run_hook(reg, inst, "on_crosshair_focus", True, ev)
            return

        p = ev.payload
        for cid in self._extract_candidate_ids(hook_name, ev):
            if not self._matches(reg, cid, ev):
                continue
            going = not p.get("attached" if hook_name == "on_cell_attach" else "loaded", True)
            if going and cid not in reg.instances:
                continue  # it leaves the world: no reason to start with it now
            inst = self._get_or_attach(reg, cid)
            if hook_name == "on_activate":
                self._run_hook(reg, inst, "on_activate", int(p.get("activator_id", 0) or 0), ev)
            elif hook_name == "on_hit":
                self._run_hook(
                    reg,
                    inst,
                    "on_hit",
                    int(p.get("cause_id", 0) or 0),
                    int(p.get("source_id", 0) or 0),
                    ev,
                )
            elif hook_name == "on_equip":
                self._run_hook(
                    reg,
                    inst,
                    "on_equip",
                    int(p.get("actor_id", 0) or 0),
                    bool(p.get("equipped", False)),
                    ev,
                )
            elif hook_name == "on_death":
                self._run_hook(reg, inst, "on_death", int(p.get("killer_id", 0) or 0), ev)
            elif hook_name == "on_combat_state":
                self._run_hook(
                    reg,
                    inst,
                    "on_combat_state",
                    int(p.get("target_id", 0) or 0),
                    str(p.get("state", "none")),
                    ev,
                )
            elif hook_name == "on_magic_effect":
                self._run_hook(
                    reg,
                    inst,
                    "on_magic_effect",
                    int(p.get("caster_id", 0) or 0),
                    int(p.get("effect_id", 0) or 0),
                    ev,
                )
            elif hook_name == "on_cell_attach":
                self._run_hook(reg, inst, "on_cell_attach", bool(p.get("attached", False)), ev)
            elif hook_name == "on_object_loaded":
                self._run_hook(reg, inst, "on_object_loaded", bool(p.get("loaded", False)), ev)
            elif hook_name == "on_lock_changed":
                self._run_hook(reg, inst, "on_lock_changed", ev)

    def _dispatch_tick(self, reg: _BehaviorRegistration) -> None:
        for inst in list(reg.instances.values()):  # an error of one must not stop the others
            name = f"Behavior '{reg.behavior_id}'.on_tick"
            safe_call(lambda one=inst: self._run_hook(reg, one, "on_tick"), name, reg.owner)

    def clear_owner(self, owner: str) -> int:
        to_remove = [rid for rid, reg in self._regs.items() if reg.owner == owner]
        for rid in to_remove:
            reg = self._regs.pop(rid)
            for sid in reg.sub_ids:
                bus.unsubscribe(sid)
            if reg.timer_id is not None:
                scheduler.cancel(reg.timer_id)
            reg.instances.clear()
        return len(to_remove)

    def clear_all(self) -> None:
        for rid in list(self._regs.keys()):
            reg = self._regs.pop(rid)
            for sid in reg.sub_ids:
                bus.unsubscribe(sid)
            if reg.timer_id is not None:
                scheduler.cancel(reg.timer_id)
            reg.instances.clear()
        self._meta_cache.clear()


behavior_manager = BehaviorManager()


def bind_behavior(
    *,
    behavior_id: str | None = None,
    form_ids: Sequence[int] | None = None,
    stable_keys: Sequence[str] | None = None,
    editor_ids: Sequence[str] | None = None,
    keywords: Sequence[str] | None = None,
    form_types: Sequence[int] | None = None,
    predicate: Callable[[int, EventContext], bool] | None = None,
    tick_interval: float | None = None,
    pause_in_menus: bool = True,
    owner: str | None = None,
) -> Callable[[type[B]], type[B]]:
    """Decorator virtually attaching a `FormBehavior` subclass to matching Skyrim forms."""

    def _decorator(cls: type[B]) -> type[B]:
        behavior_manager.register(
            cls,
            behavior_id=behavior_id,
            form_ids=form_ids,
            stable_keys=stable_keys,
            editor_ids=editor_ids,
            keywords=keywords,
            form_types=form_types,
            predicate=predicate,
            tick_interval=tick_interval,
            pause_in_menus=pause_in_menus,
            owner=owner,
        )
        return cls

    return _decorator
