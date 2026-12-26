"""An AI assistant in the Control Center: tabs, settings of scripts and the scripts themselves."""

from __future__ import annotations

import contextlib
import json
import re
from pathlib import Path
from typing import TYPE_CHECKING, Any

from spf._agent_link import Reply
from spf._backend import get_backend
from spf.tasks import sleep
from spf.ui import UiSurface, ui_manager

if TYPE_CHECKING:
    from spf._agent_link import Link
    from spf.hot_reload import ModuleManager

TABS = (
    "scripts",
    "ai",
    "settings",
    "developer",
    "overview",
    "performance",
    "events",
    "diagnostics",
    "inspector",
    "papyrus",
)
"""The last six are inside "developer"."""
_VALUES = ("checkbox", "slider_float", "slider_int", "input_text", "combo")


def _manager() -> ModuleManager:
    from spf.runtime_loop import get_module_manager

    manager = get_module_manager()
    if manager is None:
        raise ValueError("scripts are not loaded yet")
    return manager


def _script_line(state: dict[str, Any]) -> str:
    how = "on" if state["active"] else "off"
    if state["quarantined"]:
        how = "stopped after errors"
    text = f"  {state['id']} [{how}] {state['name']} {state['version']}, {state['category']}"
    error = str(state["last_error"])
    if len(error) > 900:  # the end tells where in the script
        error = f"{error[:200]}\n...\n{error[-650:]}"
    return text + (f"\n      error: {error}" if error else "")


def _known(script_id: str) -> str:
    manager = _manager()
    if script_id in manager.modules:
        return script_id
    names = {s.manifest.name.casefold(): i for i, s in manager.modules.items()}
    found = names.get(script_id.casefold())
    if found is None:
        raise ValueError(f"no script {script_id!r}; spf_menu scripts lists them")
    return found


def _pages() -> list[UiSurface]:
    return [s for s in ui_manager._surfaces.values() if s.kind in ("mcm", "window")]


def _page(name: str) -> UiSurface:
    for page in _pages():
        if name.casefold() in (page.id.casefold(), page.title.casefold(), page.owner.casefold()):
            return page
    raise ValueError(f"no settings page {name!r}; spf_menu settings lists them")


def _widget_line(page: UiSurface, widget: dict[str, Any]) -> str:
    kind, value = widget["kind"], page.get_widget_value(widget["id"])
    label = widget.get("label") or widget.get("text") or ""
    if kind == "button":
        return f'    button "{widget["id"]}": {label}'
    if kind not in _VALUES:
        return f"    {label}" if label else ""
    extra = ""
    if kind == "combo":
        extra = " of " + ", ".join(f"{i} {o}" for i, o in enumerate(widget.get("options", ())))
    elif kind.startswith("slider"):
        extra = f" from {widget['min']:g} to {widget['max']:g}"
    return f'    {kind} "{widget["id"]}" = {value!r}{extra}: {label}'


def _set(page: UiSurface, widget_id: str, raw: Any) -> str:
    """The same way as a click: the script's own handler runs and the value is stored."""
    widget = next((w for w in page._widgets if w.get("id") == widget_id), None)
    if widget is None:
        raise ValueError(f"page {page.id!r} has no {widget_id!r}")
    kind = widget["kind"]
    if kind == "button":
        page._handle_action(widget_id, True, kind)
        return f"Pressed {widget.get('label') or widget_id}."
    if kind not in _VALUES:
        raise ValueError(f"{widget_id!r} is a {kind}: it has no value")
    value: Any = raw
    if kind == "checkbox":
        value = raw if isinstance(raw, bool) else str(raw).casefold() in ("1", "true", "on", "yes")
    elif kind == "combo" and not str(raw).lstrip("-").isdigit():
        value = [str(o).casefold() for o in widget["options"]].index(str(raw).casefold())
    elif kind in ("slider_int", "combo"):
        value = int(raw)
    elif kind == "slider_float":
        value = float(raw)
    else:
        value = str(raw)
    if kind == "combo" and not 0 <= value < len(widget["options"]):
        raise ValueError(f"{widget_id!r} has the options 0 to {len(widget['options']) - 1}")
    if kind.startswith("slider"):
        value = min(max(value, type(value)(widget["min"])), type(value)(widget["max"]))
    page._handle_action(widget_id, value, kind)
    page.update()
    return f"{page.id}.{widget_id} = {page.get_widget_value(widget_id)!r}"


async def menu(link: Link, args: dict[str, Any]) -> Reply:
    from spf import runtime_loop

    what, backend = str(args["what"]), get_backend()
    manager = _manager()
    if what in ("show", "hide"):
        tab, page = str(args.get("tab", "")), str(args.get("script", ""))
        if page:
            tab, page = "scripts", _known(page)
        elif args.get("page"):  # settings are on the card of their script
            tab, page = "scripts", _page(str(args["page"])).owner
        if tab and tab not in TABS:
            raise ValueError(f"tab is one of {', '.join(TABS)}")
        backend.control_center_show(what == "show", tab, page)
        if what == "hide":
            return Reply("The menu is closed.")
        from spf._agent_tools import _picture

        await sleep(0.6, pause_in_menus=False)
        image = await _picture()
        is_open, current, _ = backend.control_center_state()
        text = f"The menu is {'open' if is_open else 'closed'}, tab {current or tab}."
        return Reply(text + " It takes the player's keys: hide it when you are done.", image=image)
    if what == "scripts":
        states = [dict(s) for s in manager.summarize_states()]
        states.sort(key=lambda s: (not s["active"], str(s["id"])))
        return Reply(f"{len(states)} scripts:\n" + "\n".join(_script_line(s) for s in states))
    if what in ("enable", "disable", "reload"):
        script_id = _known(str(args["script"]))
        if what == "reload":
            ok = manager.reload_module(script_id)
        else:
            ok = manager.set_module_enabled(script_id, what == "enable")
        runtime_loop.bus._sync_subscriptions()
        runtime_loop._publish_state_snapshot()
        state = next(dict(s) for s in manager.summarize_states() if s["id"] == script_id)
        return Reply(_script_line(state).strip(), ok)
    if what == "category":
        script_id = _known(str(args["script"]))
        manager.settings.add_category(str(args["value"]))
        manager.settings.set_category(script_id, str(args["value"]))
        runtime_loop._publish_state_snapshot()
        return Reply(f"{script_id} is in {args['value']} now.")
    if what == "settings":
        wanted = str(args.get("page", ""))
        lines = []
        for page in [_page(wanted)] if wanted else _pages():
            lines.append(f'page "{page.id}" ({page.kind}) of {page.owner}: {page.title}')
            lines += filter(None, (_widget_line(page, w) for w in page._widgets))
        return Reply("\n".join(lines) or "No script has settings.")
    if what == "set":
        page = _page(str(args["page"]))
        return Reply(_set(page, str(args["setting"]), args.get("value", True)))
    if what == "defaults":
        page = _page(str(args["page"])).reset()
        lines = filter(None, (_widget_line(page, w) for w in page._widgets))
        return Reply("Back to defaults:\n" + "\n".join(lines))
    if what == "log":
        read = getattr(backend, "module_log_read", None)
        lines = read(_known(str(args["script"]))) if callable(read) else []
        return Reply("\n".join(" ".join(line) for line in lines[-60:]) or "The log is empty.")
    if what == "problems":
        found = [d for d in backend.get_recent_diagnostics(64) if d["level"] != "info"]
        lines = [f"{d['level']} {d.get('category', '')}: {d['message']}" for d in found[-30:]]
        return Reply("\n".join(lines) or "No errors or warnings.")
    raise ValueError(f"what={what!r}")


# -- Scripts ---------------------------------------------------------------------------------

_ID = re.compile(r"[a-z][a-z0-9_]{1,40}")


def _inside(folder: Path, name: str) -> Path:
    path = (folder / name).resolve()
    if not path.is_relative_to(folder.resolve()) or path.suffix not in (".py", ".json", ".md"):
        raise ValueError("only .py, .json and .md files inside the folder of the script")
    return path


def _check(path: Path, text: str) -> None:
    if path.suffix == ".py":
        compile(text, path.name, "exec")
    elif path.suffix == ".json":
        json.loads(text)


async def script(link: Link, args: dict[str, Any]) -> Reply:
    manager, what = _manager(), str(args["what"])
    if what == "create":
        script_id = str(args["script"])
        if not _ID.fullmatch(script_id) or script_id in manager.modules:
            raise ValueError("`script` must be a new id of small Latin letters, digits and _")
        folder, text = manager.place_for_new() / script_id, str(args["text"])
        if folder.exists() or (manager.scripts_dir / script_id).exists():
            raise ValueError(f"the folder {script_id} exists already")
        _check(Path("main.py"), text)
        folder.mkdir(parents=True)
        manifest = {
            "id": script_id,
            "name": str(args.get("name") or script_id),
            "version": "0.1.0",
            "entry": "main.py",
            "enabled": True,
            "description": str(args.get("description", "")),
            "category": str(args.get("category", "AI")),
        }
        (folder / "main.py").write_text(text, encoding="utf-8")
        path = folder / "spf_module.json"
        path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
        ok = manager.add_new(folder)
        return await _outcome(manager, script_id, ok, f"Created in {_real(path).parent}")
    script_id = _known(str(args["script"]))
    folder = manager.modules[script_id].module_dir
    if what == "list":
        files = [p for p in folder.rglob("*") if p.is_file() and "__pycache__" not in p.parts]
        lines = [f"  {p.relative_to(folder).as_posix()} {p.stat().st_size}" for p in files]
        return Reply(f"{_real(folder / 'spf_module.json').parent}:\n" + "\n".join(sorted(lines)))
    if what == "delete":
        ok, info = manager.delete_module(script_id)
        from spf import runtime_loop

        runtime_loop._publish_state_snapshot()
        return Reply(f"Moved to the Recycle Bin: {info}" if ok else f"Not deleted: {info}", ok)
    path = _inside(folder, str(args.get("file") or manager.modules[script_id].manifest.entry))
    if what == "read":
        return Reply(path.read_text(encoding="utf-8")[:60000])
    if what not in ("write", "replace"):
        raise ValueError(f"what={what!r}")
    old = path.read_text(encoding="utf-8") if path.is_file() else ""
    if what == "write":
        text = str(args["text"])
    else:
        find = str(args["find"])
        if old.count(find) != 1:
            raise ValueError(f"`find` occurs {old.count(find)} times in {path.name}, not once")
        text = old.replace(find, str(args["text"]))
    _check(path, text)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    ok = manager.reload_module(script_id, rollback=True)
    return await _outcome(manager, script_id, ok, f"Wrote {path.name}")


async def _outcome(manager: ModuleManager, script_id: str, ok: bool, text: str) -> Reply:
    """What the script says in its first second."""
    from spf import runtime_loop

    runtime_loop.bus._sync_subscriptions()
    runtime_loop._publish_state_snapshot()
    await sleep(1.0, pause_in_menus=False)
    state = next(dict(s) for s in manager.summarize_states() if s["id"] == script_id)
    if not state["enabled"]:
        return Reply(f"{text}. The script is off: spf_menu enable.")
    good = ok and bool(state["active"]) and not state["last_error"]
    return Reply(f"{text}.\n{_script_line(state).strip()}", good)


def _real(path: Path) -> Path:
    with contextlib.suppress(Exception):
        return Path(str(get_backend().resolve_real_path(str(path))))
    return path
