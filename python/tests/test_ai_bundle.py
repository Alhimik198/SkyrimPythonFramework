"""The small Python of the AI assistant holds all that ai/server.py needs."""

from __future__ import annotations

import sys
import zipfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools.build_ai_bundle import PROGRAM, stage_ai  # noqa: E402


@pytest.mark.parametrize("packed", [True, False])
def test_program_files_are_staged(tmp_path: Path, packed: bool) -> None:
    source = tmp_path / "embed"
    source.mkdir()
    for name in PROGRAM:
        (source / name).write_bytes(b"x")
    if packed:
        archive = tmp_path / "embed.zip"
        with zipfile.ZipFile(archive, "w") as z:
            for name in PROGRAM:
                z.write(source / name, name)
        source = archive
    assert stage_ai(tmp_path / "ai", source)
    assert {"_ctypes.pyd", "libffi-8.dll"} <= {
        p.name for p in (tmp_path / "ai" / "python").iterdir()
    }


def test_a_missing_file_is_told(tmp_path: Path) -> None:
    source = tmp_path / "embed"
    source.mkdir()
    (source / "python.exe").write_bytes(b"x")
    assert not stage_ai(tmp_path / "ai", source)
