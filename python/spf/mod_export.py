"""A script of the Control Center saved as a mod of its own: an archive for any mod manager.

Nothing is written among the installed mods: the player installs the archive like any other mod.
Inside are ``PythonScripts/<script>`` and a short text under ``SKSE``. Mod Organizer 2 does not
know the folder ``PythonScripts``; next to ``SKSE`` it takes the archive without questions.
"""

from __future__ import annotations

import json
import os
import re
import zipfile
from pathlib import Path

from spf.types import ModuleManifest

_BAD_CHARS = re.compile(r'[<>:"/\\|?*\x00-\x1f]')
_DEVICE = re.compile(r"(con|prn|aux|nul|com\d|lpt\d)(\..*)?", re.IGNORECASE)
_ABOUT = "SKSE/Plugins/SkyrimPythonFramework/about"


class ExportError(Exception):
    """``code`` is what the Control Center words for the player."""

    def __init__(self, code: str, detail: str = "") -> None:
        super().__init__(f"{code}: {detail}" if detail else code)
        self.code, self.detail = code, detail


def is_good_name(name: str) -> bool:
    return bool(
        name
        and len(name) <= 100
        and not name.startswith(".")
        and not name.endswith((".", " "))
        and not _BAD_CHARS.search(name)
        and not _DEVICE.fullmatch(name)
    )


def _about(manifest: ModuleManifest, name: str) -> str:
    needs = ["The Elder Python Scrolls"]
    needs += [mod.name for mod in manifest.uses_mods if mod.required]
    needs += [f"the script {dep}" for dep in manifest.dependencies]
    lines = [f"{name} {manifest.version}", manifest.description, "", "Requires:"]
    lines += [f"- {need}" for need in needs]
    if maybe := [mod.name for mod in manifest.uses_mods if not mod.required]:
        lines += ["", "Uses if installed:", *(f"- {mod}" for mod in maybe)]
    return "\r\n".join(lines) + "\r\n"


def _files(source: Path) -> list[Path]:
    """Without caches and hidden files of editors and tools."""
    found = []
    for path in sorted(source.rglob("*")):
        parts = path.relative_to(source).parts
        hidden = any(part.startswith(".") or part == "__pycache__" for part in parts)
        if path.is_file() and not hidden and path.suffix.lower() != ".pyc":
            found.append(path)
    return found


def _free_place(folder: Path, name: str) -> Path:
    """An archive made before is never written over."""
    place, number = folder / f"{name}.zip", 2
    while place.exists():
        place, number = folder / f"{name} ({number}).zip", number + 1
    return place


def _with_category(path: Path, category: str) -> str:
    """The text of the manifest ``path`` with another category; ``""`` is none."""
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    data.pop("category", None)
    if category:
        data["category"] = category
    return json.dumps(data, ensure_ascii=False, indent=2) + "\n"


def save_as_mod(
    source: Path, manifest: ModuleManifest, folder: Path, name: str, category: str | None = None
) -> Path:
    """Pack the script folder ``source`` into ``<folder>/<name>.zip``; returns the archive.

    ``category`` replaces the one of the manifest, in the archive only; ``None`` keeps it.
    """
    name = name.strip()
    if not is_good_name(name):
        raise ExportError("bad_name", name)
    draft = folder / f"{name}.zip.part"
    try:
        folder.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(draft, "w", zipfile.ZIP_DEFLATED, strict_timestamps=False) as archive:
            for path in _files(source):
                inside = path.relative_to(source).as_posix()
                place_in = f"PythonScripts/{source.name}/{inside}"
                if inside == "spf_module.json" and category not in (None, manifest.category):
                    archive.writestr(place_in, _with_category(path, category or ""))
                else:
                    archive.write(path, place_in)
            archive.writestr(f"{_ABOUT}/{source.name}.txt", _about(manifest, name))
        place = _free_place(folder, name)
        os.replace(draft, place)
    except OSError as exc:
        draft.unlink(missing_ok=True)
        raise ExportError("failed", str(exc)) from exc
    return place
