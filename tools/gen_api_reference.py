"""Generate docs/API_REFERENCE.md from the public `spf` package (signatures + first doc line).

Usage: python -m tools.gen_api_reference
"""

from __future__ import annotations

import inspect
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = """# SPF Python API — справочник

Сгенерировано из кода (`python -m tools.gen_api_reference`): сигнатуры точные, описания — первая
строка docstring. Руководство с примерами и объяснениями: [SCRIPTING_GUIDE.md](SCRIPTING_GUIDE.md).
Всё перечисленное доступно как `spf.<имя>` после `import spf`, раздел `spf.player` — как
`spf.player.<имя>`.
"""


def _sig(obj: object) -> str:
    try:
        return str(inspect.signature(obj))  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return "(...)"


def _doc(obj: object) -> str:
    doc = (inspect.getdoc(obj) or "").strip()
    return doc.split("\n\n")[0].replace("\n", " ")


def build() -> str:
    sys.path.insert(0, str(ROOT / "python"))
    import spf

    groups: dict[str, list[tuple[str, object]]] = {}
    for name in spf.__all__:
        obj = getattr(spf, name, None)
        if obj is None or inspect.ismodule(obj) or name == "__version__":
            continue
        mod = getattr(obj, "__module__", None) or "spf"
        if not (inspect.isclass(obj) or callable(obj)):
            mod = type(obj).__module__ if type(obj).__module__.startswith("spf") else "spf.types"
        groups.setdefault(mod, []).append((name, obj))
    papyrus = spf.papyrus
    groups["spf.papyrus"] = [(name, getattr(papyrus, name)) for name in papyrus.__all__]
    groups["spf.player"] = [(name, getattr(spf.player, name)) for name in spf.player.__all__]

    out = [HEADER, f"Версия SDK: `{spf.__version__}`.\n"]
    for mod in sorted(groups):
        out.append(f"\n## `{mod}`\n")
        for name, obj in groups[mod]:
            doc = _doc(obj)
            if inspect.isclass(obj):
                out.append(f"- **class `{name}`**" + (f" — {doc}" if doc else ""))
                for m, f in inspect.getmembers(obj):
                    if m.startswith("_") or not callable(f) or m not in obj.__dict__:
                        continue
                    d = (inspect.getdoc(f) or "").strip().split("\n")[0]
                    out.append(f"  - `{m}{_sig(f)}`" + (f" — {d}" if d else ""))
            elif callable(obj):
                out.append(f"- `{name}{_sig(obj)}`" + (f" — {doc}" if doc else ""))
            elif type(obj).__module__.startswith("spf"):
                out.append(f"- `{name}` — экземпляр `{type(obj).__name__}` (глобальный синглтон)")
            else:
                out.append(f"- `{name} = {obj!r}`")
    return "\n".join(out) + "\n"


def main() -> int:
    dst = ROOT / "docs" / "API_REFERENCE.md"
    dst.write_text(build(), encoding="utf-8")
    print(f"wrote {dst}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
