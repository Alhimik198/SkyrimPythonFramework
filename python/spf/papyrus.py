"""Universal Papyrus interop: call ANY Papyrus function from Python, including natives added by
other SKSE plugins (powerofthree's Papyrus Extender, PapyrusUtil, JContainers, ConsoleUtil, ...).

How it works
------------
SKSE plugins extend Papyrus by registering native functions on a script class inside the
Papyrus VM (``IVirtualMachine::RegisterFunction``) and shipping a matching ``.pex``/``.psc``.
SPF does not need any per-plugin glue: it asks the VM to call the function by class + name.
Argument types are coerced on the C++ side from the function's real VM signature, so
``int``/``float``/``bool``/FormIDs/arrays are packed correctly.

Three layers are offered:

* **Dynamic proxies** (zero setup)::

      from spf import papyrus
      po3 = papyrus.script("PO3_SKSEFunctions")
      value = await po3.GetActorValueModifier(player_id, 2, "Health")

      actor = papyrus.bind(0x14, "Actor")
      await actor.SetActorValue("Health", 200.0)

* **Introspection** (live VM): ``describe("StorageUtil")`` / ``list_scripts()`` /
  ``available_extensions()``.

* **Static bindings generator** (best IDE experience): parse ``.psc`` sources and emit a
  typed Python module, with Papyrus default argument values filled in for you::

      papyrus.generate_bindings(["PO3_SKSEFunctions", "StorageUtil"], out_dir)

Papyrus *default parameter values* are a compile-time feature and are not visible in the
VM at runtime. Dynamic proxies therefore fill defaults only when the ``.psc`` source can be
found (``Data/Scripts/Source`` or ``Data/Source/Scripts``); otherwise pass every argument.
"""

from __future__ import annotations

import contextlib
import json
import keyword
import os
import re
from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from spf._backend import game_data_dir, get_backend
from spf.api import call_papyrus_method, call_papyrus_static, papyrus_form
from spf.types import PapyrusFuture

__all__ = [
    "KNOWN_EXTENSIONS",
    "PapyrusFunction",
    "PapyrusParam",
    "PapyrusScript",
    "ObjectProxy",
    "ScriptProxy",
    "available_extensions",
    "bind",
    "describe",
    "event_key",
    "find_psc",
    "on_event",
    "generate_bindings",
    "generate_module_source",
    "list_scripts",
    "parse_psc",
    "script",
    "source_dirs",
]

#: Well-known Papyrus extension plugins and the script classes they register natives on.
#: Used by :func:`available_extensions` and the Control Center Papyrus Explorer.
KNOWN_EXTENSIONS: dict[str, tuple[str, ...]] = {
    "SKSE64": ("SKSE", "StringUtil", "Input", "UI", "ModEvent", "Math", "NetImmerse"),
    "powerofthree's Papyrus Extender": ("PO3_SKSEFunctions", "PO3_Events_Form", "PO3_Events_Alias"),
    "PapyrusUtil": (
        "PapyrusUtil",
        "StorageUtil",
        "JsonUtil",
        "MiscUtil",
        "ActorUtil",
        "ObjectUtil",
    ),
    "JContainers": ("JValue", "JArray", "JMap", "JFormMap", "JIntMap", "JDB", "JFormDB", "JString"),
    "ConsoleUtil": ("ConsoleUtil",),
    "RaceMenu / NiOverride": ("NiOverride", "CharGen", "NetImmerse"),
    "MfgFix": ("MfgConsoleFunc",),
    "Dynamic Persistent Forms": ("DPF_Functions",),
    "Papyrus Ini Manipulator": ("PapyrusIniManipulator",),
    "UIExtensions": ("UIExtensions",),
    "powerofthree's Tweaks": ("PO3_Tweaks",),
    "SPF": ("SPF_Bridge",),
}

_PRIMITIVES = {"int", "float", "bool", "string"}


# ---------------------------------------------------------------------------------------------
# Data model
# ---------------------------------------------------------------------------------------------
@dataclass(frozen=True, slots=True)
class PapyrusParam:
    name: str
    type: str
    default: Any = None
    has_default: bool = False


@dataclass(frozen=True, slots=True)
class PapyrusFunction:
    name: str
    return_type: str = "None"
    params: tuple[PapyrusParam, ...] = ()
    is_global: bool = False
    is_native: bool = False

    def fill_defaults(self, args: Sequence[Any], kwargs: dict[str, Any] | None = None) -> list[Any]:
        """Bind positional + keyword args to the signature, appending Papyrus defaults."""
        kwargs = dict(kwargs or {})
        if len(args) > len(self.params):
            raise TypeError(
                f"{self.name}() takes {len(self.params)} argument(s) but {len(args)} were given"
            )
        out: list[Any] = list(args)
        lowered = {k.lower(): v for k, v in kwargs.items()}
        for p in self.params[len(args) :]:
            key = p.name.lower()
            if key in lowered:
                out.append(lowered.pop(key))
            elif p.has_default:
                out.append(p.default)
            else:
                raise TypeError(f"{self.name}() missing required argument '{p.name}'")
        if lowered:
            raise TypeError(f"{self.name}() got unexpected keyword argument(s): {sorted(lowered)}")
        return out


@dataclass(slots=True)
class PapyrusScript:
    name: str
    parent: str | None = None
    functions: dict[str, PapyrusFunction] = field(default_factory=dict)
    properties: dict[str, str] = field(default_factory=dict)
    source: str = "vm"

    def get(self, func_name: str) -> PapyrusFunction | None:
        return self.functions.get(func_name.lower())

    @classmethod
    def from_vm_json(cls, data: dict[str, Any]) -> PapyrusScript:
        scr = cls(name=str(data.get("name", "")), parent=data.get("parent"), source="vm")
        for key, is_global in (("global_functions", True), ("member_functions", False)):
            for fn in data.get(key, ()) or ():
                params = tuple(
                    PapyrusParam(name=str(p.get("name", f"arg{i}")), type=str(p.get("type", "")))
                    for i, p in enumerate(fn.get("params", ()) or ())
                )
                func = PapyrusFunction(
                    name=str(fn.get("name", "")),
                    return_type=str(fn.get("return_type", "None")),
                    params=params,
                    is_global=is_global,
                    is_native=bool(fn.get("is_native", False)),
                )
                scr.functions[func.name.lower()] = func
        for prop in data.get("properties", ()) or ():
            scr.properties[str(prop.get("name", ""))] = str(prop.get("type", ""))
        return scr


# ---------------------------------------------------------------------------------------------
# .psc parser
# ---------------------------------------------------------------------------------------------
_RE_SCRIPTNAME = re.compile(r"^\s*scriptname\s+(\w+)(?:\s+extends\s+(\w+))?", re.I | re.M)
_RE_FUNCTION = re.compile(
    r"^[ \t]*(?:(?P<ret>\w+(?:\[\])?)[ \t]+)?function[ \t]+(?P<name>\w+)[ \t]*\((?P<params>[^)]*)\)"
    r"(?P<flags>[^\n;{]*)",
    re.I | re.M,
)
_RE_PROPERTY = re.compile(r"^[ \t]*(\w+(?:\[\])?)[ \t]+property[ \t]+(\w+)", re.I | re.M)


def _strip_comments(text: str) -> str:
    """Remove ``{...}``, ``;/ ... /;`` and ``;`` comments, leaving string literals intact."""
    out: list[str] = []
    i, n = 0, len(text)
    while i < n:
        ch = text[i]
        if ch == '"':
            j = i + 1
            while j < n and text[j] not in '"\n':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i : j + 1])
            i = j + 1
        elif ch == "{":
            end = text.find("}", i + 1)
            i = n if end < 0 else end + 1
        elif text.startswith(";/", i):
            end = text.find("/;", i + 2)
            i = n if end < 0 else end + 2
        elif ch == ";":
            end = text.find("\n", i)
            i = n if end < 0 else end
        else:
            out.append(ch)
            i += 1
    # Join "\" line continuations.
    return re.sub(r"\\[ \t]*\r?\n", " ", "".join(out))


_PSC_ESCAPES = {"n": "\n", "t": "\t", '"': '"', "\\": "\\"}


def _unescape_psc(body: str) -> str:
    out: list[str] = []
    i = 0
    while i < len(body):
        if body[i] == "\\" and i + 1 < len(body):
            out.append(_PSC_ESCAPES.get(body[i + 1], body[i + 1]))
            i += 2
        else:
            out.append(body[i])
            i += 1
    return "".join(out)


def _parse_literal(raw: str, type_name: str) -> Any:
    raw = raw.strip()
    low = raw.lower()
    if low == "none":
        return None
    if low in ("true", "false"):
        return low == "true"
    if raw.startswith('"') and raw.endswith('"'):
        return _unescape_psc(raw[1:-1])
    try:
        if low.startswith(("0x", "-0x")):
            return int(raw, 16)
        if type_name.lower() == "float" or "." in raw:
            return float(raw)
        return int(raw)
    except ValueError:
        return raw


def _parse_params(raw: str) -> tuple[PapyrusParam, ...]:
    params: list[PapyrusParam] = []
    for chunk in _split_params(raw):
        chunk = chunk.strip()
        if not chunk:
            continue
        decl, _, default = chunk.partition("=")
        parts = decl.split()
        if len(parts) < 2:
            continue
        ptype, pname = parts[0], parts[1]
        if default.strip():
            params.append(PapyrusParam(pname, ptype, _parse_literal(default, ptype), True))
        else:
            params.append(PapyrusParam(pname, ptype))
    return tuple(params)


def _split_params(raw: str) -> list[str]:
    out, cur, in_str = [], [], False
    for ch in raw:
        if ch == '"':
            in_str = not in_str
        if ch == "," and not in_str:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    out.append("".join(cur))
    return out


def parse_psc(text: str) -> PapyrusScript:
    """Parse Papyrus source (``.psc``) into a :class:`PapyrusScript` with default values."""
    clean = _strip_comments(text)
    m = _RE_SCRIPTNAME.search(clean)
    scr = PapyrusScript(
        name=m.group(1) if m else "",
        parent=(m.group(2) if m and m.group(2) else None),
        source="psc",
    )
    for fm in _RE_FUNCTION.finditer(clean):
        ret = fm.group("ret") or "None"
        if ret.lower() in ("event", "state", "auto"):
            continue
        flags = fm.group("flags").lower().split()
        func = PapyrusFunction(
            name=fm.group("name"),
            return_type=ret,
            params=_parse_params(fm.group("params")),
            is_global="global" in flags,
            is_native="native" in flags,
        )
        scr.functions.setdefault(func.name.lower(), func)
    for pm in _RE_PROPERTY.finditer(clean):
        scr.properties[pm.group(2)] = pm.group(1)
    return scr


def source_dirs() -> list[Path]:
    """Directories searched for ``.psc`` sources (both SSE layouts + SPF bundled sources)."""
    dirs: list[Path] = []
    with contextlib.suppress(Exception):
        # The game's Data, then the sources that come with the framework.
        own = Path(str(get_backend().get_paths()["data_root"]))
        for root in dict.fromkeys((game_data_dir(), own)):
            dirs += [root / "Scripts" / "Source", root / "Source" / "Scripts"]
    return [d for d in dirs if d.is_dir()]


def find_psc(script_name: str, search_dirs: Iterable[Path] | None = None) -> Path | None:
    target = f"{script_name}.psc".lower()
    for d in list(search_dirs) if search_dirs is not None else source_dirs():
        direct = d / f"{script_name}.psc"
        if direct.is_file():
            return direct
        if os.name == "nt":  # names have no case there, and the folder holds thousands of files
            continue
        try:
            for entry in d.iterdir():
                if entry.name.lower() == target:
                    return entry
        except OSError:
            continue
    return None


# ---------------------------------------------------------------------------------------------
# Introspection + caches
# ---------------------------------------------------------------------------------------------
_psc_cache: dict[str, PapyrusScript | None] = {}
_vm_cache: dict[str, PapyrusScript | None] = {}


def clear_caches() -> None:
    _psc_cache.clear()
    _vm_cache.clear()


def _psc_signature(script_name: str) -> PapyrusScript | None:
    key = script_name.lower()
    if key not in _psc_cache:
        path = find_psc(script_name)
        try:
            _psc_cache[key] = (
                parse_psc(path.read_text(encoding="utf-8", errors="replace")) if path else None
            )
        except OSError:
            _psc_cache[key] = None
    return _psc_cache[key]


def describe(script_name: str, *, refresh: bool = False) -> PapyrusScript | None:
    """Describe a script from the live Papyrus VM (loads the ``.pex`` if necessary)."""
    key = script_name.lower()
    if refresh or key not in _vm_cache:
        backend = get_backend()
        raw = (
            backend.describe_papyrus_script(script_name)
            if hasattr(backend, "describe_papyrus_script")
            else None
        )
        _vm_cache[key] = PapyrusScript.from_vm_json(json.loads(raw)) if raw else None
    return _vm_cache[key]


def list_scripts() -> list[str]:
    """Names of every script type currently loaded in the Papyrus VM."""
    backend = get_backend()
    return list(backend.list_papyrus_scripts()) if hasattr(backend, "list_papyrus_scripts") else []


def available_extensions() -> dict[str, list[str]]:
    """Which :data:`KNOWN_EXTENSIONS` are installed (script classes resolvable in the VM)."""
    out: dict[str, list[str]] = {}
    for plugin, scripts in KNOWN_EXTENSIONS.items():
        found = [s for s in scripts if describe(s) is not None]
        if found:
            out[plugin] = found
    return out


def _signature(script_name: str, func_name: str) -> PapyrusFunction | None:
    psc = _psc_signature(script_name)
    if psc is not None and (fn := psc.get(func_name)) is not None:
        return fn
    return None


def _prepare_args(
    script_name: str, func_name: str, args: tuple[Any, ...], kwargs: dict[str, Any]
) -> list[Any]:
    sig = _signature(script_name, func_name)
    if sig is None:
        if kwargs:
            raise TypeError(
                f"Keyword arguments for '{script_name}.{func_name}' need its .psc source "
                "(not found in Data/Scripts/Source); pass arguments positionally"
            )
        return list(args)
    return sig.fill_defaults(args, kwargs)


# ---------------------------------------------------------------------------------------------
# Dynamic proxies
# ---------------------------------------------------------------------------------------------
class ScriptProxy:
    """Attribute access → global (static) Papyrus function call returning a PapyrusFuture."""

    __slots__ = ("_name",)

    def __init__(self, script_name: str) -> None:
        self._name = str(script_name)

    def __getattr__(self, func_name: str) -> Any:
        if func_name.startswith("__"):
            raise AttributeError(func_name)
        script_name = self._name

        def _call(*args: Any, **kwargs: Any) -> PapyrusFuture:
            return call_papyrus_static(
                script_name, func_name, *_prepare_args(script_name, func_name, args, kwargs)
            )

        _call.__name__ = func_name
        _call.__qualname__ = f"{script_name}.{func_name}"
        return _call

    def __repr__(self) -> str:
        return f"<papyrus script {self._name}>"


class ObjectProxy:
    """Attribute access → member Papyrus method call on a bound form (``Actor``, ``Quest``...)."""

    __slots__ = ("_form_id", "_name")

    def __init__(self, form_id: int, script_name: str) -> None:
        self._form_id = int(form_id)
        self._name = str(script_name)

    @property
    def form(self) -> dict[str, int]:
        """This object as a typed Papyrus argument."""
        return papyrus_form(self._form_id)

    def __getattr__(self, func_name: str) -> Any:
        if func_name.startswith("__"):
            raise AttributeError(func_name)
        form_id, script_name = self._form_id, self._name

        def _call(*args: Any, **kwargs: Any) -> PapyrusFuture:
            return call_papyrus_method(
                form_id,
                script_name,
                func_name,
                *_prepare_args(script_name, func_name, args, kwargs),
            )

        _call.__name__ = func_name
        return _call

    def __repr__(self) -> str:
        return f"<papyrus {self._name} 0x{self._form_id:08X}>"


def script(script_name: str) -> ScriptProxy:
    """Proxy for global functions of ``script_name`` (e.g. ``PO3_SKSEFunctions``, ``Game``)."""
    return ScriptProxy(script_name)


def bind(form_id: int, script_name: str = "Form") -> ObjectProxy:
    """Proxy for member functions of the ``script_name`` script attached to ``form_id``."""
    return ObjectProxy(form_id, script_name)


# ---------------------------------------------------------------------------------------------
# Static bindings generator
# ---------------------------------------------------------------------------------------------
_PY_TYPES = {"int": "int", "float": "float", "bool": "bool", "string": "str", "none": "None"}


def _py_type(papyrus_type: str) -> str:
    t = papyrus_type.strip()
    if t.endswith("[]"):
        inner = t[:-2]
        base = _PY_TYPES.get(inner.lower())
        return f"Sequence[{base}]" if base else "Sequence[int]"
    return _PY_TYPES.get(t.lower(), "int")  # object types are FormIDs


def _py_ident(name: str) -> str:
    return f"{name}_" if keyword.iskeyword(name) or name in ("self", "Any", "Sequence") else name


def generate_module_source(scr: PapyrusScript, *, only_global: bool = True) -> str:
    """Emit a typed Python module wrapping the functions of ``scr``."""
    lines = [
        f'"""Auto-generated SPF bindings for Papyrus script `{scr.name}` (source: {scr.source}).',
        "",
        "Every function returns an awaitable `PapyrusFuture`. Object parameters accept FormIDs.",
        '"""',
        "",
        "from __future__ import annotations",
        "",
        "from collections.abc import Sequence",
        "from typing import Any",
        "",
        "from spf.api import call_papyrus_method, call_papyrus_static",
        "from spf.types import PapyrusFuture",
        "",
        f"SCRIPT_NAME = {scr.name!r}",
        "",
    ]
    for fn in sorted(scr.functions.values(), key=lambda f: f.name.lower()):
        if only_global and not fn.is_global:
            continue
        params = []
        for p in fn.params:
            ann = _py_type(p.type)
            if p.has_default:
                params.append(f"{_py_ident(p.name)}: {ann} = {p.default!r}")
            else:
                params.append(f"{_py_ident(p.name)}: {ann}")
        call_args = ", ".join(_py_ident(p.name) for p in fn.params)
        ret = _py_type(fn.return_type) if fn.return_type.lower() != "none" else "None"
        if fn.is_global:
            sig = ", ".join(params)
            tail = f", {call_args}" if call_args else ""
            target = f"call_papyrus_static(SCRIPT_NAME, {fn.name!r}{tail})"
        else:
            sig = ", ".join(["form_id: int", *params])
            target = (
                f"call_papyrus_method(form_id, SCRIPT_NAME, {fn.name!r}"
                f"{', ' + call_args if call_args else ''})"
            )
        lines += [
            "",
            f"def {_py_ident(fn.name)}({sig}) -> PapyrusFuture:",
            f'    """Papyrus `{fn.return_type} {fn.name}(...)`; awaitable -> `{ret}`."""',
            f"    return {target}",
            "",
        ]
    lines.append("")
    lines.append("_unused: Any = Sequence  # keep imports referenced for linters")
    lines.append("")
    return "\n".join(lines)


def generate_bindings(
    script_names: Iterable[str],
    out_dir: str | Path,
    *,
    search_dirs: Iterable[Path] | None = None,
    only_global: bool = True,
    use_vm_fallback: bool = True,
) -> dict[str, Path]:
    """Generate ``<out_dir>/<script>.py`` bindings.

    Prefers ``.psc`` sources (they carry default values) and falls back to the live VM.
    """
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    dirs = list(search_dirs) if search_dirs is not None else None
    written: dict[str, Path] = {}
    for name in script_names:
        path = find_psc(name, dirs)
        scr: PapyrusScript | None = None
        if path is not None:
            scr = parse_psc(path.read_text(encoding="utf-8", errors="replace"))
        elif use_vm_fallback:
            scr = describe(name)
        if scr is None or not scr.name:
            continue
        target = out / f"{scr.name.lower()}.py"
        target.write_text(generate_module_source(scr, only_global=only_global), encoding="utf-8")
        written[scr.name] = target
    return written


# ---------------------------------------------------------------------------------------------
# Papyrus events (vanilla + events sent by other SKSE plugins)
# ---------------------------------------------------------------------------------------------
def event_key(event_name: str) -> str:
    """EventBus key for a Papyrus event: ``papyrus:<lowercase name>``."""
    return f"papyrus:{event_name.strip().lower()}"


def on_event(
    event_name: str,
    *,
    form_id: int | None = None,
    priority: int = 0,
    once: bool = False,
    owner: str | None = None,
    throttle_sec: float = 0.0,
) -> Callable[[Callable[..., Any]], Callable[..., Any]]:
    """Handle a Papyrus event observed in the VM, without ESP or receiver script.

    SPF hooks ``IVirtualMachine::SendEvent``, so this sees vanilla events and custom events
    that other SKSE plugins send to registered forms. The handler receives an
    :class:`~spf.events.EventContext` whose payload is
    ``{"event", "form_id", "vm_handle", "broadcast", "args": [...]}``.

    Many extension events are only sent to forms that registered for them, e.g.::

        papyrus.script("PO3_Events_Form").RegisterForActorKilled(0x14)

        @papyrus.on_event("OnActorKilled", form_id=0x14)
        def killed(ev):
            victim, killer = ev.payload["args"]

    Use ``"*"`` as the name to observe every event (debugging only - it is expensive).
    """
    from spf.events import bus

    predicate = None
    if form_id is not None:
        wanted = int(form_id)

        def predicate(ev: Any) -> bool:
            return int(ev.payload.get("form_id", 0) or 0) == wanted

    def _decorator(fn: Callable[..., Any]) -> Callable[..., Any]:
        bus.subscribe(
            event_key(event_name),
            fn,
            priority=priority,
            once=once,
            owner=owner,
            predicate=predicate,
            throttle_sec=throttle_sec,
        )
        return fn

    return _decorator
