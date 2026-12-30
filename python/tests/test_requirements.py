"""Mods a script uses but does not name in its manifest."""

from __future__ import annotations

import json

import pytest

from spf import extenders
from spf._requirements import unlisted_mods, warnings
from spf.hot_reload import ModuleManager
from spf.types import ModuleManifest

PO3 = "powerofthree's Papyrus Extender"


def _check(folder, code: str, *mods: str) -> dict:
    (folder / "main.py").write_text(code, encoding="utf-8")
    manifest = ModuleManifest.from_dict({"id": "m", "uses_mods": [{"name": m} for m in mods]})
    return unlisted_mods(folder, manifest)


@pytest.mark.parametrize(
    ("code", "found"),
    [
        ('import spf\nspf.papyrus.script("StorageUtil")', {"PapyrusUtil": ["StorageUtil"]}),
        ('NAME = "PO3_SKSEFunctions"', {PO3: ["PO3_SKSEFunctions"]}),
        ("import spf\nspf.choose([])", {"UIExtensions": ["spf.choose"]}),
        ("from spf import launch_arrow", {PO3: ["spf.launch_arrow"]}),
        ('KIND = ("Some Mod.esp", 0x800)', {"": ["Some Mod.esp"]}),
        ('KIND = ("Skyrim.esm", 0x800)', {}),
        ('import spf\nspf.papyrus.script("Input")', {}),  # SKSE is always there
        ("import random\nrandom.choose([])", {}),
        ("def broken(:", {}),
    ],
)
def test_what_the_code_tells(tmp_path, code, found) -> None:
    assert _check(tmp_path, code) == found


def test_named_mods_are_not_reported(tmp_path) -> None:
    code = 'A = ["PO3_SKSEFunctions", "StorageUtil", "NiOverride", "Some Mod.esp"]'
    names = ("Papyrus Extender (PO3)", "PapyrusUtil SE - Scripting Utility", "RaceMenu")
    assert _check(tmp_path, code, *names) == {}
    assert list(_check(tmp_path, code, "RaceMenu")) == [PO3, "PapyrusUtil"]


def test_every_extender_function_names_its_mod() -> None:
    assert set(extenders.NEEDS) == set(extenders.__all__)
    for name, mod in extenders.NEEDS.items():
        assert mod in " ".join(getattr(extenders, name).__doc__.split())


def test_loading_warns_and_goes_on(tmp_path, isolated_spf_runtime, monkeypatch) -> None:
    lines = []
    monkeypatch.setattr("spf.hot_reload.module_log.record", lambda *line: lines.append(line))
    folder = tmp_path / "m"
    folder.mkdir()
    (folder / "main.py").write_text('CLASS = "JMap"\n', encoding="utf-8")
    data = {"id": "m", "name": "M", "version": "1", "entry": "main.py"}
    manifest = ModuleManifest.from_dict(data)
    (folder / "spf_module.json").write_text(json.dumps(data), encoding="utf-8")
    manager = ModuleManager(tmp_path)
    assert manager.load_module(folder, manifest)
    assert [text for _, kind, text in lines if kind == "warn"] == warnings(folder, manifest)
    assert "JContainers (JMap)" in lines[-1][2]
    manager.unload_module("m")
