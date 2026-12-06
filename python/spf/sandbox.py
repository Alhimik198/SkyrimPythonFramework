"""Import guard enforcing a module's ``trust_level`` (``spf_module.json``).

Trust levels
------------
``trusted``     no restrictions (native code, processes, registry...).
``standard``    default. Blocks modules that can crash the game process or escape it:
                ``ctypes``, ``_ctypes``, ``cffi``, ``subprocess``, ``_posixsubprocess``,
                ``multiprocessing``, ``_winapi``, ``winreg``, ``msvcrt``, ``mmap``,
                ``_thread``/``threading`` (scripts must use spf timers/tasks instead),
                ``signal``, ``faulthandler``, ``importlib``, ``pip``.
``restricted``  ``standard`` + network and bulk filesystem modules
                (``socket``, ``ssl``, ``urllib``, ``http``, ``ftplib``, ``smtplib``, ``shutil``,
                ``tempfile``, ``zipfile``, ``tarfile``).

``[Security] default_trust_level`` in the INI applies to manifests with an unknown value;
setting it to ``trusted`` disables the guard globally.

This is a **guard rail against accidents and careless scripts, not a security boundary**:
CPython cannot be sandboxed in-process, and a deliberately malicious script can bypass it.
Only install scripts from authors you trust. Imports are attributed to a module by the
caller's file location inside ``scripts/<module>/``, so helper files of a module inherit its
trust level, while imports made internally by the standard library are not affected.
"""

from __future__ import annotations

import builtins
import os
import sys
from pathlib import Path
from typing import Any

from spf._backend import get_backend

__all__ = [
    "BLOCKED",
    "MODULE_ID_ATTR",
    "TRUST_LEVELS",
    "effective_trust",
    "install",
    "is_allowed",
    "register_module",
    "uninstall",
]

MODULE_ID_ATTR = "__spf_module_id__"
TRUST_LEVELS = ("trusted", "standard", "restricted")

_STANDARD_BLOCK = frozenset(
    {
        "ctypes", "_ctypes", "cffi", "subprocess", "_posixsubprocess", "multiprocessing",
        "_multiprocessing", "_winapi", "winreg", "msvcrt", "mmap", "_thread", "threading",
        "signal", "faulthandler", "importlib", "pip",
    }
)  # fmt: skip
_RESTRICTED_BLOCK = _STANDARD_BLOCK | frozenset(
    {
        "socket", "_socket", "ssl", "_ssl", "urllib", "http", "ftplib", "smtplib", "shutil",
        "tempfile", "zipfile", "tarfile",
    }
)  # fmt: skip
BLOCKED: dict[str, frozenset[str]] = {
    "trusted": frozenset(),
    "standard": _STANDARD_BLOCK,
    "restricted": _RESTRICTED_BLOCK,
}

_module_trust: dict[str, str] = {}
_module_dirs: dict[str, str] = {}  # normalised dir prefix -> module id
_original_import: Any = None


def _default_trust() -> str:
    try:
        value = str(get_backend().get_config().get("default_trust_level", "standard")).lower()
    except Exception:  # noqa: BLE001
        value = "standard"
    return value if value in TRUST_LEVELS else "standard"


def _trusted_ids() -> set[str]:
    try:
        raw = str(get_backend().get_config().get("trusted_modules", ""))
    except Exception:  # noqa: BLE001
        raw = ""
    return {part.strip().lower() for part in raw.split(",") if part.strip()}


def effective_trust(manifest_level: str | None, mod_id: str | None = None) -> str:
    """Trust a module actually gets. A manifest may *lower* its level freely, but may only
    claim ``trusted`` when its id is listed in ``[Security] trusted_modules`` (or the global
    default is ``trusted``): a script cannot grant itself native access."""
    default = _default_trust()
    if default == "trusted":
        return "trusted"
    level = (manifest_level or "").strip().lower()
    if level not in TRUST_LEVELS:
        return default
    if level == "trusted" and (mod_id or "").lower() not in _trusted_ids():
        return default
    return level


def register_module(
    mod_id: str, manifest_level: str | None, module_dir: str | Path | None = None
) -> str:
    level = effective_trust(manifest_level, mod_id)
    _module_trust[mod_id] = level
    if module_dir is not None:
        # Register both the given and the resolved path (MO2/USVFS may differ).
        for raw in (str(module_dir), str(Path(module_dir).resolve())):
            key = raw.lower().replace("/", "\\").rstrip("\\") + "\\"
            _module_dirs[key] = mod_id
    return level


def is_allowed(mod_id: str | None, import_name: str) -> bool:
    if not mod_id:
        return True
    level = _module_trust.get(mod_id, "standard")
    root = import_name.split(".", 1)[0]
    return root not in BLOCKED.get(level, _STANDARD_BLOCK)


def _module_for_globals(g: dict[str, Any] | None) -> str | None:
    if not g:
        return None
    mod_id = g.get(MODULE_ID_ATTR)
    if mod_id:
        return str(mod_id)
    file = g.get("__file__")
    if not file or not _module_dirs:
        return None
    path = str(file).lower().replace("/", "\\")
    for prefix, owner in _module_dirs.items():
        if path.startswith(prefix):
            return owner
    return None


def _guarded_import(
    name: str, globals: Any = None, locals: Any = None, fromlist: Any = (), level: int = 0
):  # noqa: A002
    if level == 0 and name:
        mod_id = _module_for_globals(globals) if isinstance(globals, dict) else None
        if mod_id is None:
            # __import__("x", {}) must not hide the real caller: attribute by the calling frame.
            mod_id = _module_for_globals(sys._getframe(1).f_globals)
        if mod_id and not is_allowed(mod_id, name):
            trust = _module_trust.get(mod_id, "standard")
            raise ImportError(
                f"SPF sandbox: module '{mod_id}' (trust_level={trust}) may not import '{name}'. "
                f'If intended, set "trust_level": "trusted" in its spf_module.json AND add '
                f"'{mod_id}' to [Security] trusted_modules in SkyrimPythonFramework.ini."
            )
    return _original_import(name, globals, locals, fromlist, level)


_OS_PROCESS_FUNCS = (
    "system", "popen", "startfile", "spawnl", "spawnle", "spawnv", "spawnve",
    "execl", "execle", "execlp", "execv", "execve", "execvp", "execvpe", "posix_spawn",
    "kill",
)  # fmt: skip
_os_originals: dict[str, Any] = {}


def _wrap_os(name: str, fn: Any) -> Any:
    def guarded(*args: Any, **kwargs: Any) -> Any:
        mod_id = _module_for_globals(sys._getframe(1).f_globals)
        if mod_id and _module_trust.get(mod_id, "standard") != "trusted":
            raise PermissionError(
                f"SPF sandbox: module '{mod_id}' may not call os.{name} "
                f"(trust_level={_module_trust.get(mod_id, 'standard')})."
            )
        return fn(*args, **kwargs)

    guarded.__name__ = name
    guarded.__wrapped__ = fn  # type: ignore[attr-defined]
    return guarded


def install() -> None:
    global _original_import
    if _original_import is None:
        _original_import = builtins.__import__
        builtins.__import__ = _guarded_import
    if not _os_originals:
        for name in _OS_PROCESS_FUNCS:
            fn = getattr(os, name, None)
            if callable(fn):
                _os_originals[name] = fn
                setattr(os, name, _wrap_os(name, fn))


def uninstall() -> None:
    global _original_import
    if _original_import is not None:
        builtins.__import__ = _original_import
        _original_import = None
    for name, fn in _os_originals.items():
        setattr(os, name, fn)
    _os_originals.clear()
