"""Package and optionally deploy a Mod Organizer 2 mod folder & .zip for SkyrimPythonFramework."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import zipfile
from datetime import UTC, datetime
from pathlib import Path

from tools.build_ai_bundle import MANUAL, stage_ai
from tools.install_skills import stage_skills
from tools.prepare_embedded_python import download_embed, stage_spf_layout

VERSION = "0.2.0"
LICENSE_FILES = ("LICENSE", "THIRD_PARTY_NOTICES.md")
# For people; the AI has its own copy of the manual in ai/docs.
DOCS = (
    "ACTIVITY_DISPATCHER.md",
    "ACTIVITY_DISPATCHER_EN.md",
    "API_REFERENCE.md",
    "ARCHITECTURE.md",
    "CHANGELOG.md",
    "CONNECT_AI.md",
    "CONNECT_AI_EN.md",
    "DEPENDENCIES.md",
    "MOD_DESCRIPTION.md",
    "PAPYRUS.md",
    "PAPYRUS_EN.md",
    "PAPYRUS_EXTENDERS.md",
    "PAPYRUS_INTEGRATION.md",
    "SCRIPTING_GUIDE.md",
    "SCRIPTING_GUIDE_EN.md",
    "THREADING_MODEL.md",
)
# Diaries, plans and audits: only in the repository. A test asks that each document is in one of
# the two lists, so a new one cannot be forgotten.
INTERNAL_DOCS = (
    "AE_1_6_1170_COMPATIBILITY_REPORT.md",
    "AI_ASSISTANT_PLAN.md",
    "API_CAPABILITY_MATRIX.md",
    "AUDIT_2026-12-26.md",
    "DEVELOPMENT_ROADMAP.md",
    "GAMEAPI_AUDIT_REPORT.md",
    "GAME_CONTROL.md",
    "IMPLEMENTATION_STATUS.md",
    "JOURNEY.md",
    "LICENSE_AUDIT.md",
)
READMES = ("README.md", "README_RU.md")  # beside docs/, so that their links work


def _repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(65536):
            digest.update(chunk)
    return digest.hexdigest()


def _render_meta_ini() -> str:
    return (
        "[General]\n"
        "modid=0\n"
        f"version={VERSION}\n"
        f"newestVersion={VERSION}\n"
        'category="0,"\n'
        "comments=The Elder Python Scrolls (SPF) - Embedded CPython 3.13 Runtime & Scripting SDK\n"
        "notes=\n"
        "[installedFiles]\n"
        "size=0\n"
    )


def ini_differences(mine: Path, released: Path) -> list[str]:
    """Settings of a kept INI that a player with the release will not have."""

    def read(path: Path) -> dict[str, str]:
        rows = re.findall(r"(?m)^\s*(\w+)\s*=[ \t]*(.*?)\s*$", path.read_text(encoding="utf-8"))
        return dict(rows)

    here, there = read(mine), read(released)
    return [
        f"{key}: here {here.get(key, '-')}, in the release {there.get(key, '-')}"
        for key in sorted(here.keys() | there.keys())
        if here.get(key) != there.get(key)
    ]


def stage_docs(spf_dir: Path) -> int:
    """All documents for people, into a release or straight into an installed mod."""
    root = _repo_root()
    wanted = [(root / "docs" / name, spf_dir / "docs" / name) for name in DOCS]
    wanted.append((root / "AI_SETUP.md", spf_dir / "docs" / "AI_SETUP.md"))
    wanted += [(root / name, spf_dir / name) for name in (*READMES, *LICENSE_FILES)]
    if (spf_dir / "ai" / "docs").is_dir():  # the copy of the AI assistant
        wanted += [(root / "docs" / name, spf_dir / "ai" / "docs" / name) for name in MANUAL]
    (spf_dir / "docs").mkdir(parents=True, exist_ok=True)
    found = [(src, dst) for src, dst in wanted if src.is_file()]
    for src, dst in found:
        shutil.copy2(src, dst)
    return len(found)


def deploy_to_mo2_mod(
    stage_dir: Path,
    mod_dir: Path,
    *,
    python_home: str | None = None,
    scripts_dir: str | None = None,
    use_vfs_scripts_dir: bool = False,
    overwrite_ini: bool = False,
) -> dict[str, object]:
    """Deploy staged SPF artifacts into a live MO2 mod folder cleanly.

    An INI that is there keeps the settings of the user, unless `overwrite_ini`.
    """
    mod_dir = Path(mod_dir)
    stage_dir = Path(stage_dir)
    mod_dir.mkdir(parents=True, exist_ok=True)

    dst_skse = mod_dir / "SKSE" / "Plugins"
    dst_spf = dst_skse / "SkyrimPythonFramework"
    dst_scripts = mod_dir / "PythonScripts"
    dst_src_scripts = mod_dir / "Source" / "Scripts"
    dst_skse.mkdir(parents=True, exist_ok=True)
    dst_spf.mkdir(parents=True, exist_ok=True)
    dst_src_scripts.mkdir(parents=True, exist_ok=True)

    src_skse = stage_dir / "SKSE" / "Plugins"
    src_spf = src_skse / "SkyrimPythonFramework"

    shutil.copy2(src_skse / "SkyrimPythonFramework.dll", dst_skse / "SkyrimPythonFramework.dll")
    shutil.copy2(
        src_spf / "SkyrimPythonFrameworkCore.dll", dst_spf / "SkyrimPythonFrameworkCore.dll"
    )

    for name in (*LICENSE_FILES, *READMES):
        if (src_spf / name).is_file():
            shutil.copy2(src_spf / name, dst_spf / name)

    dst_ini = dst_skse / "SkyrimPythonFramework.ini"
    ini_kept = dst_ini.is_file() and not overwrite_ini
    if not ini_kept:
        shutil.copy2(src_skse / "SkyrimPythonFramework.ini", dst_ini)
    ini_text = dst_ini.read_text(encoding="utf-8")
    if python_home is not None:
        ini_text = re.sub(
            r"(?m)^python_home\s*=.*$",
            lambda _match: f"python_home = {python_home}",
            ini_text,
            count=1,
        )
    # Default (empty INI value) is Data/PythonScripts through the MO2 VFS; only an explicit
    # scripts_dir is written. use_vfs_scripts_dir is kept for old callers.
    del use_vfs_scripts_dir
    target_scripts_dir = scripts_dir
    if target_scripts_dir is not None:
        ini_text = re.sub(
            r"(?m)^scripts_dir\s*=.*$",
            lambda _match: f"scripts_dir = {target_scripts_dir}",
            ini_text,
            count=1,
        )
    dst_ini.write_text(ini_text, encoding="utf-8")

    # Replace lib/spf cleanly while preserving user modules in PythonScripts/.
    dst_lib_spf = dst_spf / "lib" / "spf"
    if dst_lib_spf.exists():
        shutil.rmtree(dst_lib_spf)
    shutil.copytree(src_spf / "lib" / "spf", dst_lib_spf)

    if (src_spf / "ai").is_dir():
        shutil.copytree(src_spf / "ai", dst_spf / "ai", dirs_exist_ok=True)

    for name in ("skills", "docs", "lang"):  # nothing of an older version stays
        if (src_spf / name).is_dir():
            if (dst_spf / name).exists():
                shutil.rmtree(dst_spf / name)
            shutil.copytree(src_spf / name, dst_spf / name)

    src_python = src_spf / "python"
    if src_python.is_dir():
        shutil.copytree(src_python, dst_spf / "python", dirs_exist_ok=True)

    src_scripts = stage_dir / "PythonScripts"
    if src_scripts.is_dir():
        dst_scripts.mkdir(parents=True, exist_ok=True)
        for entry in src_scripts.iterdir():
            # One that is there may be switched on or changed by the user.
            if entry.is_dir() and not (dst_scripts / entry.name).exists():
                shutil.copytree(entry, dst_scripts / entry.name)

    src_psc = stage_dir / "Source" / "Scripts" / "SPF_Bridge.psc"
    if src_psc.is_file():
        shutil.copy2(src_psc, dst_src_scripts / src_psc.name)

    src_pex = stage_dir / "Scripts" / "SPF_Bridge.pex"
    if src_pex.is_file():
        (mod_dir / "Scripts").mkdir(parents=True, exist_ok=True)
        shutil.copy2(src_pex, mod_dir / "Scripts" / src_pex.name)

    src_manifest = stage_dir / "manifest.json"
    if src_manifest.is_file():
        shutil.copy2(src_manifest, mod_dir / "manifest.json")

    meta_ini = mod_dir / "meta.ini"
    if not meta_ini.is_file():
        meta_ini.write_text(_render_meta_ini(), encoding="utf-8")

    return {
        "deployed_mod_dir": str(mod_dir),
        "deployed_ini": str(dst_ini),
        "ini_kept": ini_kept,
        "ini_differs": ini_differences(dst_ini, src_skse / "SkyrimPythonFramework.ini"),
        "python_home": python_home or "",
        "scripts_dir": target_scripts_dir or "",
        "meta_ini_created": meta_ini.is_file(),
    }


def build_release_package(
    *,
    output_root: Path | None = None,
    embed_python: Path | None = None,
    with_examples: bool = False,
) -> dict[str, object]:
    """Assemble MO2-compatible folder, zip archive, and SHA-256 manifest.json."""
    root = _repo_root()
    build_release = root / "build" / "Release"
    proxy_dll = build_release / "SkyrimPythonFramework.dll"
    core_dll = build_release / "SkyrimPythonFramework" / "SkyrimPythonFrameworkCore.dll"
    ini_file = root / "config" / "SkyrimPythonFramework.ini"
    psc_file = root / "data" / "Source" / "Scripts" / "SPF_Bridge.psc"
    pex_file = root / "data" / "Scripts" / "SPF_Bridge.pex"

    if not proxy_dll.is_file():
        raise FileNotFoundError(f"Missing Release proxy DLL: {proxy_dll}")
    if not core_dll.is_file():
        raise FileNotFoundError(f"Missing Release core DLL: {core_dll}")

    dist_base = output_root or (root / "dist")
    package_name = f"TheElderPythonScrolls-{VERSION}"
    stage_dir = dist_base / package_name
    zip_path = dist_base / f"{package_name}.zip"

    if stage_dir.exists():
        shutil.rmtree(stage_dir)

    skse_plugins = stage_dir / "SKSE" / "Plugins"
    spf_dir = skse_plugins / "SkyrimPythonFramework"
    source_scripts = stage_dir / "Source" / "Scripts"
    skse_plugins.mkdir(parents=True, exist_ok=True)
    source_scripts.mkdir(parents=True, exist_ok=True)

    shutil.copy2(proxy_dll, skse_plugins / proxy_dll.name)
    shutil.copy2(ini_file, skse_plugins / ini_file.name)
    stage_spf_layout(spf_dir, embed_python, with_examples=with_examples)
    shutil.copy2(core_dll, spf_dir / core_dll.name)
    if not stage_ai(spf_dir / "ai", embed_python):
        print("WARNING: no python.exe for the AI assistant: pass --embed-python")
    if (root / "skills").is_dir():
        stage_skills(spf_dir / "skills", root / "skills")
        shutil.copy2(root / "skills" / "README.md", spf_dir / "skills" / "README.md")
    stage_docs(spf_dir)
    if (root / "lang").is_dir():
        shutil.copytree(root / "lang", spf_dir / "lang", dirs_exist_ok=True)
    # Examples ship disabled: installing SPF as a dependency
    # must not change gameplay. Users enable them in the Control Center or the manifest.
    for manifest_file in (stage_dir / "PythonScripts").glob("*/spf_module.json"):
        data = json.loads(manifest_file.read_text(encoding="utf-8"))
        if data.get("enabled", True):
            data["enabled"] = False
            manifest_file.write_text(
                json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
            )
    if psc_file.is_file():
        shutil.copy2(psc_file, source_scripts / psc_file.name)
    if pex_file.is_file():
        (stage_dir / "Scripts").mkdir(parents=True, exist_ok=True)
        shutil.copy2(pex_file, stage_dir / "Scripts" / pex_file.name)
    else:
        print(
            f"WARNING: {pex_file} missing - CallPython from Papyrus needs a compiled SPF_Bridge.pex"
        )

    files_manifest: list[dict[str, object]] = []
    total_bytes = 0
    for file_path in sorted(stage_dir.rglob("*")):
        if not file_path.is_file():
            continue
        rel = file_path.relative_to(stage_dir).as_posix()
        size = file_path.stat().st_size
        total_bytes += size
        files_manifest.append(
            {
                "path": rel,
                "size": size,
                "sha256": _sha256_file(file_path),
            }
        )

    manifest_obj = {
        "name": "SkyrimPythonFramework",
        "version": VERSION,
        "built_at_utc": datetime.now(UTC).isoformat(),
        "with_examples": with_examples,
        "embedded_python_staged": (spf_dir / "python" / "python313.dll").is_file(),
        "file_count": len(files_manifest),
        "total_bytes": total_bytes,
        "files": files_manifest,
    }
    manifest_path = stage_dir / "manifest.json"
    manifest_path.write_text(
        json.dumps(manifest_obj, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    if zip_path.exists():
        zip_path.unlink()
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for file_path in sorted(stage_dir.rglob("*")):
            if file_path.is_file():
                zf.write(file_path, arcname=file_path.relative_to(stage_dir).as_posix())

    return {
        "stage_dir": str(stage_dir),
        "zip_path": str(zip_path),
        "zip_size": zip_path.stat().st_size,
        "file_count": manifest_obj["file_count"],
        "total_bytes": total_bytes,
        "manifest_path": str(manifest_path),
    }


def build_source_archive(*, output_root: Path | None = None, ref: str = "HEAD") -> Path:
    """Zip the committed source tree (``git archive``): no build output, caches or secrets."""
    root = _repo_root()
    dist_base = output_root or (root / "dist")
    dist_base.mkdir(parents=True, exist_ok=True)
    out = dist_base / f"TheElderPythonScrolls-{VERSION}-source.zip"
    out.unlink(missing_ok=True)
    subprocess.run(
        [
            "git",
            "archive",
            "--format=zip",
            f"--prefix=TheElderPythonScrolls-{VERSION}-source/",
            "-o",
            str(out),
            ref,
        ],
        cwd=root,
        check=True,
    )
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build and optionally deploy an MO2-ready SkyrimPythonFramework release."
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=None,
        help="Destination dist/ folder (default: repo dist/)",
    )
    parser.add_argument(
        "--embed-python",
        type=Path,
        default=None,
        help="Optional path to Windows embeddable Python 3.13 zip or directory",
    )
    parser.add_argument(
        "--download-python",
        action="store_true",
        help="Download the pinned embeddable CPython (SHA-256 checked) and bundle it unpacked",
    )
    parser.add_argument(
        "--with-examples",
        action="store_true",
        help="Put the example scripts into PythonScripts/, switched off (default: no scripts)",
    )
    parser.add_argument(
        "--deploy-mod-dir",
        type=Path,
        default=None,
        help="Optional target MO2 mod directory to deploy staged files into",
    )
    parser.add_argument(
        "--python-home",
        type=str,
        default=None,
        help="Optional python_home path written to deployed SkyrimPythonFramework.ini",
    )
    parser.add_argument(
        "--scripts-dir",
        type=str,
        default=None,
        help="Optional real scripts_dir path written to deployed SkyrimPythonFramework.ini",
    )
    parser.add_argument(
        "--use-vfs-scripts-dir",
        action="store_true",
        help="Leave scripts_dir empty on deploy (use Data/ VFS path instead of MO2 real path)",
    )
    parser.add_argument(
        "--source",
        action="store_true",
        help="Also write the source archive (git archive of HEAD) next to the release zip",
    )
    parser.add_argument(
        "--overwrite-ini",
        action="store_true",
        help="On deploy replace an existing SkyrimPythonFramework.ini (default: keep it)",
    )
    parser.add_argument(
        "--docs-only",
        type=Path,
        default=None,
        metavar="DIR",
        help="Only copy the documents into this SKSE/Plugins/SkyrimPythonFramework folder",
    )
    args = parser.parse_args(argv)
    if args.docs_only is not None:
        print(f"documents: {stage_docs(args.docs_only)} -> {args.docs_only}")
        return 0
    if args.download_python and args.embed_python is None:
        args.embed_python = download_embed(_repo_root() / "build" / "python_embed")

    summary = build_release_package(
        output_root=args.output,
        embed_python=args.embed_python,
        with_examples=args.with_examples,
    )
    for k, v in summary.items():
        print(f"{k}: {v}")
    if args.source:
        print(f"source_zip: {build_source_archive(output_root=args.output)}")

    if args.deploy_mod_dir is not None:
        deploy_info = deploy_to_mo2_mod(
            Path(str(summary["stage_dir"])),
            args.deploy_mod_dir,
            python_home=args.python_home,
            scripts_dir=args.scripts_dir,
            use_vfs_scripts_dir=args.use_vfs_scripts_dir,
            overwrite_ini=args.overwrite_ini,
        )
        for k, v in deploy_info.items():
            print(f"{k}: {v}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
