"""Third-party SKSE C++ extension discovery, command invocation, and `.pyi` stub generation."""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

from spf._backend import get_backend
from spf.types import NativePluginSpec, OptionalPluginStatus


def list_native_plugins() -> list[NativePluginSpec]:
    raw = get_backend().list_native_plugins()
    return [NativePluginSpec.from_dict(p) for p in raw]


def invoke_plugin_command(
    plugin_id: str, command_name: str, args: dict[str, Any] | None = None
) -> dict[str, Any]:
    args_json = json.dumps(args or {}, ensure_ascii=False)
    ok, raw_out = get_backend().invoke_native_plugin_command(
        str(plugin_id), str(command_name), args_json
    )
    try:
        parsed = json.loads(raw_out) if raw_out else {}
    except json.JSONDecodeError:
        parsed = {"raw": raw_out}
    if not ok:
        err = parsed.get("error", raw_out) if isinstance(parsed, dict) else str(parsed)
        raise RuntimeError(f"Plugin command '{plugin_id}.{command_name}' failed: {err}")
    return parsed if isinstance(parsed, dict) else {"value": parsed}


def probe_optional_skyrim_plugins() -> list[OptionalPluginStatus]:
    raw = get_backend().probe_optional_skyrim_plugins()
    return [OptionalPluginStatus.from_dict(item) for item in raw]


def _sanitize_ident(raw: str) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9_]", "_", raw)
    if not cleaned or cleaned[0].isdigit():
        cleaned = f"p_{cleaned}"
    return cleaned.lower()


def generate_plugin_stubs(output_dir: Path) -> list[Path]:
    """Generate external IDE `.pyi` stub files from registered C++ plugin schemas."""
    out = Path(output_dir)
    out.mkdir(parents=True, exist_ok=True)
    generated: list[Path] = []

    for plugin in list_native_plugins():
        mod_name = _sanitize_ident(plugin.id)
        lines = [
            f'"""Auto-generated SPF native plugin stub for {plugin.id} v{plugin.version}."""',
            "from __future__ import annotations",
            "",
            "from typing import Any",
            "",
        ]
        for cmd in plugin.commands:
            arg_names = cmd.signature.get("args", [])
            if isinstance(arg_names, list):
                params = ", ".join(f"{_sanitize_ident(str(a))}: Any" for a in arg_names)
            else:
                params = "**kwargs: Any"
            ret_hint = str(cmd.signature.get("returns", "dict[str, Any]"))
            if ret_hint == "object":
                ret_hint = "dict[str, Any]"
            fn_name = _sanitize_ident(cmd.name)
            lines.append(f"def {fn_name}({params}) -> {ret_hint}:")
            doc = cmd.doc.replace('"""', '\\"\\"\\"')
            lines.append(f'    """{doc}"""' if doc else "    ...")
            lines.append("    ...")
            lines.append("")

        target = out / f"{mod_name}.pyi"
        target.write_text("\n".join(lines), encoding="utf-8")
        generated.append(target)

    return generated
