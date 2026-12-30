"""Module discovery and dependency-aware hot-reload manager with syntax pre-check."""

from __future__ import annotations

import contextlib
import hashlib
import importlib
import importlib.util
import sys
import time
import traceback
from dataclasses import dataclass
from pathlib import Path
from types import CodeType, ModuleType

from spf import (
    _requirements,
    _self_reload,
    events,
    guard,
    mod_export,
    module_log,
    module_settings,
    sandbox,
)
from spf._backend import get_backend, module_owner_context
from spf._owner import release_all
from spf.behaviors import behavior_manager
from spf.module_settings import ModuleSettings
from spf.tasks import task_runner
from spf.types import ModuleManifest
from spf.ui import ui_manager

_Stamp = tuple[tuple[str, int, int], ...]


@dataclass(slots=True)
class LoadedModuleState:
    manifest: ModuleManifest
    module_dir: Path
    entry_path: Path
    py_module_name: str
    py_module: ModuleType | None = None
    load_count: int = 0
    last_error: str | None = None
    quarantined: bool = False
    code: CodeType | None = None  # compiled entry of the running version (rollback source)


def _description(manifest: ModuleManifest) -> str:
    """The description with the mods the module uses: the Control Center shows it as is."""
    lines = [manifest.description] if manifest.description else []
    lines += [
        f"{'Requires' if mod.required else 'Uses if installed'}: {mod.name}"
        for mod in manifest.uses_mods
    ]
    return "\n".join(lines)


_OWN_WRITING = 10.0  # seconds in which the watchers may tell of it


class ModuleManager:
    """Discovers, topologically orders, and hot-reloads SPF script modules."""

    NAMESPACE_PREFIX = "spf_mods"

    def __init__(self, scripts_dir: Path, *, settings_dir: Path | None = None) -> None:
        self.scripts_dir = Path(scripts_dir)
        self.modules: dict[str, LoadedModuleState] = {}
        # Folders deleted from the Control Center this session: MO2's virtual file system may
        # still list them for a while, so discovery skips them.
        self.deleted: set[str] = set()
        self.exported: dict[str, tuple[str, str]] = {}  # module id -> how saving as a mod ended
        self._real_parents: dict[str, Path] = {}  # module id -> folder its real folder lies in
        self._outside: dict[Path, _Stamp] = {}  # module folders that scripts_dir does not list
        self._outside_changed: set[Path] = set()
        self._written: dict[str, tuple[bytes, float]] = {}  # folder -> what was loaded here, when
        settings_root = Path(settings_dir) if settings_dir else self.scripts_dir.parent
        self.settings = ModuleSettings(settings_root / "module_settings.json")
        module_settings.active_settings = self.settings

    def read_manifest(self, manifest_path: Path) -> ModuleManifest:
        """Manifest from disk with the user's Control Center overrides applied."""
        return self.settings.apply(ModuleManifest.from_file(manifest_path))

    def discover_manifests(self) -> list[tuple[Path, ModuleManifest]]:
        if not self.scripts_dir.is_dir():
            return []

        found: list[tuple[Path, ModuleManifest]] = []
        for manifest_path in sorted(self.scripts_dir.glob("*/spf_module.json")):
            if manifest_path.parent.name.lower() in self.deleted:
                continue
            try:
                manifest = self.read_manifest(manifest_path)
                found.append((manifest_path.parent, manifest))
            except Exception as exc:  # noqa: BLE001
                backend = get_backend()
                msg = f"Failed to parse module manifest '{manifest_path}': {exc}"
                backend.log_error(msg)
                backend.report_diagnostic("error", "ModuleLoader", msg)
        return found

    @staticmethod
    def topological_order(
        items: list[tuple[Path, ModuleManifest]],
    ) -> list[tuple[Path, ModuleManifest]]:
        by_id = {m.id: (d, m) for d, m in items}
        visited: dict[str, int] = {}  # 0/absent=unvisited, 1=visiting, 2=done
        ordered: list[tuple[Path, ModuleManifest]] = []

        def _visit(mod_id: str) -> None:
            state = visited.get(mod_id, 0)
            if state == 2 or state == 1:
                return
            visited[mod_id] = 1
            entry = by_id.get(mod_id)
            if entry is not None:
                for dep in entry[1].dependencies:
                    if dep in by_id:
                        _visit(dep)
                ordered.append(entry)
            visited[mod_id] = 2

        for _, manifest in items:
            _visit(manifest.id)
        return ordered

    def _collect_dependents(self, root_id: str) -> list[str]:
        reverse_deps: dict[str, list[str]] = {}
        for mod_id, state in self.modules.items():
            for dep in state.manifest.dependencies:
                reverse_deps.setdefault(dep, []).append(mod_id)

        affected: list[str] = [root_id]
        seen: set[str] = {root_id}
        queue: list[str] = [root_id]
        while queue:
            cur = queue.pop(0)
            for child in reverse_deps.get(cur, ()):
                if child not in seen:
                    seen.add(child)
                    affected.append(child)
                    queue.append(child)
        return self._in_order(affected)

    def _in_order(self, ids: list[str]) -> list[str]:
        """What others depend on comes first; unknown ones keep their place at the end."""
        known = [(s.module_dir, s.manifest) for i in ids if (s := self.modules.get(i))]
        order = [m.id for _, m in self.topological_order(known)]
        return order + [i for i in ids if i not in order]

    @staticmethod
    def precompile_entry(entry_path: Path) -> str | None:
        """Validate Python syntax BEFORE unloading the currently live module."""
        _, err = ModuleManager._compile_entry(entry_path)
        return err

    @staticmethod
    def _compile_entry(entry_path: Path) -> tuple[CodeType | None, str | None]:
        if not entry_path.is_file():
            return None, f"Entry file not found: {entry_path}"
        try:
            source = entry_path.read_text(encoding="utf-8")
            code = compile(source, str(entry_path), "exec")
            return code, None
        except SyntaxError as exc:
            return None, f"SyntaxError at {entry_path.name}:{exc.lineno}:{exc.offset}: {exc.msg}"
        except OSError as exc:
            return None, f"Read failure for {entry_path}: {exc}"

    def _record_disabled_state(self, mod_dir: Path, manifest: ModuleManifest) -> None:
        existing = self.modules.get(manifest.id)
        load_count = existing.load_count if existing is not None else 0
        self.modules[manifest.id] = LoadedModuleState(
            manifest=manifest,
            module_dir=mod_dir,
            entry_path=(mod_dir / manifest.entry).resolve(),
            py_module_name=f"{self.NAMESPACE_PREFIX}.{manifest.id}",
            py_module=None,
            load_count=load_count,
            last_error=None,
            quarantined=False,
        )

    def load_all(self) -> int:
        loaded = 0
        ordered = self.topological_order(self.discover_manifests())
        for mod_dir, manifest in ordered:
            if not manifest.enabled:
                self._record_disabled_state(mod_dir, manifest)
                get_backend().log_info(f"Module '{manifest.id}' disabled via manifest")
                continue
            if self.load_module(mod_dir, manifest):
                loaded += 1
        return loaded

    def load_module(
        self,
        mod_dir: Path,
        manifest: ModuleManifest,
        *,
        rollback: bool = False,
        _code: CodeType | None = None,
    ) -> bool:
        """Load (or reload) a module.

        ``rollback=True`` (saved-file reloads): when the new version fails to start, the version
        that was running is started again instead of leaving the module dead or quarantined.
        """
        mod_id = manifest.id
        entry_path = (mod_dir / manifest.entry).resolve()
        prev = self.modules.get(mod_id)
        prev_live = (
            prev is not None
            and prev.py_module is not None
            and prev.code is not None
            and not prev.quarantined
        )

        # Pre-compile source BEFORE touching an already loaded live module (preserves rollback
        # AND guarantees fresh source execution even when mtime+byte-length match cached .pyc).
        code_obj, syntax_err = (
            (_code, None) if _code is not None else self._compile_entry(entry_path)
        )
        if syntax_err is not None or code_obj is None:
            backend = get_backend()
            backend.log_error(f"Pre-compile check failed for '{mod_id}': {syntax_err}")
            backend.report_diagnostic(
                "error", "PythonError", f"Pre-compile [{mod_id}]: {syntax_err}"
            )
            module_log.record(mod_id, "error", f"not reloaded: {syntax_err}")
            existing = self.modules.get(mod_id)
            if existing is not None:
                existing.last_error = syntax_err
                # The previous version keeps running (rollback); only mark it broken if nothing
                # is loaded, otherwise the guard could no longer quarantine a live module.
                existing.quarantined = existing.py_module is None
            else:
                self.modules[mod_id] = LoadedModuleState(
                    manifest=manifest,
                    module_dir=mod_dir,
                    entry_path=entry_path,
                    py_module_name=f"{self.NAMESPACE_PREFIX}.{mod_id}",
                    last_error=syntax_err,
                    quarantined=True,
                )
            return False

        if mod_id in self.modules:
            self.unload_module(mod_id)

        py_name = f"{self.NAMESPACE_PREFIX}.{mod_id}"
        state = LoadedModuleState(
            manifest=manifest,
            module_dir=mod_dir,
            entry_path=entry_path,
            py_module_name=py_name,
        )

        # Mod Organizer 2 lists a file added while the game runs in its virtual folder but does not
        # open it there: such files are found at the real path.
        real_dir = self._real_parent(mod_id, mod_dir) / mod_dir.name
        folders = list(dict.fromkeys((str(mod_dir), str(real_dir))))
        added_sys_path = [f for f in folders if f not in sys.path]
        sys.path[:0] = added_sys_path

        try:
            self._ensure_namespace_package()
            # The module is a package rooted at its folder: `from . import helpers` and
            # `from .sub import x` resolve to spf_mods.<id>.helpers, private to this module and
            # dropped from sys.modules on reload. Plain `import helpers` still works (sys.path)
            # but shares the global module namespace with other modules.
            spec = importlib.util.spec_from_file_location(
                py_name, entry_path, submodule_search_locations=folders
            )
            if spec is None:
                raise ImportError(f"Cannot build import spec for '{entry_path}'")

            module_obj = importlib.util.module_from_spec(spec)
            module_obj.__file__ = str(entry_path)
            sys.modules[py_name] = module_obj

            module_obj.__dict__[sandbox.MODULE_ID_ATTR] = mod_id
            for folder in folders:
                sandbox.register_module(mod_id, manifest.trust_level, folder)
            guard.reset_stats(mod_id)

            def _execute() -> None:
                exec(code_obj, module_obj.__dict__)  # noqa: S102
                on_load = getattr(module_obj, "on_load", None)
                if callable(on_load):
                    on_load()

            with module_owner_context(mod_id):
                guard.run_strict(_execute)

            state.py_module = module_obj
            state.code = code_obj
            state.load_count = (prev.load_count if prev is not None else 0) + 1
            state.last_error = None
            state.quarantined = False
            self.modules[mod_id] = state
            get_backend().log_info(
                f"Loaded SPF module '{manifest.id}' v{manifest.version} ({entry_path.name})"
            )
            module_log.record(mod_id, "system", f"loaded v{manifest.version}")
            if _code is None:
                self._tell_unlisted_mods(real_dir, manifest)
            return True
        except (Exception, guard.ScriptTimeout) as exc:  # noqa: BLE001
            if isinstance(exc, guard.ScriptTimeout):
                exc = TimeoutError("module load exceeded the handler time limit (watchdog)")
            self._cleanup_module_runtime(mod_id, py_name)
            self._purge_local_modules(*map(Path, folders))
            state.last_error = f"{exc}\n{traceback.format_exc()}"
            state.quarantined = True
            self.modules[mod_id] = state
            backend = get_backend()
            backend.log_error(f"Error loading module '{mod_id}': {state.last_error}")
            backend.report_diagnostic("error", "PythonError", f"Load failure [{mod_id}]: {exc}")
            module_log.record(mod_id, "error", f"load failed: {exc}")
            if rollback and prev_live and prev is not None and prev.code is not None:
                new_error = state.last_error
                restored = self.load_module(prev.module_dir, prev.manifest, _code=prev.code)
                cur = self.modules.get(mod_id)
                if restored and cur is not None:
                    cur.load_count = prev.load_count
                    cur.last_error = (
                        "The saved version failed to start; the previous version keeps "
                        f"running.\n\n{new_error}"
                    )
                    backend.log_warn(f"Module '{mod_id}': new version failed, rolled back")
                    module_log.record(mod_id, "system", "rolled back to the previous version")
            return False
        finally:
            for folder in added_sys_path:
                if folder in sys.path:
                    sys.path.remove(folder)

    @staticmethod
    def _tell_unlisted_mods(folder: Path, manifest: ModuleManifest) -> None:
        with contextlib.suppress(Exception):  # advice for the author, never a reason to fail
            for line in _requirements.warnings(folder, manifest):
                get_backend().log_warn(f"Module '{manifest.id}' {line}")
                module_log.record(manifest.id, "warn", line)

    def unload_module(self, mod_id: str) -> None:
        state = self.modules.get(mod_id)
        if state is None:
            return
        if state.py_module is not None:
            on_unload = getattr(state.py_module, "on_unload", None)
            if callable(on_unload):
                with module_owner_context(mod_id):
                    guard.run(on_unload, f"on_unload [{mod_id}]", mod_id)
        self._cleanup_module_runtime(mod_id, state.py_module_name)
        self._purge_local_modules(
            state.module_dir, self._real_parent(mod_id, state.module_dir) / state.module_dir.name
        )

    @staticmethod
    def _purge_local_modules(*folders: Path) -> None:
        """Drop helper modules imported from the module folder (``import helper``) so a reload
        picks up their new code too."""
        roots: list[str] = []
        for folder in folders:
            with contextlib.suppress(OSError):
                roots.append(str(folder.resolve()).lower().rstrip("/\\"))
        for key, mod in list(sys.modules.items()):
            file = getattr(mod, "__file__", None)
            if not file:
                continue
            try:
                path = str(Path(file).resolve()).lower()
            except (OSError, ValueError):
                continue
            if any(path.startswith((root + "\\", root + "/")) for root in roots):
                sys.modules.pop(key, None)
        # Clear cached .pyc files for local helpers so same-second + same-size edits on Windows
        # never reload stale bytecode (matches main.py's pre-compiled AST guarantee).
        for folder in folders:
            with contextlib.suppress(OSError):
                for pyc in folder.rglob("__pycache__/*.pyc"):
                    with contextlib.suppress(OSError):
                        pyc.unlink(missing_ok=True)

    def _cleanup_module_runtime(self, mod_id: str, py_name: str) -> None:
        release_all(mod_id)
        prefix = f"{py_name}."
        for key in [k for k in sys.modules if k == py_name or k.startswith(prefix)]:
            sys.modules.pop(key, None)

    def _ensure_namespace_package(self) -> None:
        if self.NAMESPACE_PREFIX not in sys.modules:
            pkg = ModuleType(self.NAMESPACE_PREFIX)
            pkg.__path__ = [str(self.scripts_dir)]
            sys.modules[self.NAMESPACE_PREFIX] = pkg

    def reload_module(self, mod_id: str, *, cascade: bool = True, rollback: bool = False) -> bool:
        targets = self._collect_dependents(mod_id) if cascade else [mod_id]
        return bool(self._reload(targets, rollback=rollback))

    def reload_written(self, mod_id: str) -> bool:
        """Reload a script whose file was just written here: the look at the folders, which sees
        the same change a few seconds later, must not start it a second time."""
        folder = self.modules[mod_id].module_dir
        if folder in self._outside:
            self._outside[folder] = self._stamp(folder)
            self._outside_changed.discard(folder)
        self._written[folder.name.lower()] = (self._contents(folder), time.monotonic())
        return self.reload_module(mod_id, rollback=True)

    def _is_own_writing(self, folder: Path) -> bool:
        contents, when = self._written.get(folder.name.lower(), (b"", 0.0))
        if not contents or time.monotonic() - when > _OWN_WRITING:
            self._written.pop(folder.name.lower(), None)
            return False
        return contents == self._contents(folder)

    @staticmethod
    def _contents(folder: Path) -> bytes:
        """Not times and sizes: under Mod Organizer 2 the virtual folder tells old ones."""
        found = hashlib.sha256()
        for file in sorted(folder.rglob("*")):
            if file.suffix.lower() in (".py", ".json") and "__pycache__" not in file.parts:
                with contextlib.suppress(OSError):
                    found.update(file.relative_to(folder).as_posix().encode() + b"\0")
                    found.update(file.read_bytes() + b"\0")
        return found.digest()

    def _reload(self, targets: list[str], *, rollback: bool = False) -> set[str]:
        """Reload modules in this order. Returns those whose state has changed."""
        importlib.invalidate_caches()
        any_reloaded = False
        changed: set[str] = set()
        failed: set[str] = set()  # and what depends on them: it runs on with what it has
        for target_id in targets:
            prev = self.modules.get(target_id)
            if prev is not None and failed.intersection(prev.manifest.dependencies):
                failed.add(target_id)
                continue
            prev_count = prev.load_count if prev else 0
            manifest_path = (
                (prev.module_dir / "spf_module.json")
                if prev
                else self._folder_of(target_id) / "spf_module.json"
            )
            if not manifest_path.is_file():
                self.unload_module(target_id)
                self.modules.pop(target_id, None)
                changed.add(target_id)
                continue

            try:
                manifest = self.read_manifest(manifest_path)
            except Exception as exc:  # noqa: BLE001
                backend = get_backend()
                msg = f"Failed to parse module manifest '{manifest_path}': {exc}"
                backend.log_error(msg)
                backend.report_diagnostic("error", "ModuleLoader", msg)
                if prev is not None:
                    prev.last_error = msg
                    # Keep a still-running module quarantinable; only mark it when nothing is live.
                    if prev.py_module is None:
                        prev.quarantined = True
                    changed.add(target_id)
                failed.add(target_id)
                continue

            if not manifest.enabled:
                was_active = prev is not None and (
                    prev.py_module is not None or prev.manifest.enabled
                )
                self.unload_module(target_id)
                self._record_disabled_state(manifest_path.parent, manifest)
                if was_active:
                    get_backend().log_info(f"Module '{target_id}' disabled via manifest")
                    changed.add(target_id)
                continue
            if not manifest.reloadable:
                get_backend().log_info(
                    f"Skipping hot reload for non-reloadable module '{target_id}'"
                )
                continue

            ok = self.load_module(manifest_path.parent, manifest, rollback=rollback)
            if target_id in self.modules:
                self.modules[target_id].load_count = prev_count + (1 if ok else 0)
            if ok or target_id in self.modules:
                changed.add(target_id)
            if ok:
                any_reloaded = True
            else:
                failed.add(target_id)
        if any_reloaded:
            get_backend().add_reload_count()
        return changed

    def _folder_of(self, mod_id: str) -> Path:
        """Folder of a module that is not loaded yet; it need not be named after the module."""
        for folder, manifest in self.discover_manifests():
            if manifest.id == mod_id:
                return folder
        return self.scripts_dir / mod_id

    def _forget_renamed(self, folder: Path, new_id: str) -> None:
        """Unload what ran from this folder under another id: its manifest was edited."""
        for old_id, state in list(self.modules.items()):
            if state.module_dir == folder and old_id != new_id:
                self.unload_module(old_id)
                del self.modules[old_id]

    def reload_all(self) -> int:
        importlib.invalidate_caches()
        # Hotkeys are dropped per owner by unload_module(); a global clear here would kill the
        # hotkeys of a module whose reload fails and rolls back to the old version.
        reloaded = 0
        ordered = self.topological_order(self.discover_manifests())
        discovered = {manifest.id: (mod_dir, manifest) for mod_dir, manifest in ordered}

        for old_id in list(self.modules.keys()):
            if old_id not in discovered:
                self.unload_module(old_id)
                self.modules.pop(old_id, None)

        for mod_dir, manifest in ordered:
            mod_id = manifest.id
            prev = self.modules.get(mod_id)
            prev_count = prev.load_count if prev else 0
            if not manifest.enabled:
                self.unload_module(mod_id)
                self._record_disabled_state(mod_dir, manifest)
                continue
            if self.load_module(mod_dir, manifest):
                self.modules[mod_id].load_count = prev_count + 1
                reloaded += 1
        if reloaded > 0:
            get_backend().add_reload_count()
        return reloaded

    def handle_changed_files(self, changed_files: list[str]) -> list[str]:
        """Map relative changed file paths under `scripts_dir` to module reloads."""
        if not changed_files:
            return []

        affected_dirs: set[str] = set()
        for rel in changed_files:
            norm = rel.replace("\\", "/").lstrip("/")
            if not norm:
                continue
            top_dir = norm.split("/", 1)[0]
            affected_dirs.add(top_dir)

        edited: list[str] = []
        dir_to_id = {state.module_dir.name: mod_id for mod_id, state in self.modules.items()}

        for folder in sorted(affected_dirs):
            manifest_path = self.scripts_dir / folder / "spf_module.json"
            mod_id = dir_to_id.get(folder)
            if manifest_path.is_file():
                with contextlib.suppress(Exception):  # a broken manifest is reported on reload
                    now_id = ModuleManifest.from_file(manifest_path).id
                    if mod_id is not None and now_id != mod_id:
                        self._forget_renamed(self.scripts_dir / folder, now_id)
                    mod_id = now_id
            if folder.lower() in self.deleted or self._is_own_writing(self.scripts_dir / folder):
                continue
            if mod_id:
                edited.append(mod_id)
        # All together: two files saved at once must not start a module twice, or with an old part.
        affected = dict.fromkeys(i for root in edited for i in self._collect_dependents(root))
        changed = self._reload(self._in_order(list(affected)), rollback=True) if edited else set()
        return [i for i in edited if i in changed]

    def _real_parent(self, mod_id: str, module_dir: Path) -> Path:
        parent = self._real_parents.get(mod_id)
        if parent is None:
            manifest = module_dir / "spf_module.json"
            resolve = getattr(get_backend(), "resolve_real_path", None)
            real = Path(str(resolve(str(manifest)))) if callable(resolve) else manifest
            parent = self._real_parents[mod_id] = real.parent.parent
        return parent

    def place_for_new(self) -> Path:
        """Where a new script belongs. Mod Organizer 2 would put it into just any mod: rather next
        to the player's own scripts, and next to those of the framework when there are no others."""
        parents = [self._real_parent(i, s.module_dir) for i, s in self.modules.items()]
        library = _self_reload.library_folder()
        own = [p for p in parents if library is None or not library.is_relative_to(p.parent)]
        found = max(own or parents, key=(own or parents).count, default=self.scripts_dir)
        return found if found.is_dir() else self.scripts_dir

    def add_new(self, folder: Path) -> bool:
        """Load a script that was just written, without waiting for the folders to be looked at."""
        if folder.parent != self.scripts_dir:
            self._outside[folder] = self._stamp(folder)
        return self.load_module(folder, self.read_manifest(folder / "spf_module.json"))

    @staticmethod
    def _stamp(folder: Path) -> _Stamp:
        found = []
        for file in folder.rglob("*"):
            if file.suffix.lower() in (".py", ".json") and "__pycache__" not in file.parts:
                with contextlib.suppress(OSError):
                    st = file.stat()
                    found.append((str(file), st.st_mtime_ns, st.st_size))
        return tuple(sorted(found))

    def scan_real_folders(self) -> list[str]:
        """Load module folders that were added next to known ones while the game runs.

        Mod Organizer 2 builds its virtual ``Data`` at start: a folder made later exists only at
        its real path, and neither ``scripts_dir`` nor the native file watcher ever sees it. Such
        folders are loaded and followed here. A folder is taken once it has not changed between
        two scans, so a copy in progress is left alone.
        """
        if not self.scripts_dir.is_dir():
            return []
        home = self.scripts_dir.resolve()
        parents = {self._real_parent(i, s.module_dir) for i, s in self.modules.items()}
        listed = {p.name.lower() for p in self.scripts_dir.iterdir()}
        loaded: list[str] = []
        for folder in [f for f in self._outside if not (f / "spf_module.json").is_file()]:
            del self._outside[folder]
            self._outside_changed.discard(folder)
            for mod_id in [i for i, s in self.modules.items() if s.module_dir == folder]:
                get_backend().log_info(f"Module '{mod_id}' unloaded: its folder is gone")
                self.unload_module(mod_id)
                del self.modules[mod_id]
                loaded.append(mod_id)
        for parent in sorted(p for p in parents if p != home and p.is_dir()):
            for manifest_path in sorted(parent.glob("*/spf_module.json")):
                folder = manifest_path.parent
                if folder.name.lower() in listed or folder.name.lower() in self.deleted:
                    continue
                stamp = self._stamp(folder)
                if self._outside.get(folder) != stamp:
                    self._outside[folder] = stamp
                    self._outside_changed.add(folder)
                    continue
                if folder not in self._outside_changed:
                    continue
                self._outside_changed.discard(folder)
                try:
                    manifest = self.read_manifest(manifest_path)
                except Exception as exc:  # noqa: BLE001
                    get_backend().log_error(f"Failed to parse '{manifest_path}': {exc}")
                    continue
                self._forget_renamed(folder, manifest.id)
                known = self.modules.get(manifest.id)
                if known is not None:
                    if known.module_dir == folder and self.reload_module(
                        manifest.id, rollback=True
                    ):
                        loaded.append(manifest.id)
                elif not manifest.enabled:
                    self._record_disabled_state(folder, manifest)
                elif self.load_module(folder, manifest):
                    get_backend().log_info(f"New module '{manifest.id}' found in {folder}")
                    loaded.append(manifest.id)
        return loaded

    def quarantine(self, mod_id: str, reason: str) -> bool:
        """Unload a misbehaving module and mark it quarantined until it is fixed and reloaded."""
        state = self.modules.get(mod_id)
        if state is None or state.quarantined:
            return False
        self.unload_module(mod_id)
        state.py_module = None
        state.quarantined = True
        state.last_error = f"Quarantined by SPF guard: {reason}"
        backend = get_backend()
        backend.log_error(f"Module '{mod_id}' quarantined: {reason}")
        backend.report_diagnostic("error", "Guard", f"Module '{mod_id}' quarantined: {reason}")
        module_log.record(mod_id, "error", f"quarantined: {reason}")
        return True

    def summarize_states(self) -> list[dict[str, object]]:
        stats = {s["owner"]: s for s in guard.stats_snapshot()}
        return [
            {
                **{
                    k: stats.get(st.manifest.id, {}).get(k, 0)
                    for k in ("calls", "errors", "timeouts", "avg_us", "max_us", "total_ms")
                },
                "trust_level": sandbox.effective_trust(st.manifest.trust_level, st.manifest.id),
                "id": st.manifest.id,
                "name": st.manifest.name,
                "version": st.manifest.version,
                "load_count": st.load_count,
                "enabled": st.manifest.enabled,
                "active": st.py_module is not None,
                "category": self.settings.category_of(st.manifest),
                "own_category": st.manifest.category,
                "description": _description(st.manifest),
                "quarantined": st.quarantined,
                "last_error": st.last_error or "",
                "hotkeys": events.module_hotkeys(st.manifest.id),
                "path": str(st.module_dir),
                "entry": st.manifest.entry,
                "export_code": self.exported.get(st.manifest.id, ("", ""))[0],
                "export_detail": self.exported.get(st.manifest.id, ("", ""))[1],
            }
            for st in self.modules.values()
        ]

    def set_module_hotkey(self, mod_id: str, orig: str, new: str | None) -> bool:
        """Control Center remap: persist it and reload the module so on_hotkey re-registers."""
        state = self.modules.get(mod_id)
        if state is None or module_settings.parse_combo_key(orig) is None:
            return False
        if new is not None and module_settings.parse_combo_key(new) is None:
            return False
        self.settings.set_hotkey(mod_id, orig, new)
        get_backend().log_info(f"[Modules] hotkey {orig} of '{mod_id}' -> {new or 'default'}")
        if state.py_module is None:
            return True
        return self.reload_module(mod_id, cascade=False)

    def set_module_enabled(self, mod_id: str, enabled: bool) -> bool:
        """Control Center toggle: persist the choice and load / unload the module now."""
        state = self.modules.get(mod_id)
        if state is None:
            return False
        self.settings.set_enabled(mod_id, enabled)
        manifest_path = state.module_dir / "spf_module.json"
        try:
            manifest = self.read_manifest(manifest_path)
        except Exception as exc:  # noqa: BLE001
            get_backend().log_error(f"[Modules] cannot read manifest of '{mod_id}': {exc}")
            return False
        if enabled:
            if state.py_module is not None:
                return True
            ok = self.load_module(state.module_dir, manifest)
            get_backend().log_info(f"Module '{mod_id}' enabled from Control Center (loaded={ok})")
            return ok
        self.unload_module(mod_id)
        self._record_disabled_state(state.module_dir, manifest)
        get_backend().log_info(f"Module '{mod_id}' disabled from Control Center")
        return True

    def save_as_mod(
        self, mod_id: str, folder: Path, name: str, category: str | None = None
    ) -> tuple[str, str]:
        """Control Center "Save as a mod": an archive with the script for a mod manager.

        ``category`` is the one written into the archive; ``None`` keeps that of the script.
        Returns ``("ok", archive)`` or the code of a :class:`mod_export.ExportError` with a detail.
        """
        state = self.modules.get(mod_id)
        if state is None:
            return "failed", "unknown module"
        backend = get_backend()
        try:
            manifest = ModuleManifest.from_file(state.module_dir / "spf_module.json")
            archive = mod_export.save_as_mod(state.module_dir, manifest, folder, name, category)
        except mod_export.ExportError as exc:
            result = exc.code, exc.detail
        except Exception as exc:  # noqa: BLE001
            result = "failed", str(exc)
        else:
            result = "ok", str(archive)
        self.exported[mod_id] = result
        text = f"[Modules] '{mod_id}' as the mod '{name}': {result[0]} {result[1]}"
        (backend.log_info if result[0] == "ok" else backend.log_error)(text)
        return result

    def delete_module(self, mod_id: str) -> tuple[bool, str]:
        """Control Center "Delete": unload the module and move its folder to the Recycle Bin.

        Under MO2 the folder is resolved to the mod it really lives in. Only a direct child of the
        scripts folder that holds this module's manifest is ever removed.
        """
        state = self.modules.get(mod_id)
        if state is None:
            return False, "unknown module"
        backend = get_backend()
        mod_dir = state.module_dir
        manifest = mod_dir / "spf_module.json"
        try:
            # Mod Organizer 2 may resolve a new folder to the mod that it has put it into.
            homes = (self.scripts_dir, self.scripts_dir.resolve(), *self._real_parents.values())
            ours = mod_dir.parent in homes or mod_dir.resolve().parent in homes
            if not ours or not manifest.is_file():
                return False, f"refusing to delete '{mod_dir}': not a module folder"
        except OSError as exc:
            return False, str(exc)

        real_dir = mod_dir
        resolve = getattr(backend, "resolve_real_path", None)
        if callable(resolve):
            real_manifest = Path(str(resolve(str(manifest))))
            if real_manifest.name.lower() == "spf_module.json":
                real_dir = real_manifest.parent
        if real_dir.name.lower() != mod_dir.name.lower():
            return False, f"real folder '{real_dir}' does not match '{mod_dir.name}'"

        recycle = getattr(backend, "move_to_recycle_bin", None)
        if not callable(recycle):
            return False, "deleting is not available here"

        self.unload_module(mod_id)
        self.modules.pop(mod_id, None)
        guard.reset_stats(mod_id)
        err = str(recycle(str(real_dir)) or "")
        if err:
            # Put it back: the files are still there.
            with contextlib.suppress(Exception):
                self.load_module(mod_dir, self.read_manifest(manifest))
            backend.log_error(f"[Modules] could not delete '{mod_id}' ({real_dir}): {err}")
            return False, err
        self.deleted.add(mod_dir.name.lower())
        self.settings.forget(mod_id)
        module_log.clear(mod_id)
        backend.log_info(f"[Modules] '{mod_id}' deleted: {real_dir} moved to the Recycle Bin")
        backend.report_diagnostic(
            "info", "Modules", f"'{mod_id}' moved to the Recycle Bin ({real_dir})"
        )
        return True, str(real_dir)

    def shutdown(self) -> None:
        for mod_id in list(self.modules.keys()):
            self.unload_module(mod_id)
        self.modules.clear()
        task_runner.clear_all()
        behavior_manager.clear_all()
        ui_manager.clear_all()
        get_backend().clear_registered_hotkeys()
        events.forget_hotkeys()
