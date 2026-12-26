"""Reloading the library itself (``lib/spf``) in a running game, for work on the framework.

The native host keeps the first ``spf.runtime_loop`` module object and calls its ``tick``. After
a reload that attribute points to the ``tick`` of the new library.
"""

from __future__ import annotations

import contextlib
import importlib
import sys
import traceback
from pathlib import Path
from types import ModuleType
from typing import Any

from spf._backend import get_backend

_HOST = "spf.runtime_loop"

_host: ModuleType | None = None  # the module object that the native side holds
_boot: tuple[str, str] = ("", "")
_folder: Path | None = None
_loaded: tuple[Any, ...] = ()
_seen: tuple[Any, ...] = ()


def _stamp(folder: Path) -> tuple[Any, ...]:
    files = [(p.name, p.stat()) for p in folder.glob("*.py")]
    return tuple(sorted((name, st.st_mtime_ns, st.st_size) for name, st in files))


def _find_folder() -> Path:
    """Where the library really lies: Mod Organizer 2 shows no files that were added later."""
    init = Path(__file__).with_name("__init__.py")
    resolve = getattr(get_backend(), "resolve_real_path", None)
    return Path(str(resolve(str(init)))).parent if callable(resolve) else init.parent


def remember(scripts_dir: str, settings_dir: str) -> None:
    """Called at every start of the runtime."""
    global _host, _boot, _folder, _loaded, _seen
    _boot = (scripts_dir, settings_dir)
    if _host is None:
        _host = sys.modules[_HOST]
    if _folder is None:
        _folder = _find_folder()
        _loaded = _seen = _stamp(_folder)


def library_folder() -> Path | None:
    return _folder


def library_changed() -> bool:
    """True once the files differ from the loaded ones and nobody writes them any more."""
    global _seen, _loaded
    if _folder is None:
        return False
    try:
        now = _stamp(_folder)
    except OSError:
        return False
    settled, _seen = now == _seen, now
    if not settled or now == _loaded:
        return False
    _loaded = now  # tried once, whatever comes out of it
    for path in _folder.glob("*.py"):
        try:
            compile(path.read_text(encoding="utf-8"), str(path), "exec")
        except (SyntaxError, ValueError, OSError) as exc:
            _report(f"Library not reloaded: {path.name}: {exc}")
            return False
    return True


def _report(text: str) -> None:
    get_backend().log_error(text)
    get_backend().report_diagnostic("error", "Library", text)


def _drop() -> dict[str, ModuleType]:
    names = [n for n in sys.modules if n == "spf" or n.startswith("spf.")]
    return {name: sys.modules.pop(name) for name in names}


def reload_library() -> Any:
    """Restart the runtime on the new files, or on the old library when the new one fails.

    Returns the ``spf.runtime_loop`` that runs now. All script modules start anew.
    """
    assert _host is not None and _folder is not None
    backend = get_backend()
    running = sys.modules[_HOST]
    running.shutdown()
    old = _drop()
    root = str(_folder.parent)
    if root not in sys.path:
        sys.path.insert(0, root)
    importlib.invalidate_caches()
    try:
        importlib.import_module("spf._backend").set_backend(backend)
        fresh = importlib.import_module(_HOST)
        importlib.import_module("spf._self_reload")._host = _host
        fresh.bootstrap(*_boot)
    except Exception:  # noqa: BLE001
        why = traceback.format_exc()
        # It may have come far: loaded scripts, taken hotkeys, put its guard before `import`.
        for name, end in ((_HOST, "shutdown"), ("spf.sandbox", "uninstall")):
            with contextlib.suppress(Exception):
                getattr(sys.modules[name], end)()
        _drop()
        sys.modules.update(old)
        _report(f"The new library failed to start, the old one runs on:\n{why}")
        running.bootstrap(*_boot)
        fresh = running
    else:
        backend.log_info(f"Library reloaded from {_folder}")
        backend.add_reload_count()
    _host.tick, _host.shutdown = fresh.tick, fresh.shutdown  # type: ignore[attr-defined]
    return fresh
