from __future__ import annotations

import json
import zipfile
from pathlib import Path

from tools.package_release import (
    DOCS,
    INTERNAL_DOCS,
    build_release_package,
    deploy_to_mo2_mod,
    stage_docs,
)


def test_every_document_is_shipped_or_named_internal() -> None:
    docs = {p.name for p in (Path(__file__).parents[2] / "docs").glob("*.md")}
    assert docs == {*DOCS, *INTERNAL_DOCS}
    assert not {*DOCS} & {*INTERNAL_DOCS}


def test_documents_alone(tmp_path) -> None:
    assert stage_docs(tmp_path) == len(DOCS) + 5
    assert (tmp_path / "README_RU.md").is_file()
    assert (tmp_path / "docs" / "AI_SETUP.md").is_file()


def test_release_packaging_pipeline_with_fake_dlls(tmp_path, monkeypatch) -> None:
    fake_repo = tmp_path / "repo"
    (fake_repo / "build" / "Release" / "SkyrimPythonFramework").mkdir(parents=True)
    (fake_repo / "config").mkdir(parents=True)
    (fake_repo / "data" / "Source" / "Scripts").mkdir(parents=True)
    (fake_repo / "python" / "spf").mkdir(parents=True)
    (fake_repo / "python" / "examples" / "demo").mkdir(parents=True)
    (fake_repo / "python" / "examples" / "auto_heal").mkdir(parents=True)

    (fake_repo / "build" / "Release" / "SkyrimPythonFramework.dll").write_bytes(b"PROXY_DLL")
    (
        fake_repo / "build" / "Release" / "SkyrimPythonFramework" / "SkyrimPythonFrameworkCore.dll"
    ).write_bytes(b"CORE_DLL")
    (fake_repo / "config" / "SkyrimPythonFramework.ini").write_text(
        "[Runtime]\nenabled = true\npython_home =\n", encoding="utf-8"
    )
    (fake_repo / "data" / "Source" / "Scripts" / "SPF_Bridge.psc").write_text(
        "Scriptname SPF_Bridge Hidden\n", encoding="utf-8"
    )
    (fake_repo / "python" / "spf" / "__init__.py").write_text(
        '__version__ = "0.2.0"\n', encoding="utf-8"
    )
    (fake_repo / "python" / "examples" / "demo" / "main.py").write_text("x = 1\n", encoding="utf-8")
    (fake_repo / "python" / "examples" / "auto_heal" / "spf_module.json").write_text(
        json.dumps({"id": "auto_heal", "enabled": True}), encoding="utf-8"
    )

    (fake_repo / "docs").mkdir()
    (fake_repo / "docs" / "CONNECT_AI_EN.md").write_text("connect", encoding="utf-8")
    (fake_repo / "docs" / "JOURNEY.md").write_text("a diary", encoding="utf-8")
    (fake_repo / "AI_SETUP.md").write_text("setup", encoding="utf-8")
    (fake_repo / "lang").mkdir()
    (fake_repo / "lang" / "ru.json").write_text("new", encoding="utf-8")
    (fake_repo / "LICENSE").write_text("GPL", encoding="utf-8")
    (fake_repo / "THIRD_PARTY_NOTICES.md").write_text("notices", encoding="utf-8")

    embed_src = tmp_path / "embed"
    embed_src.mkdir()
    (embed_src / "python313.dll").write_bytes(b"PY313")
    (embed_src / "python313._pth").write_text("python313.zip\n", encoding="utf-8")

    import tools.package_release as pkg_mod
    import tools.prepare_embedded_python as prep_mod

    monkeypatch.setattr(pkg_mod, "_repo_root", lambda: fake_repo)
    monkeypatch.setattr(prep_mod, "_repo_root", lambda: fake_repo)

    summary = build_release_package(
        output_root=tmp_path / "dist",
        embed_python=embed_src,
        with_examples=True,
    )
    zip_path = tmp_path / "dist" / "TheElderPythonScrolls-0.2.0.zip"
    assert zip_path.is_file()
    assert int(summary["file_count"]) >= 5

    manifest_path = tmp_path / "dist" / "TheElderPythonScrolls-0.2.0" / "manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    assert manifest["embedded_python_staged"] is True

    with zipfile.ZipFile(zip_path, "r") as zf:
        shipped = set(zf.namelist())
        assert "SKSE/Plugins/SkyrimPythonFramework/LICENSE" in shipped
        assert "SKSE/Plugins/SkyrimPythonFramework/THIRD_PARTY_NOTICES.md" in shipped
        docs = "SKSE/Plugins/SkyrimPythonFramework/docs/"
        assert {n for n in shipped if n.startswith(docs)} == {
            docs + "CONNECT_AI_EN.md",
            docs + "AI_SETUP.md",
        }
        assert not any("PythonScripts/demo" in n for n in shipped)
        names = set(zf.namelist())
        assert "SKSE/Plugins/SkyrimPythonFramework.dll" in names
        assert "SKSE/Plugins/SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll" in names
        assert "SKSE/Plugins/SkyrimPythonFramework/python/python313.dll" in names
        assert "SKSE/Plugins/SkyrimPythonFramework/python/python313._pth" not in names
        assert "Source/Scripts/SPF_Bridge.psc" in names

    # Test MO2 mod deployment preserving custom scripts + setting python_home
    mo2_mod = tmp_path / "mo2_mods" / "SkyrimPythonFramework"
    custom_dir = mo2_mod / "PythonScripts" / "user_custom"
    custom_dir.mkdir(parents=True)
    (custom_dir / "main.py").write_text("keep = True\n", encoding="utf-8")

    old_lang = mo2_mod / "SKSE" / "Plugins" / "SkyrimPythonFramework" / "lang" / "ru.json"
    old_lang.parent.mkdir(parents=True)
    old_lang.write_text("old", encoding="utf-8")

    deploy_res = deploy_to_mo2_mod(
        tmp_path / "dist" / "TheElderPythonScrolls-0.2.0",
        mo2_mod,
        python_home=r"C:\Users\Test\Python313",
    )
    assert deploy_res["meta_ini_created"] is True
    assert (custom_dir / "main.py").is_file()
    assert old_lang.read_text(encoding="utf-8") == "new"
    assert "python_home = C:\\Users\\Test\\Python313" in (
        mo2_mod / "SKSE" / "Plugins" / "SkyrimPythonFramework.ini"
    ).read_text(encoding="utf-8")
    # The settings of the user outlive the next deploy
    ini = mo2_mod / "SKSE" / "Plugins" / "SkyrimPythonFramework.ini"
    ini.write_text("mine = 1\n", encoding="utf-8")
    stage = tmp_path / "dist" / "TheElderPythonScrolls-0.2.0"
    kept = deploy_to_mo2_mod(stage, mo2_mod)
    assert kept["ini_kept"] is True
    assert "mine: here 1, in the release -" in kept["ini_differs"]
    assert ini.read_text(encoding="utf-8") == "mine = 1\n"
    assert deploy_to_mo2_mod(stage, mo2_mod, overwrite_ini=True)["ini_kept"] is False
    assert "mine" not in ini.read_text(encoding="utf-8")
    ls_manifest = json.loads(
        (mo2_mod / "PythonScripts" / "auto_heal" / "spf_module.json").read_text(encoding="utf-8")
    )
    assert ls_manifest["enabled"] is False

    # What goes to players by default holds no scripts at all
    build_release_package(output_root=tmp_path / "clean", embed_python=embed_src)
    with zipfile.ZipFile(tmp_path / "clean" / "TheElderPythonScrolls-0.2.0.zip") as zf:
        assert not any(n.startswith("PythonScripts/") for n in zf.namelist())
