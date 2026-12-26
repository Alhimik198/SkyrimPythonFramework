"""Index the native Papyrus functions of the installed mods, and search it.

SKSE plugins add thousands of functions, and every one can be called from Python:
`spf.papyrus.script("PO3_SKSEFunctions").Func(...)`. This finds the right one.

Usage:
    python -m tools.gen_papyrus_index --mo2 "D:/Games/MO2"      build the index (needed once)
    python -m tools.gen_papyrus_index --find "headtrack"        search names and comments
    python -m tools.gen_papyrus_index --find "спрятать оружие"  nothing exact: what is close
    python -m tools.gen_papyrus_index --find "actor weapon" --script PO3_SKSEFunctions

The index holds the words of other authors, so it stays on this computer (`build/`, not in git).
"""

from __future__ import annotations

import argparse
import io
import json
import math
import re
import sys
from collections.abc import Iterable, Iterator
from dataclasses import asdict, dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

from tools.papyrus_words import STOP, meanings  # noqa: E402

from spf.papyrus import PapyrusFunction, parse_psc  # noqa: E402

DEFAULT_INDEX = ROOT / "build" / "papyrus_index.json"
SOURCE_DIRS = (("source", "scripts"), ("scripts", "source"))
_FUNCTION = re.compile(r"\bfunction\s+(\w+)\s*\(", re.I)
_EXAMPLE = re.compile(r"example$", re.I)
_RULER = re.compile(r"^[\W_]*$")


@dataclass(frozen=True, slots=True)
class Entry:
    mod: str
    script: str
    name: str
    signature: str
    is_global: bool
    comment: str = ""

    @property
    def call(self) -> str:
        """How the function is reached from Python."""
        how = "script" if self.is_global else "bind"
        first = f'"{self.script}"' if self.is_global else f'form, "{self.script}"'
        return f"spf.papyrus.{how}({first}).{self.name}"


# -- Sources --------------------------------------------------------------------------------


def read_source(path: Path) -> str:
    data = path.read_bytes()
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode("cp1252", errors="replace")


def split_lines(text: str) -> list[tuple[str, str | None]]:
    """(code, comment) of every line; None where there is no comment at all."""
    lines: list[tuple[str, str | None]] = []
    closing = ""  # what ends the block comment that is open
    for line in text.splitlines():
        code, comment, i = "", "", 0
        commented = bool(closing)
        while i < len(line):
            if closing:
                end = line.find(closing, i)
                comment += line[i:] if end < 0 else line[i:end] + " "
                i = len(line) if end < 0 else end + len(closing)
                closing = closing if end < 0 else ""
            elif line[i] == '"':
                end = line.find('"', i + 1)
                end = len(line) if end < 0 else end + 1
                code, i = code + line[i:end], end
            elif line.startswith(";/", i):
                closing, i, commented = "/;", i + 2, True
            elif line[i] == "{":
                closing, i, commented = "}", i + 1, True
            elif line[i] == ";":
                comment, i, commented = comment + line[i + 1 :], len(line), True
            else:
                code, i = code + line[i], i + 1
        lines.append((code.strip(), comment.strip() if commented else None))
    return lines


def comments_of(text: str) -> dict[str, str]:
    """Comments by the function they belong to: right above it, on its line, or `{...}` below.

    A comment above several native functions in a row belongs to all of them.
    """
    lines = split_lines(text)
    found: dict[str, str] = {}
    for at, (code, _) in enumerate(lines):
        match = _FUNCTION.search(code)
        if not match or match[1].lower() in found:
            continue
        first = at
        while first > 0 and not lines[first - 1][0] and lines[first - 1][1] is not None:
            first -= 1
        last = at
        while last + 1 < len(lines) and lines[last][0].endswith("\\"):
            last += 1
        after = last + 1
        while after < len(lines) and not lines[after][0] and lines[after][1] is not None:
            after += 1
        # Lines below belong to the next function, unless a blank line or the end cuts them off
        if after < len(lines) and lines[after][0]:
            after = last + 1
        words = [
            comment for _, comment in lines[first:after] if comment and not _RULER.match(comment)
        ]
        above = _FUNCTION.search(lines[at - 1][0]) if at else None
        if not words and above:
            words = [found.get(above[1].lower(), "")]
        found[match[1].lower()] = " ".join(" ".join(words).split())
    return found


def signature(func: PapyrusFunction) -> str:
    params = []
    for p in func.params:
        default = json.dumps(p.default, ensure_ascii=False) if p.has_default else ""
        default = {"null": "None", "true": "True", "false": "False"}.get(default, default)
        params.append(f"{p.type} {p.name}" + (f" = {default}" if p.has_default else ""))
    result = "" if func.return_type == "None" else f"{func.return_type} "
    return f"{result}{func.name}({', '.join(params)})"


def index_source(text: str, mod: str, name: str = "") -> list[Entry]:
    """The native functions of one script."""
    parsed = parse_psc(text)
    script = parsed.name or name
    natives = [f for f in parsed.functions.values() if f.is_native]
    comments = comments_of(text) if natives else {}
    return [
        Entry(mod, script, f.name, signature(f), f.is_global, comments.get(f.name.lower(), ""))
        for f in natives
    ]


# -- Mods -----------------------------------------------------------------------------------


def enabled_mods(mo2: Path, profile: str = "Default") -> list[str]:
    """Names of the enabled mods, the one that wins conflicts first."""
    text = (mo2 / "profiles" / profile / "modlist.txt").read_text(encoding="utf-8-sig")
    names = [line[1:].strip() for line in text.splitlines() if line.startswith("+")]
    return [name for name in names if not name.endswith("_separator")]


def _child(folder: Path, name: str) -> Path | None:
    return next((p for p in folder.iterdir() if p.name.lower() == name and p.is_dir()), None)


def sources_of(mod: Path) -> Iterator[Path]:
    for outer, inner in SOURCE_DIRS:
        folder = _child(mod, outer) if mod.is_dir() else None
        folder = _child(folder, inner) if folder else None
        if folder:
            yield from sorted(p for p in folder.iterdir() if p.suffix.lower() == ".psc")


def build_index(mo2: Path, profile: str = "Default") -> list[Entry]:
    entries: list[Entry] = []
    seen: set[str] = set()
    for mod in enabled_mods(mo2, profile):
        for path in sources_of(mo2 / "mods" / mod):
            key = path.stem.lower()
            if key in seen or _EXAMPLE.search(key):
                continue
            seen.add(key)
            entries += index_source(read_source(path), mod, path.stem)
    return entries


def save(entries: Iterable[Entry], path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    rows = [asdict(e) for e in entries]
    path.write_text(json.dumps(rows, ensure_ascii=False, indent=0), encoding="utf-8")


def load(path: Path) -> list[Entry]:
    return [Entry(**row) for row in json.loads(path.read_text(encoding="utf-8"))]


# -- Search ---------------------------------------------------------------------------------


def find(entries: Iterable[Entry], query: str, script: str = "") -> list[Entry]:
    """Functions with every word of the query in the name or the comment, best names first."""
    words = query.lower().split()
    hits: list[tuple[int, Entry]] = []
    for e in entries:
        name = e.name.lower()
        if script and e.script.lower() != script.lower():
            continue
        if all(word in name or word in e.comment.lower() for word in words):
            hits.append((sum(word not in name for word in words), e))
    hits.sort(key=lambda hit: (hit[0], len(hit[1].name), hit[1].script, hit[1].name))
    return [e for _, e in hits]


_RE_WORD = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[а-яё]+|\d+")


def _words(text: str) -> frozenset[str]:
    """The words of a text or of a name like `GetNearestActor`."""
    return frozenset(word.lower() for word in _RE_WORD.findall(text))


def _root(word: str) -> str:
    for end in ("ing", "ed", "s"):
        if word.endswith(end) and len(word) - len(end) >= 4:
            return word[: -len(end)]
    return word


def close(entries: Iterable[Entry], query: str, script: str = "") -> list[Entry]:
    """Functions near the meaning of the query, best first: for when the exact words are not found.

    Knows words that mean the same, Russian ones too (`papyrus_words`). Rare words weigh more.
    """
    asked = [w for w in re.findall(r"\w+", query.lower()) if w not in STOP]
    pool = [e for e in entries if not script or e.script.lower() == script.lower()]
    texts = [(_words(e.name), _words(f"{e.signature} {e.script} {e.comment}")) for e in pool]
    scores = [0.0] * len(pool)
    for word in asked:
        own, others = _root(word), meanings(word)
        marks: dict[int, float] = {}
        for i, (name, rest) in enumerate(texts):
            if name & others or any(w.startswith(own) for w in name):
                marks[i] = 1.0
            elif any(w.startswith(own) for w in rest):
                marks[i] = 0.5
            elif rest & others:
                marks[i] = 0.3
        weight = math.log(1 + len(pool) / (1 + len(marks)))
        for i, mark in marks.items():
            scores[i] += mark * weight
    best = sorted(
        (i for i, score in enumerate(scores) if score > 0),
        key=lambda i: (-scores[i], len(pool[i].name), pool[i].script, pool[i].name),
    )
    return [pool[i] for i in best if scores[i] >= 0.5 * scores[best[0]]]


def describe(e: Entry, width: int = 200) -> str:
    kind = "global" if e.is_global else "method"
    lines = [f"{e.script}: {e.signature}", f"    {kind}, {e.mod}, {e.call}"]
    if e.comment:
        lines.append(f"    {e.comment if len(e.comment) <= width else e.comment[:width] + '…'}")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").split("\n\n")[0])
    parser.add_argument("--mo2", type=Path, help="folder of Mod Organizer: (re)build the index")
    parser.add_argument("--profile", default="Default")
    parser.add_argument("--index", type=Path, default=DEFAULT_INDEX)
    parser.add_argument("--find", metavar="WORDS", help="search names and comments")
    parser.add_argument("--script", default="", help="only in this script")
    parser.add_argument("--limit", type=int, default=30)
    args = parser.parse_args(argv)
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(encoding="utf-8")
    if args.mo2 is None and args.find is None and not args.script:
        parser.error("give --mo2 to build the index, or --find to search it")
    if args.mo2 is not None:
        built = build_index(args.mo2, args.profile)
        save(built, args.index)
        print(f"{len(built)} functions of {len({e.script for e in built})} scripts: {args.index}")
    elif not args.index.is_file():
        parser.error(f"no index at {args.index}: build it with --mo2 <folder of Mod Organizer>")
    if args.find is not None or args.script:
        entries = load(args.index)
        hits = find(entries, args.find or "", args.script)
        named = any(
            word in e.name.lower() for e in hits for word in (args.find or "").lower().split()
        )
        if args.find and not named:  # nothing, or only a chance word in some comment
            near = [e for e in close(entries, args.find, args.script) if e not in hits][:10]
            if near:
                print("no such name, the closest by meaning:")
            hits = near + hits
        print("\n".join(describe(e) for e in hits[: args.limit]))
        if len(hits) > args.limit:
            print(f"… and {len(hits) - args.limit} more (--limit)")
        elif not hits:
            print("nothing found")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
