"""Saving a script as a mod of its own ."""

from __future__ import annotations

import json
import zipfile
from pathlib import Path

import pytest

from spf import mod_export, runtime_loop
from spf.types import EventContext


def _script(folder: Path) -> Path:
    (folder / "lang").mkdir(parents=True)
    (folder / "__pycache__").mkdir()
    (folder / ".mypy_cache").mkdir()
    (folder / "__pycache__" / "main.cpython-313.pyc").write_bytes(b"x")
    (folder / "main.py").write_text("x = 1\n", encoding="utf-8")
    (folder / "lang" / "ru.json").write_text("{}", encoding="utf-8")
    manifest = {
        "id": folder.name,
        "name": "Small Talk",
        "version": "0.2.1",
        "entry": "main.py",
        "description": "Люди говорят",
        "dependencies": ["helper"],
    }
    (folder / "spf_module.json").write_text(json.dumps(manifest), encoding="utf-8")
    return folder


HOME = "PythonScripts/small_talk"


@pytest.fixture
def manager(tmp_path, isolated_spf_runtime):
    scripts = tmp_path / "PythonScripts"
    _script(scripts / "small_talk")
    runtime_loop.bootstrap(str(scripts))
    yield runtime_loop.get_module_manager()
    runtime_loop.shutdown()


def test_archive_is_ready_for_a_mod_manager(manager, tmp_path, isolated_spf_runtime) -> None:
    out = tmp_path / "Документы" / "SPF_Mods"
    payload = {"module_id": "small_talk", "name": " Мои беседы ", "folder": str(out)}
    event = EventContext("_spf_module_export", "ui", 1, 1, payload)
    assert runtime_loop._handle_control_event(event)
    assert [p.name for p in out.iterdir()] == ["Мои беседы.zip"]
    with zipfile.ZipFile(out / "Мои беседы.zip") as archive:
        assert archive.testzip() is None
        # SKSE beside PythonScripts: Mod Organizer 2 accepts the archive as game data.
        about = "SKSE/Plugins/SkyrimPythonFramework/about/small_talk.txt"
        assert set(archive.namelist()) == {
            f"{HOME}/main.py",
            f"{HOME}/spf_module.json",
            f"{HOME}/lang/ru.json",
            about,
        }
        assert archive.read(f"{HOME}/main.py") == (tmp_path / HOME / "main.py").read_bytes()
        text = archive.read(about).decode("utf-8")
    assert "The Elder Python Scrolls" in text and "the script helper" in text
    state = json.loads(isolated_spf_runtime.published_modules_json)[0]
    assert (state["export_code"], state["export_detail"]) == ("ok", str(out / "Мои беседы.zip"))
    assert "small_talk" in manager.modules


def test_an_older_archive_is_kept(manager, tmp_path) -> None:
    (tmp_path / "Mine.zip").write_bytes(b"old")
    assert manager.save_as_mod("small_talk", tmp_path, "Mine")[1].endswith("Mine (2).zip")
    assert (tmp_path / "Mine.zip").read_bytes() == b"old"


@pytest.mark.parametrize("name", ["", "  ", "a/b", "..", "..\\up", "a:b", "dot.", "NUL"])
def test_names_that_no_file_can_have(manager, tmp_path, name) -> None:
    out = tmp_path / "out"
    assert manager.save_as_mod("small_talk", out, name)[0] == "bad_name"
    assert not out.exists()


def test_a_failed_archive_leaves_nothing(manager, tmp_path, monkeypatch) -> None:
    def broken(*_args):
        raise OSError("disk full")

    monkeypatch.setattr(mod_export, "_about", broken)
    out = tmp_path / "out"
    assert manager.save_as_mod("small_talk", out, "Mine") == ("failed", "disk full")
    assert list(out.iterdir()) == []


@pytest.mark.parametrize(("chosen", "written"), [("Мои", "Мои"), ("", None), (None, "Immersion")])
def test_the_archive_has_the_chosen_group(manager, tmp_path, chosen, written) -> None:
    path = tmp_path / HOME / "spf_module.json"
    data = json.loads(path.read_text(encoding="utf-8")) | {"category": "Immersion"}
    path.write_text(json.dumps(data), encoding="utf-8")
    before = path.read_bytes()
    payload = {"module_id": "small_talk", "name": "Mine", "folder": str(tmp_path / "out")}
    if chosen is not None:
        payload["category"] = chosen
    runtime_loop._handle_control_event(EventContext("_spf_module_export", "ui", 1, 1, payload))
    with zipfile.ZipFile(tmp_path / "out" / "Mine.zip") as archive:
        packed = json.loads(archive.read(f"{HOME}/spf_module.json"))
    assert packed.pop("category", None) == written
    assert packed == {k: v for k, v in data.items() if k != "category"}
    assert path.read_bytes() == before
