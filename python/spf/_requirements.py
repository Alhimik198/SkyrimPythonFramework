"""Mods a script uses but does not name in ``uses_mods``: read from its code when it loads.

Only what can be told for certain is reported: script classes of known Papyrus extenders, the
functions of `spf.extenders`, and plugin files when the manifest names no mod at all. Animations,
sounds and classes made up at run time are not seen.
"""

from __future__ import annotations

import ast
import re
from collections.abc import Iterator
from pathlib import Path

from spf.extenders import NEEDS
from spf.papyrus import KNOWN_EXTENSIONS
from spf.types import ModuleManifest

_ALWAYS_THERE = ("SKSE64", "SPF")  # SPF does not start without them
_COMMON = {name for own in _ALWAYS_THERE for name in KNOWN_EXTENSIONS[own]}
_CLASSES = {
    name.lower(): mod
    for mod, names in KNOWN_EXTENSIONS.items()
    for name in names
    if name not in _COMMON
}
_ALSO_CALLED = {
    "powerofthree's Papyrus Extender": ("papyrusextender",),
    "powerofthree's Tweaks": ("po3tweaks",),
}
_PLUGIN = re.compile(r"[^\\/:*?\"<>|\n]+\.es[pml]", re.IGNORECASE)
_OF_THE_GAME = {"skyrim", "update", "dawnguard", "hearthfires", "dragonborn"}


def _plain(name: str) -> str:
    return "".join(ch for ch in name.lower() if ch.isalnum())


def _names_of(mod: str) -> tuple[str, ...]:
    return (*map(_plain, mod.split(" / ")), *_ALSO_CALLED.get(mod, ()))


def _used_in(tree: ast.AST) -> Iterator[tuple[str, str]]:
    """(mod, what tells of it); for a plugin file the mod is empty."""
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str):
            text = node.value
            if mod := _CLASSES.get(text.lower()):
                yield mod, text
            elif _PLUGIN.fullmatch(text) and text[:-4].lower() not in _OF_THE_GAME:
                yield "", text
        elif isinstance(node, ast.Attribute) and node.attr in NEEDS:
            base = node.value
            if getattr(base, "attr", getattr(base, "id", "")) in ("spf", "extenders"):
                yield NEEDS[node.attr], f"spf.{node.attr}"
        elif isinstance(node, ast.ImportFrom) and node.module in ("spf", "spf.extenders"):
            for alias in node.names:
                if alias.name in NEEDS:
                    yield NEEDS[alias.name], f"spf.{alias.name}"


def unlisted_mods(folder: Path, manifest: ModuleManifest) -> dict[str, list[str]]:
    """Mods the code in ``folder`` uses and ``uses_mods`` lacks, each with what tells of it.

    Under the empty name: plugin files, when the manifest names no mod.
    """
    listed = [_plain(mod.name) for mod in manifest.uses_mods]
    found: dict[str, list[str]] = {}
    for path in sorted(folder.rglob("*.py")):
        try:
            tree = ast.parse(path.read_bytes())
        except (OSError, SyntaxError, ValueError):
            continue
        for mod, sign in _used_in(tree):
            known = any(name in own for name in _names_of(mod) for own in listed) if mod else listed
            if not known and sign not in found.setdefault(mod, []):
                found[mod].append(sign)
    return {mod: signs for mod, signs in found.items() if signs}


def warnings(folder: Path, manifest: ModuleManifest) -> list[str]:
    """One line for each mod to add to the manifest."""
    return [
        f"uses {mod or 'a mod of another author'} ({', '.join(signs[:4])}), "
        "but uses_mods in spf_module.json does not name it"
        for mod, signs in unlisted_mods(folder, manifest).items()
    ]
