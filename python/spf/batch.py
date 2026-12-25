"""Batched game reads: many queries for the price of ONE game-thread round trip.

Every synchronous read (``spf.get_actor``, ``spf.get_distance``...) waits for Skyrim's game
thread to drain SPF's queue, which happens about once per frame (~16 ms at 60 FPS). Ten
separate reads can therefore cost ~10 frames. A :class:`Batch` sends them together and is
executed inside a single game-thread task::

    with spf.Batch() as b:
        player = b.get_player()
        enemy = b.get_actor(0x0001A66B)
        dist = b.get_distance(0x0001A66B)
    print(player.value.health, enemy.value.name, dist.value)

Results are converted exactly like the corresponding ``spf.*`` function (``ActorSnapshot``,
``FormSnapshot``...). ``spf.read_many([...])`` is the functional shortcut.
"""

from __future__ import annotations

from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass, field
from typing import Any

from spf import _backend, actor_ai, api, npc_control

__all__ = ["Batch", "BatchResult", "SUPPORTED_OPS", "read_many"]

# op name -> public function whose conversion logic is reused (by replaying the raw value).
SUPPORTED_OPS: dict[str, Callable[..., Any]] = {
    "get_player": api.get_player,
    "get_actor": api.get_actor,
    "get_actor_extended": api.get_actor_extended,
    "get_actor_value": api.get_actor_value,
    "lookup_form": api.lookup_form,
    "lookup_form_by_editor_id": api.lookup_form_by_editor_id,
    "lookup_form_by_mod_and_id": api.lookup_form_by_mod_and_id,
    "get_world": api.get_world,
    "get_crosshair_ref": api.get_crosshair_ref,
    "get_references_in_range": api.get_references_in_range,
    "get_inventory": api.get_inventory,
    "get_quest": api.get_quest,
    "get_form_details": api.get_form_details,
    "get_ref_details": actor_ai.get_ref_details,
    "get_npc_ai_state": npc_control.get_npc_ai_state,
    "has_perk": api.has_perk,
    "has_spell": api.has_spell,
    "has_keyword": api.has_keyword,
    "get_detection_level": api.get_detection_level,
    "get_graph_var_float": api.get_graph_var_float,
    "get_graph_var_int": api.get_graph_var_int,
    "get_graph_var_bool": api.get_graph_var_bool,
    "get_global_value": api.get_global_value,
    "get_faction_rank": api.get_faction_rank,
    "is_quest_stage_done": api.is_quest_stage_done,
    "has_line_of_sight": actor_ai.has_line_of_sight,
    "is_hostile_to_actor": actor_ai.is_hostile_to_actor,
    "get_relationship_rank": actor_ai.get_relationship_rank,
    "get_faction_reaction": actor_ai.get_faction_reaction,
    "get_distance": actor_ai.get_distance,
    "get_heading_angle": actor_ai.get_heading_angle,
    "has_magic_effect_with_keyword": actor_ai.has_magic_effect_with_keyword,
    "form_list_has_form": actor_ai.form_list_has_form,
}


class _ReplayBackend:
    """Backend shim answering exactly one call with a precomputed raw value."""

    def __init__(self, raw: Any) -> None:
        self._raw = raw

    def __getattr__(self, name: str) -> Callable[..., Any]:
        return lambda *_a, **_k: self._raw


def _convert(op: str, args: tuple[Any, ...], kwargs: dict[str, Any], raw: Any) -> Any:
    """Run the public function against a replay backend so conversion stays identical."""
    real = _backend.get_backend()
    _backend.set_backend(_ReplayBackend(raw))
    try:
        return SUPPORTED_OPS[op](*args, **kwargs)
    finally:
        _backend.set_backend(real)


def _native_args(op: str, args: tuple[Any, ...], kwargs: dict[str, Any]) -> tuple[Any, ...]:
    """Normalise call arguments into the positional tuple the native op expects."""
    import inspect

    sig = inspect.signature(SUPPORTED_OPS[op])
    bound = sig.bind(*args, **kwargs)
    bound.apply_defaults()
    return tuple(bound.arguments.values())


@dataclass(slots=True)
class BatchResult[T]:
    """Placeholder filled when the batch runs. Read ``.value`` after :meth:`Batch.run`."""

    op: str
    args: tuple[Any, ...]
    kwargs: dict[str, Any] = field(default_factory=dict)
    done: bool = False
    _value: Any = None

    @property
    def value(self) -> T:
        if not self.done:
            raise RuntimeError(f"Batch not executed yet (op '{self.op}')")
        return self._value


class Batch:
    """Collect reads, then execute them in a single game-thread task."""

    def __init__(self) -> None:
        self._items: list[BatchResult[Any]] = []
        self._ran = False

    def add(self, op: str, *args: Any, **kwargs: Any) -> BatchResult[Any]:
        if op not in SUPPORTED_OPS:
            raise ValueError(
                f"Unsupported batch read op '{op}'. Supported: {sorted(SUPPORTED_OPS)}"
            )
        if self._ran:
            raise RuntimeError("Batch already executed; create a new Batch")
        item: BatchResult[Any] = BatchResult(op=op, args=args, kwargs=kwargs)
        self._items.append(item)
        return item

    def __getattr__(self, op: str) -> Callable[..., BatchResult[Any]]:
        if op in SUPPORTED_OPS:
            return lambda *a, **k: self.add(op, *a, **k)
        raise AttributeError(op)

    def __len__(self) -> int:
        return len(self._items)

    def run(self) -> list[Any]:
        if self._ran:
            return [i.value for i in self._items]
        self._ran = True
        if not self._items:
            return []
        wire = [(i.op, *_native_args(i.op, i.args, i.kwargs)) for i in self._items]
        raws = list(_backend.get_backend().run_read_batch(wire))
        for item, raw in zip(self._items, raws, strict=True):
            item._value = _convert(item.op, item.args, item.kwargs, raw)
            item.done = True
        return [i._value for i in self._items]

    def __enter__(self) -> Batch:
        return self

    def __exit__(self, exc_type: Any, *_: Any) -> None:
        if exc_type is None:
            self.run()


def read_many(ops: Iterable[Sequence[Any]]) -> list[Any]:
    """Functional form: ``read_many([("get_actor", 0x14), ("get_distance", ref)])``."""
    b = Batch()
    for op in ops:
        b.add(op[0], *op[1:])
    return b.run()
