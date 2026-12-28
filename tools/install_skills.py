"""Install `skills/` for Claude Code on this computer, and into the SPF mod folder.

    python -m tools.install_skills                    into ~/.claude/skills, with skills_local/,
                                                      and Antigravity's copy when it has one
    python -m tools.install_skills --mod-dir FOLDER   also into a mod folder of Mod Organizer 2
    python -m tools.install_skills --check            is everything up to date (exit code 1: no)

`stage_skills` is what the release package uses: without the settings of this computer.
"""

from __future__ import annotations

import argparse
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NAMES = ("skyrim-control", "skyrim-mod-testing")
LOCAL_FOR = "skyrim-mod-testing"
LOCAL_FILES = ("local.json", "local.md")
IN_MOD = Path("SKSE") / "Plugins" / "SkyrimPythonFramework" / "skills"
SKIP = shutil.ignore_patterns("__pycache__", *LOCAL_FILES)


def stage_skills(target: Path, source: Path = ROOT / "skills") -> None:
    """Replace our skills in `target`; other folders there stay."""
    target.mkdir(parents=True, exist_ok=True)
    for name in NAMES:
        kept = {
            f: (target / name / f).read_bytes()
            for f in LOCAL_FILES
            if (target / name / f).is_file()
        }
        if (target / name).exists():
            shutil.rmtree(target / name)
        shutil.copytree(source / name, target / name, ignore=SKIP)
        for file, data in kept.items():
            (target / name / file).write_bytes(data)


def differences(target: Path, source: Path = ROOT / "skills") -> list[str]:
    found = []
    for name in NAMES:
        for path in (source / name).rglob("*"):
            if not path.is_file() or "__pycache__" in path.parts or path.name in LOCAL_FILES:
                continue
            there = target / path.relative_to(source)
            if not there.is_file() or there.read_bytes() != path.read_bytes():
                found.append(str(there))
    return found


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter
    )
    parser.add_argument("--mod-dir", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    home = Path.home() / ".claude" / "skills"
    homes = [home]
    antigravity = Path.home() / ".gemini" / "config" / "skills"
    if (antigravity / NAMES[0]).is_dir():
        homes.append(antigravity)
    targets = homes + ([args.mod_dir / IN_MOD] if args.mod_dir else [])
    if args.check:
        old = [d for t in targets for d in differences(t)]
        print("\n".join(old) or "up to date")
        return bool(old)
    for target in targets:
        stage_skills(target)
        print("installed:", target)
    for file in LOCAL_FILES:
        if (ROOT / "skills_local" / file).is_file():
            for folder in homes:
                shutil.copy2(ROOT / "skills_local" / file, folder / LOCAL_FOR / file)
    agents = Path.home() / ".claude" / "agents"
    for file in (ROOT / "skills_local" / "agents").glob("*.md"):
        agents.mkdir(parents=True, exist_ok=True)
        shutil.copy2(file, agents / file.name)
        print("installed:", agents / file.name)
    if args.mod_dir:
        shutil.copy2(ROOT / "skills" / "README.md", args.mod_dir / IN_MOD / "README.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
