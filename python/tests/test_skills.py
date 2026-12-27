from __future__ import annotations

import re

from tools.install_skills import NAMES, ROOT, differences, stage_skills

SKILLS = ROOT / "skills"


def test_skills_have_a_head_and_live_links() -> None:
    for name in NAMES:
        text = (SKILLS / name / "SKILL.md").read_text(encoding="utf-8")
        head = text.split("---")[1]
        assert f"name: {name}\n" in head
        assert len(re.search(r"description: (.+)", head)[1]) <= 1024
        for page in (SKILLS / name).rglob("*.md"):
            for link in re.findall(r"\]\(([^)#]+)\)", page.read_text(encoding="utf-8")):
                assert (page.parent / link).is_file(), f"{page.name}: {link}"


def test_functions_named_in_the_skills_exist() -> None:
    import spf
    from spf import player

    for page in (SKILLS / "skyrim-control").rglob("*"):
        if page.suffix not in (".md", ".py"):
            continue
        text = page.read_text(encoding="utf-8")
        for name in re.findall(r"\bspf\.([a-z]\w+)\(", text):
            assert hasattr(spf, name), f"{page.name}: spf.{name}"
        for name in re.findall(r"\bpl\.([a-z]\w+)", text):
            assert hasattr(player, name), f"{page.name}: player.{name}"


def test_install_keeps_local_settings_and_ships_none(tmp_path) -> None:
    stage_skills(tmp_path)
    assert differences(tmp_path) == []
    assert not list(tmp_path.rglob("local.json"))
    local = tmp_path / "skyrim-mod-testing" / "local.json"
    local.write_text("{}", encoding="utf-8")
    stage_skills(tmp_path)
    assert local.read_text(encoding="utf-8") == "{}"
