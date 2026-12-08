"""Collect the Control Center's translatable strings (T("...") in src/UI) into lang/*.json.

    python -m tools.extract_ui_strings          # refresh lang/en.json, add new keys to others
    python -m tools.extract_ui_strings --check  # exit 1 if a language misses keys (CI)

``en.json`` is the template: every key maps to itself. In the other files new keys are added
with an empty value (= English fallback) and keys no longer used are dropped.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src" / "UI"
LANG = ROOT / "lang"

_CALL = re.compile(r'\bT\(((?:\s*"(?:[^"\\]|\\.)*")+)\s*\)')
_LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
_ESC = {"n": "\n", "t": "\t", '"': '"', "\\": "\\", "'": "'"}


def _unescape(text: str) -> str:
    return re.sub(r"\\(.)", lambda m: _ESC.get(m.group(1), m.group(0)), text)


def collect() -> list[str]:
    keys: set[str] = set()
    for path in sorted(SRC.glob("*.cpp")):
        for m in _CALL.finditer(path.read_text(encoding="utf-8")):
            text = _unescape("".join(_LIT.findall(m.group(1))))
            text = text.split("##", 1)[0]
            if text.strip():
                keys.add(text)
    return sorted(keys, key=str.lower)


def _load(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def _write(path: Path, data: dict) -> None:
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="only report missing translations")
    args = ap.parse_args(argv)

    keys = collect()
    LANG.mkdir(exist_ok=True)
    missing_total = 0
    if not args.check:
        _write(
            LANG / "en.json",
            {
                "_meta": {"name": "English", "note": "Template: copy to <code>.json and translate"},
                "strings": {k: k for k in keys},
            },
        )
    for path in sorted(LANG.glob("*.json")):
        if path.stem == "en":
            continue
        data = _load(path)
        old = data.get("strings") if isinstance(data.get("strings"), dict) else {}
        strings = {k: old.get(k, "") for k in keys}
        missing = [k for k, v in strings.items() if not v]
        missing_total += len(missing)
        print(f"{path.name}: {len(keys) - len(missing)}/{len(keys)} translated")
        for k in missing:
            print(f"  missing: {k!r}")
        if not args.check:
            data["strings"] = strings
            data.setdefault("_meta", {"name": path.stem})
            _write(path, data)
    print(f"{len(keys)} strings")
    return 1 if args.check and missing_total else 0


if __name__ == "__main__":
    sys.exit(main())
