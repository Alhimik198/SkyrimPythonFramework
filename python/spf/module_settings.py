"""User module settings from the Control Center: enable/disable overrides and categories.

Stored next to the scripts folder in ``module_settings.json`` (the manifest stays untouched,
so updating a module never resets the user's choice)::

    {
      "version": 1,
      "categories": ["Gameplay", "Tests & debug"],
      "modules": {"arena_trial": {"enabled": true, "category": "Gameplay"}},
      "renamed": {"Immersion": "Living world", "Old": ""}
    }

A manifest may suggest a ``"category"``; the user's assignment wins. Unknown categories named
by manifests are added to the list automatically. ``"renamed"`` leads from the name a manifest
gives to the user's name for that category, or to ``""`` when the user removed it.
"""

from __future__ import annotations

import dataclasses
import json
from pathlib import Path
from typing import Any

from spf._backend import get_backend
from spf.types import ModuleManifest

DEFAULT_CATEGORIES = ("Gameplay", "Tests & Debug")
# Pre-release builds shipped Russian default names; rename them once on load.
_LEGACY_NAMES = {"Геймплей": "Gameplay", "Тесты и отладка": "Tests & Debug"}
UNCATEGORIZED = ""
_MAX_NAME = 48


class ModuleSettings:
    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self.categories: list[str] = []
        self.modules: dict[str, dict[str, Any]] = {}
        self.renamed: dict[str, str] = {}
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
        renamed = data.get("renamed")
        self.renamed = (
            {str(k): v for k, v in renamed.items() if isinstance(v, str)}
            if isinstance(renamed, dict)
            else {}
        )
        migrated = False
        for old, new in _LEGACY_NAMES.items():
            # A file with "renamed" is newer: there the user chose the Russian name.
            if old in self.categories and not isinstance(renamed, dict):
                migrated = True
                if new in self.categories:
                    self.categories.remove(old)
                else:
                    self.categories[self.categories.index(old)] = new
                for entry in self.modules.values():
                    if entry.get("category") == old:
                        entry["category"] = new
        if migrated or not self.path.is_file():
            self.save()

    def save(self) -> None:
        payload = {
            "version": 1,
            "categories": self.categories,
            "modules": self.modules,
            "renamed": self.renamed,
        }
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            tmp = self.path.with_suffix(".json.tmp")
            tmp.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
            tmp.replace(self.path)
        except OSError as exc:
            get_backend().log_warn(f"[Modules] cannot write {self.path}: {exc}")

    # -- queries -----------------------------------------------------------------------
    def _suggested(self, manifest: ModuleManifest) -> str:
        """The category the manifest asks for, under the name the user gave it."""
        name = _LEGACY_NAMES.get(manifest.category, manifest.category)
        return self.renamed.get(name, name)

    def apply(self, manifest: ModuleManifest) -> ModuleManifest:
        """Manifest with the user's enabled override applied; registers manifest categories."""
        suggested = self._suggested(manifest)
        if suggested and suggested not in self.categories:
            self.categories.append(suggested)
            self.save()
        entry = self.modules.get(manifest.id, {})
        if "enabled" in entry:
            return dataclasses.replace(manifest, enabled=bool(entry["enabled"]))
        return manifest

    def category_of(self, manifest: ModuleManifest) -> str:
        cat = self.modules.get(manifest.id, {}).get("category")
        if isinstance(cat, str):
            return cat if cat in self.categories else UNCATEGORIZED
        suggested = self._suggested(manifest)
        return suggested if suggested in self.categories else UNCATEGORIZED

    def is_overridden(self, mod_id: str) -> bool:
        return "enabled" in self.modules.get(mod_id, {})

    def hotkey_override(self, mod_id: str, orig: str) -> str | None:
        hk = self.modules.get(mod_id, {}).get("hotkeys")
        if isinstance(hk, dict):
            val = hk.get(orig)
            return val if isinstance(val, str) else None
        return None

    # -- edits -------------------------------------------------------------------------
    def forget(self, mod_id: str) -> None:
        """Drop every override of a deleted module."""
        if self.modules.pop(mod_id, None) is not None:
            self.save()

    def set_enabled(self, mod_id: str, enabled: bool) -> None:
        self.modules.setdefault(mod_id, {})["enabled"] = bool(enabled)
        self.save()

    def set_category(self, mod_id: str, category: str) -> None:
        category = category.strip()
        if category and category not in self.categories:
            return
        self.modules.setdefault(mod_id, {})["category"] = category
        self.save()

    def set_hotkey(self, mod_id: str, orig: str, new: str | None) -> None:
        """Remap a module hotkey (``combo_key`` strings); ``None`` or ``orig`` resets it."""
        entry = self.modules.setdefault(mod_id, {})
        hk = entry.get("hotkeys")
        hk = dict(hk) if isinstance(hk, dict) else {}
        if new is None or new == orig:
            hk.pop(orig, None)
        else:
            hk[orig] = new
        if hk:
            entry["hotkeys"] = hk
        else:
            entry.pop("hotkeys", None)
        self.save()

    def add_category(self, name: str) -> bool:
        name = name.strip()[:_MAX_NAME]
        if not name or name in self.categories:
            return False
        self.categories.append(name)
        self._wanted_again(name)
        self.save()
        return True

    def _lead(self, old: str, new: str) -> None:
        """Manifests that led to ``old`` lead to ``new`` from now on."""
        for name, now in list(self.renamed.items()):
            if now == old:
                self.renamed[name] = new
        # A name given away earlier keeps leading there, also when a new category took it.
        self.renamed.setdefault(old, new)
        if self.renamed.get(new) == new:
            del self.renamed[new]

    def _wanted_again(self, name: str) -> None:
        if self.renamed.get(name) == UNCATEGORIZED:
            del self.renamed[name]

    def rename_category(self, old: str, new: str) -> bool:
        new = new.strip()[:_MAX_NAME]
        if old not in self.categories or not new or new in self.categories:
            return False
        self.categories[self.categories.index(old)] = new
        self._wanted_again(new)
        self._lead(old, new)
        for entry in self.modules.values():
            if entry.get("category") == old:
                entry["category"] = new
        self.save()
        return True

    def remove_category(self, name: str) -> bool:
        if name not in self.categories:
            return False
        self.categories.remove(name)
        self._lead(name, UNCATEGORIZED)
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


def combo_key(vk: int, shift: bool, ctrl: bool, alt: bool) -> str:
    """Stable text form of a hotkey combo used in ``module_settings.json``: ``"118:SCA"``."""
    mods = ("S" if shift else "") + ("C" if ctrl else "") + ("A" if alt else "")
    return f"{int(vk)}:{mods}"


def parse_combo_key(text: str) -> tuple[int, bool, bool, bool] | None:
    vk_s, _, mods = str(text).partition(":")
    try:
        vk = int(vk_s)
    except ValueError:
        return None
    if not 0 < vk < 256:
        return None
    return vk, "S" in mods, "C" in mods, "A" in mods


# The settings of the running HotReloadManager; ``on_hotkey`` consults it for user remaps.
active_settings: ModuleSettings | None = None
