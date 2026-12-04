"""Stage an isolated CPython 3.13 + SPF Data/SKSE/Plugins/SkyrimPythonFramework layout.

Can prepare from a downloaded Windows embeddable CPython 3.13 archive/directory OR
validate and inspect an existing staged `SkyrimPythonFramework/python` runtime folder.
"""

from __future__ import annotations

import argparse
import shutil
import sys
import zipfile
from pathlib import Path


def _repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def _extract_embed_archive(source: Path, dest_python_dir: Path) -> None:
    dest_python_dir.mkdir(parents=True, exist_ok=True)
    if source.is_file() and source.suffix.lower() == ".zip":
        with zipfile.ZipFile(source, "r") as zf:
            zf.extractall(dest_python_dir)
    elif source.is_dir():
        for item in source.iterdir():
            target = dest_python_dir / item.name
            if item.is_dir():
                shutil.copytree(item, target, dirs_exist_ok=True)
            else:
                shutil.copy2(item, target)
    else:
        raise FileNotFoundError(f"Unsupported embeddable Python source: {source}")

    # CRITICAL: python313._pth overrides PEP 587 PyConfig search paths in isolated mode.
    for pth_file in dest_python_dir.glob("python*._pth"):
        pth_file.unlink()


def _copy_tree_clean(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))


def stage_spf_layout(
    target_spf_dir: Path,
    embed_source: Path | None = None,
    *,
    with_examples: bool = False,
) -> dict[str, str | bool]:
    """Build Data/SKSE/Plugins/SkyrimPythonFramework layout using pathlib.Path."""
    root = _repo_root()
    target_spf_dir.mkdir(parents=True, exist_ok=True)

    python_dir = target_spf_dir / "python"
    lib_dir = target_spf_dir / "lib"
    scripts_dir = target_spf_dir / "scripts"
    storage_dir = target_spf_dir / "storage"

    if embed_source is not None:
        _extract_embed_archive(embed_source, python_dir)

    _copy_tree_clean(root / "python" / "spf", lib_dir / "spf")
    scripts_dir.mkdir(parents=True, exist_ok=True)
    storage_dir.mkdir(parents=True, exist_ok=True)

    if with_examples:
        examples_dir = root / "python" / "examples"
        for example in examples_dir.iterdir():
            if example.is_dir():
                _copy_tree_clean(example, scripts_dir / example.name)

    has_dll = (python_dir / "python313.dll").is_file()
    has_pth = any(python_dir.glob("python*._pth"))
    return {
        "spf_dir": str(target_spf_dir),
        "python_dir": str(python_dir),
        "has_python313_dll": has_dll,
        "has_blocking_pth": has_pth,
        "lib_spf_staged": (lib_dir / "spf" / "__init__.py").is_file(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Prepare Data/SKSE/Plugins/SkyrimPythonFramework "
            "with CPython 3.13 and SPF SDK."
        )
    )
    parser.add_argument(
        "--target",
        type=Path,
        required=True,
        help=(
            "Destination SPF folder "
            "(e.g. .../Data/SKSE/Plugins/SkyrimPythonFramework or ./dist/SPF)"
        ),
    )
    parser.add_argument(
        "--embed-python",
        type=Path,
        default=None,
        help="Optional path to python-3.13.x-embed-amd64.zip or extracted directory",
    )
    parser.add_argument(
        "--with-examples",
        action="store_true",
        help="Also copy example modules into scripts/",
    )
    args = parser.parse_args(argv)

    result = stage_spf_layout(
        args.target,
        args.embed_python,
        with_examples=args.with_examples,
    )
    for k, v in result.items():
        print(f"{k}: {v}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
