"""Translations of scripts: names, descriptions, settings and their own messages.

A script is written in English. Next to it, `lang/<code>.json` maps its English texts to another
language, as the files of the Control Center do::

    {"Hands Off": "Руки прочь", "Fine, at least (gold)": "Наименьший штраф, золотых"}

The Control Center looks up everything it shows of the script there. What the script itself says
goes through `spf.tr("...")`. What is not translated stays English.
"""

from __future__ import annotations

import contextlib
import json
from pathlib import Path
from typing import TYPE_CHECKING, Any

from spf._backend import get_backend, get_current_owner

if TYPE_CHECKING:
    from spf.hot_reload import ModuleManager

_texts: dict[str, dict[str, str]] = {}
_seen: tuple[Any, ...] | None = None


def language() -> str:
    """Code of the language of the Control Center: "en", "ru"..."""
    return str(get_backend().control_center_state()[2] or "en")


def tr(text: str, owner: str | None = None) -> str:
    """The text in the player's language, from `lang/<code>.json` of the calling script."""
    found = _texts.get(owner or get_current_owner() or "", {})
    return found.get(text) or text


def _file(manager: ModuleManager, mod_id: str, folder: Path, code: str) -> Path:
    path = folder / "lang" / f"{code}.json"
    if path.is_file():
        return path
    # Mod Organizer 2 does not show files that were added while the game runs
    return manager._real_parent(mod_id, folder) / folder.name / "lang" / path.name


def refresh(manager: ModuleManager | None) -> None:
    """Read what has changed and hand it to the Control Center. Called about once a second."""
    global _seen
    code = language()
    files: dict[str, Path] = {}
    stamps: list[Any] = [code]
    if manager is not None and code != "en":
        for mod_id, state in manager.modules.items():
            path = _file(manager, mod_id, state.module_dir, code)
            with contextlib.suppress(OSError):
                stamps.append((mod_id, path.stat().st_mtime_ns))
                files[mod_id] = path
    if tuple(stamps) == _seen:
        return
    _seen = tuple(stamps)
    _texts.clear()
    for mod_id, path in files.items():
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
            _texts[mod_id] = {str(k): str(v) for k, v in data.items() if v}
        except (OSError, ValueError, AttributeError) as exc:
            get_backend().log_warn(f"[Modules] translation of '{mod_id}' is unreadable: {exc}")
    get_backend().publish_module_texts(json.dumps(_texts, ensure_ascii=False))


def forget() -> None:
    global _seen
    _seen = None
    _texts.clear()
