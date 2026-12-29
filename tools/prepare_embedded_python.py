"""Stage an isolated CPython 3.13 + SPF Data/SKSE/Plugins/SkyrimPythonFramework layout.

Can prepare from a downloaded Windows embeddable CPython 3.13 archive/directory OR
validate and inspect an existing staged `SkyrimPythonFramework/python` runtime folder.
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
import urllib.request
import zipfile
from pathlib import Path

EMBED_VERSION = "3.13.5"
EMBED_URL = (
    f"https://www.python.org/ftp/python/{EMBED_VERSION}/python-{EMBED_VERSION}-embed-amd64.zip"
)
EMBED_SHA256 = "7d2650fd9d1b9d002d4a315d5f354247fd6a44f30517c7ef577b08f57a0fb6d9"


def _repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def download_embed(cache_dir: Path) -> Path:
    """Download the pinned embeddable CPython zip (cached) and verify its SHA-256."""
    cache_dir.mkdir(parents=True, exist_ok=True)
    dst = cache_dir / f"python-{EMBED_VERSION}-embed-amd64.zip"
    if not dst.is_file():
        tmp = dst.with_suffix(".part")
        with urllib.request.urlopen(EMBED_URL, timeout=120) as resp, tmp.open("wb") as out:  # noqa: S310
            shutil.copyfileobj(resp, out)
        tmp.replace(dst)
    digest = hashlib.sha256(dst.read_bytes()).hexdigest()
    if digest != EMBED_SHA256:
        dst.unlink()
        raise RuntimeError(f"SHA-256 mismatch for {dst.name}: {digest}")
    return dst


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

    # Unpack the stdlib archive into Lib/ (no archive-inside-archive in the mod package:
    # Nexus quarantines those). Sourceless .pyc files import fine from a plain folder.
    lib_dir = dest_python_dir / "Lib"
    for stdlib_zip in dest_python_dir.glob("python3*.zip"):
        lib_dir.mkdir(exist_ok=True)
        with zipfile.ZipFile(stdlib_zip, "r") as zf:
            zf.extractall(lib_dir)
        stdlib_zip.unlink()

    # The game embeds python313.dll; the console launchers are not needed.
    for exe in ("python.exe", "pythonw.exe"):
        (dest_python_dir / exe).unlink(missing_ok=True)


# The others in examples/ and python/examples/ are for developers: they take hotkeys.
RELEASE_EXAMPLES = ("auto_heal", "starter_spells")


def _copy_tree_clean(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))


def stage_spf_layout(
    target_spf_dir: Path,
    embed_source: Path | None = None,
    *,
    with_examples: bool = False,
    scripts_dir: Path | None = None,
) -> dict[str, str | bool]:
    """Build Data/SKSE/Plugins/SkyrimPythonFramework layout using pathlib.Path."""
    root = _repo_root()
    target_spf_dir.mkdir(parents=True, exist_ok=True)

    python_dir = target_spf_dir / "python"
    lib_dir = target_spf_dir / "lib"
    # Modules live in Data/PythonScripts; target_spf_dir is Data/SKSE/Plugins/SkyrimPythonFramework.
    if scripts_dir is None:
        scripts_dir = target_spf_dir.parent.parent.parent / "PythonScripts"
    storage_dir = target_spf_dir / "storage"

    if embed_source is not None:
        _extract_embed_archive(embed_source, python_dir)

    _copy_tree_clean(root / "python" / "spf", lib_dir / "spf")
    scripts_dir.mkdir(parents=True, exist_ok=True)
    storage_dir.mkdir(parents=True, exist_ok=True)

    if with_examples:
        for examples_dir in (root / "python" / "examples", root / "examples"):
            if not examples_dir.is_dir():
                continue
            for name in RELEASE_EXAMPLES:
                if (examples_dir / name / "spf_module.json").is_file():
                    _copy_tree_clean(examples_dir / name, scripts_dir / name)

    has_dll = (python_dir / "python313.dll").is_file()
    has_pth = any(python_dir.glob("python*._pth"))
    return {
        "spf_dir": str(target_spf_dir),
        "scripts_dir": str(scripts_dir),
        "python_dir": str(python_dir),
        "has_python313_dll": has_dll,
        "has_blocking_pth": has_pth,
        "lib_spf_staged": (lib_dir / "spf" / "__init__.py").is_file(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Prepare Data/SKSE/Plugins/SkyrimPythonFramework with CPython 3.13 and SPF SDK."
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
    parser.add_argument(
        "--download-python",
        action="store_true",
        help=f"Download the pinned CPython {EMBED_VERSION} embeddable zip (to build/) and stage it",
    )
    args = parser.parse_args(argv)
    if args.download_python and args.embed_python is None:
        args.embed_python = download_embed(_repo_root() / "build" / "python_embed")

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
