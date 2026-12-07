"""User module settings from the Control Center: enable/disable overrides and categories.

Stored next to the scripts folder in ``module_settings.json`` (the manifest stays untouched,
so updating a module never resets the user's choice)::

    {
      "version": 1,
      "categories": ["Gameplay", "Tests & debug"],
      "modules": {"arena_trial": {"enabled": true, "category": "Gameplay"}}
    }

A manifest may suggest a ``"category"``; the user's assignment wins. Unknown categories named
by manifests are added to the list automatically.
"""

from __future__ import annotations

import dataclasses
import json
from pathlib import Path
from typing import Any

from spf._backend import get_backend
from spf.types import ModuleManifest

DEFAULT_CATEGORIES = ("Геймплей", "Тесты и отладка")
UNCATEGORIZED = ""
_MAX_NAME = 48


class ModuleSettings:
    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self.categories: list[str] = []
        self.modules: dict[str, dict[str, Any]] = {}
        self.load()

    # -- persistence -------------------------------------------------------------------
    def load(self) -> None:
        data: dict[str, Any] = {}
        if self.path.is_file():
            try:
                raw = json.loads(self.path.read_text(encoding="utf-8"))
                data = raw if isinstance(raw, dict) else {}
            except (OSError, ValueError) as exc:
                get_backend().log_warn(
                    f"[Modules] {self.path.name} unreadable ({exc}); using defaults"
                )
        cats = data.get("categories")
        self.categories = (
            [str(c) for c in cats if isinstance(c, str) and c.strip()]
            if isinstance(cats, list)
            else list(DEFAULT_CATEGORIES)
        )
        mods = data.get("modules")
        self.modules = (
            {str(k): dict(v) for k, v in mods.items() if isinstance(v, dict)}
            if isinstance(mods, dict)
            else {}
        )
        if not self.path.is_file():
            self.save()

    def save(self) -> None:
        payload = {"version": 1, "categories": self.categories, "modules": self.modules}
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            tmp = self.path.with_suffix(".json.tmp")
            tmp.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
            tmp.replace(self.path)
        except OSError as exc:
            get_backend().log_warn(f"[Modules] cannot write {self.path}: {exc}")

    # -- queries -----------------------------------------------------------------------
    def apply(self, manifest: ModuleManifest) -> ModuleManifest:
        """Manifest with the user's enabled override applied; registers manifest categories."""
        if manifest.category and manifest.category not in self.categories:
            self.categories.append(manifest.category)
            self.save()
        entry = self.modules.get(manifest.id, {})
        if "enabled" in entry:
            return dataclasses.replace(manifest, enabled=bool(entry["enabled"]))
        return manifest

    def category_of(self, manifest: ModuleManifest) -> str:
        cat = self.modules.get(manifest.id, {}).get("category")
        if isinstance(cat, str):
            return cat if cat in self.categories else UNCATEGORIZED
        return manifest.category if manifest.category in self.categories else UNCATEGORIZED

    def is_overridden(self, mod_id: str) -> bool:
        return "enabled" in self.modules.get(mod_id, {})

    # -- edits -------------------------------------------------------------------------
    def set_enabled(self, mod_id: str, enabled: bool) -> None:
        self.modules.setdefault(mod_id, {})["enabled"] = bool(enabled)
        self.save()

    def set_category(self, mod_id: str, category: str) -> None:
        category = category.strip()
        if category and category not in self.categories:
            return
        self.modules.setdefault(mod_id, {})["category"] = category
        self.save()

    def add_category(self, name: str) -> bool:
        name = name.strip()[:_MAX_NAME]
        if not name or name in self.categories:
            return False
        self.categories.append(name)
        self.save()
        return True

    def rename_category(self, old: str, new: str) -> bool:
        new = new.strip()[:_MAX_NAME]
        if old not in self.categories or not new or new in self.categories:
            return False
        self.categories[self.categories.index(old)] = new
        for entry in self.modules.values():
            if entry.get("category") == old:
                entry["category"] = new
        self.save()
        return True

    def remove_category(self, name: str) -> bool:
        if name not in self.categories:
            return False
        self.categories.remove(name)
        for entry in self.modules.values():
            if entry.get("category") == name:
                entry["category"] = UNCATEGORIZED
        self.save()
        return True

    def move_category(self, name: str, delta: int) -> bool:
        if name not in self.categories:
            return False
        i = self.categories.index(name)
        j = max(0, min(len(self.categories) - 1, i + delta))
        if i == j:
            return False
        self.categories.insert(j, self.categories.pop(i))
        self.save()
        return True
