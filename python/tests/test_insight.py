"""`spf.insight`, `find_sound_files` and the action `spf_inspect`."""

from __future__ import annotations

import asyncio
import struct
from types import SimpleNamespace

import pytest

import spf
from spf import _agent_tools, insight, sound_files

INSPECT = _agent_tools.ACTIONS["spf_inspect"]
NPC, CHEST, LEVER = 0x501, 0x701, 0x702


def ref(form_id: int, name: str, x: float = 0.0, **more) -> dict:
    pos = {"x": x, "y": 0.0, "z": 0.0}
    return {"form_id": form_id, "name": name, "plugin": "Skyrim.esm", "pos": pos, **more}


@pytest.fixture
def game(isolated_spf_runtime):
    mock = isolated_spf_runtime
    mock.session["in_game"] = True
    pos = {"x": 0.0, "y": 0.0, "z": 0.0}
    mock.player = {"form_id": 0x14, "name": "P", "health": 1.0, "max_health": 1.0, "pos": pos}
    mock.player["angle"] = pos
    return mock


def ask(**args):
    return asyncio.run(INSPECT(None, args))  # type: ignore[arg-type]


def test_origin_tells_who_wins_and_what_was_swapped(game) -> None:
    game.origins[CHEST] = {
        "form": ref(CHEST, "Chest"),
        "plugins": ["Skyrim.esm", "USSEP.esp", "Towns.esp"],
        "base": {"form_id": 5, "plugin": "New.esp", "model": "clutter/new.nif"},
        "base_plugins": ["New.esp"],
        "swapped_from": {"form_id": 4, "plugin": "Skyrim.esm", "editor_id": "OldChest"},
        "knows_swaps": True,
    }
    found = spf.get_origin(CHEST)
    assert found is not None and (found.placed_by, found.winner) == ("Skyrim.esm", "Towns.esp")
    text = str(found)
    assert "from Skyrim.esm, then USSEP.esp, Towns.esp wins" in text
    assert "base: new.nif 0x5 [New.esp]" in text and "was OldChest 0x4" in text
    assert spf.get_origin(0x999) is None
    game.origins[6] = {"form": ref(6, "Stool"), "plugins": ["AI.esp"]}  # the first is forgotten
    assert "from Skyrim.esm, AI.esp wins" in str(spf.get_origin(6))
    game.origins[7] = {"form": ref(7, "Dropped"), "plugins": []}
    assert "made while playing" in str(spf.get_origin(7))


def test_links(game) -> None:
    game.links[CHEST] = {
        "ref": ref(CHEST, "Chest", is_disabled=True),
        "enable_parent": {"ref": ref(9, "Marker"), "is_opposite": True},
        "linked": [{"keyword": {"form_id": 3, "editor_id": "LinkWork"}, "ref": ref(8, "Bench")}],
        "activate_parents": [{"ref": ref(LEVER, "Lever"), "delay": 1.5}],
        "leads_to": ref(11, "Door", cell="Inn"),
        "scripts": ["A"],
        "base_scripts": ["A", "STATIC", "B"],
        "aliases": [{"quest": ref(12, "Quest"), "alias": "Box", "is_running": False}],
    }
    text = str(spf.get_links(CHEST))
    for part in (
        "Chest 0x701 [Skyrim.esm], disabled",
        "there only while it is disabled: Marker",
        "linked to: Bench 0x8 [Skyrim.esm] (LinkWork)",
        "activated by: Lever 0x702 [Skyrim.esm] after 1.5 s",
        "in Inn",
        "scripts: A, B",
        "alias Box of Quest 0xC [Skyrim.esm], which does not run",
    ):
        assert part in text
    game.links[8] = {"ref": ref(8, "Bench")}
    assert "tied to nothing" in str(spf.get_links(8))


def test_navmesh_and_where_the_way_breaks(game, monkeypatch) -> None:
    point = {"x": 100.0, "y": 0.0, "z": 0.0}
    game.navmesh_facts = {"meshes": 1, "triangles": 20, "water_triangles": 3, "waters": [point]}
    text = str(spf.describe_navmesh((0, 0, 0), 500))
    assert "20 triangles in 1 meshes" in text and "water: 3, the nearest 100 east" in text
    game.navmesh_facts = {}
    assert "nobody can walk" in str(spf.describe_navmesh((0, 0, 0), 500))
    assert "one can walk there, 100" in spf.describe_way((0, 0, 0), (100, 0, 0))
    game.nav_path = {"reachable": False, "note": "no way", "points": [point]}
    monkeypatch.setattr(insight, "cast_ray", lambda *_: None)
    text = spf.describe_way((0, 0, 0), (100, 200, 0))
    assert "as far as (100, 0, 0)" in text and "200 north" in text and "has a gap" in text
    wall = SimpleNamespace(ref_id=CHEST)
    game.origins[CHEST] = {"form": ref(CHEST, "Chest"), "plugins": ["Skyrim.esm"]}
    monkeypatch.setattr(insight, "cast_ray", lambda *_: wall)
    assert "Chest 0x701 [Skyrim.esm] is in between" in spf.describe_way((0, 0, 0), (100, 200, 0))


def test_senses(game, monkeypatch) -> None:
    east = {"x": 300.0, "y": 0.0, "z": 0.0}
    game.actors[NPC] = {"form_id": NPC, "name": "Guard", "pos": east}  # faces north
    game.actors[NPC]["angle"] = {"x": 0.0, "y": 0.0, "z": 0.0}
    game.detection_levels[(NPC, 0x14)] = 20
    view = spf.get_view(NPC)
    assert view is not None and view.angle == pytest.approx(90.0) and view.is_in_cone
    assert str(view).startswith("Guard 0x501: sees, detection 20, 300 away, 90 degrees")
    game.line_of_sight[(NPC, 0x14)] = False
    hit = SimpleNamespace(ref_id=0, pos=spf.Vec3(1.0, 0.0, 0.0))
    monkeypatch.setattr(insight, "cast_ray", lambda *_: hit)
    assert "hears or feels" in str(spf.get_view(NPC)) and "behind the ground" in str(
        spf.get_view(NPC)
    )
    assert spf.get_view(0x999) is None
    game.nearby_refs = [{"form_id": NPC, "name": "Guard", "is_actor": True, "distance": 300.0}]
    text = ask(what="senses").text
    assert "what they notice" in text and "Guard 0x501" in text


def _archive(folder: bytes, names: list[bytes]) -> bytes:
    text = b"".join(n + b"\0" for n in names)
    folders = struct.pack("<QIIQ", 1, len(names), 0, 0)
    block = bytes([len(folder) + 1]) + folder + b"\0" + b"\0" * 16 * len(names)
    head = struct.pack("<4s8I", b"BSA\0", 105, 36, 3, 1, len(names), len(folder) + 1, len(text), 0)
    return head + folders + block + text


def test_files_of_sounds(game, monkeypatch, tmp_path) -> None:
    monkeypatch.setattr(sound_files, "_files", {})
    monkeypatch.setattr(sound_files, "_ready", False)
    (tmp_path / "a.bsa").write_bytes(_archive(b"sound\\fx\\fire", [b"burn.wav", b"readme.txt"]))
    (tmp_path / "broken.bsa").write_bytes(b"BSA\0" + b"\x01" * 60)
    loose = tmp_path / "Sound" / "FX"
    loose.mkdir(parents=True)
    (loose / "Drip.xwm").write_bytes(b"")
    key = sound_files._key
    keys = (key("sound\\fx\\fire", "burn"), key("fx", "drip"), (1, 2))
    sounds = [SimpleNamespace(file_hash=k) for k in keys]

    async def now(*_a, **_k) -> None:
        return None

    monkeypatch.setattr(sound_files, "sleep", now)
    found = asyncio.run(spf.find_sound_files(sounds, data=tmp_path))  # type: ignore[arg-type]
    assert found == ["sound\\fx\\fire\\burn.wav", "sound\\fx\\drip.xwm", ""]


def test_sources(game, monkeypatch) -> None:
    lamp = {"pos": {"x": 50.0, "y": 0.0, "z": 0.0}, "radius": 256.0, "color": [255, 128, 0]}
    lamp |= {"fade": 1.5, "shadow": "omni", "flickers": True, "is_negative": False, "is_on": True}
    fire = {"form_id": 0x33, "plugin": "Skyrim.esm", "editor_id": "FireLoop"}
    game.sources = {
        "lights": [{**lamp, "ref": ref(2, "Far", 900.0), "pos": {"x": 900.0, "y": 0, "z": 0}}]
        + [{**lamp, "ref": ref(1, "Candle", 50.0)}],
        "sounds": [{"ref": ref(3, "Campfire", 80.0), "sound": fire}],
    }
    sound = {"name": "FireLoop", "category": "", "descriptor_id": 0x33, "distance": 80.0}
    sound |= {"pos": {"x": 85.0, "y": 0.0, "z": 0.0}, "volume": 1.0, "duration": 0.0, "age": 1.0}
    game.recent_sounds = [{**sound, "is_playing": True, "file_hash": (7, 8)}]
    monkeypatch.setattr(sound_files, "_files", {(7, 8): "sound\\fx\\fire.wav"})
    monkeypatch.setattr(sound_files, "_ready", True)
    text = ask(what="sources", limit=1).text
    assert "50 east: Candle 0x1 [Skyrim.esm]: radius 256, #FF8000, strength 1.5, omni" in text
    assert "1 more; raise `limit`" in text
    assert "FireLoop 0x33, from Campfire 0x3 [Skyrim.esm], sound\\fx\\fire.wav" in text


def test_the_action_refuses_what_makes_no_sense(game) -> None:
    assert not ask(what="origin").ok and not ask(what="links", target="1, 2, 3").ok
    assert not ask(what="colour").ok
    assert not ask(what="origin", target="0x999").ok
