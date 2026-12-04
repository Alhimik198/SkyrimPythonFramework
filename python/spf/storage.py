"""Save-bound (SKSE cosave) and global JSON persistence with schema migrations."""

from __future__ import annotations

import json
from collections.abc import Callable
from typing import Any, Literal

from spf._backend import get_backend, get_current_owner

ScopeKind = Literal["save", "global"]
MigrationFn = Callable[["ScopedStorage"], None]


class ScopedStorage:
    """Namespaced JSON storage backed by C++ StorageEngine (`save:<id>` or `global:<id>`)."""

    SCHEMA_KEY = "__schema_version__"

    def __init__(self, module_id: str, kind: ScopeKind = "save") -> None:
        clean_id = module_id.strip() or "default"
        if kind not in ("save", "global"):
            raise ValueError(f"Unsupported storage scope kind: {kind!r}")
        self.module_id = clean_id
        self.kind: ScopeKind = kind
        self.scope = f"{kind}:{clean_id}"

    def get(self, key: str, default: Any = None) -> Any:
        raw = get_backend().storage_get_json(self.scope, key)
        if raw is None:
            return default
        try:
            return json.loads(raw)
        except json.JSONDecodeError:
            return default

    def set(self, key: str, value: Any) -> bool:
        encoded = json.dumps(value, ensure_ascii=False)
        return bool(get_backend().storage_set_json(self.scope, key, encoded))

    def delete(self, key: str) -> bool:
        return bool(get_backend().storage_delete(self.scope, key))

    def keys(self) -> list[str]:
        return list(get_backend().storage_list_keys(self.scope))

    def save_global(self) -> bool:
        return bool(get_backend().storage_save_global())

    def get_schema_version(self) -> int:
        val = self.get(self.SCHEMA_KEY, 0)
        return int(val) if isinstance(val, (int, float)) else 0

    def migrate(
        self,
        target_version: int,
        migrations: dict[int, MigrationFn] | None = None,
    ) -> int:
        """Apply sequential step migrations up to `target_version` and persist version."""
        current = self.get_schema_version()
        if current >= target_version:
            return current

        steps = migrations or {}
        for ver in range(current + 1, target_version + 1):
            step_fn = steps.get(ver)
            if step_fn is not None:
                step_fn(self)
            self.set(self.SCHEMA_KEY, ver)
        return target_version


def get_save_storage(module_id: str | None = None) -> ScopedStorage:
    """Return save-slot storage (`save:<module_id>`) persisted via SKSE cosave."""
    resolved = module_id if module_id is not None else (get_current_owner() or "default")
    return ScopedStorage(resolved, kind="save")


def get_global_storage(module_id: str | None = None) -> ScopedStorage:
    """Return cross-save persistent storage (`global:<module_id>`) backed by global.json."""
    resolved = module_id if module_id is not None else (get_current_owner() or "default")
    return ScopedStorage(resolved, kind="global")
