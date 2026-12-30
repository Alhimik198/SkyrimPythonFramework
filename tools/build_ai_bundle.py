"""Stage `ai/`: the MCP server that AI programs start, with its manual and its own python.exe.

The game copies the folder to %LOCALAPPDATA% together with the Python of the mod (see
`src/Runtime/AgentSetup.cpp`) and makes the extension for Claude Desktop there: an archive inside
the mod's archive would be refused by Nexus.
"""

from __future__ import annotations

import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANUAL = ("API_REFERENCE.md", "SCRIPTING_GUIDE_EN.md")
# The game adds python313.dll and Lib. By ctypes the server asks whether a silent game still runs.
PROGRAM = ("python.exe", "_ctypes.pyd", "libffi-8.dll")


def stage_ai(target: Path, embed_source: Path | None) -> bool:
    """Fill `target`. False when there is no python.exe for it: the assistant then cannot start."""
    if target.exists():
        shutil.rmtree(target)
    (target / "docs").mkdir(parents=True)
    for name in ("server.py", "voice_setup.py", "tools.json"):
        shutil.copy2(ROOT / "ai" / name, target / name)
    for name in MANUAL:
        shutil.copy2(ROOT / "docs" / name, target / "docs" / name)
    python = target / "python"
    python.mkdir()
    # Only the files next to it: no PYTHONHOME, registry or packages of another Python.
    (python / "python313._pth").write_text("Lib\n.\n", encoding="ascii")
    if embed_source is None:
        return False
    if embed_source.is_file():
        with zipfile.ZipFile(embed_source) as archive:
            for name in PROGRAM:
                archive.extract(name, python)
    else:
        for name in PROGRAM:
            if (embed_source / name).is_file():
                shutil.copy2(embed_source / name, python / name)
    return all((python / name).is_file() for name in PROGRAM)
