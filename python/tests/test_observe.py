"""spf.observe: conversions, names, paths and the screenshot round trip."""

from __future__ import annotations

import spf
from spf.events import bus
from spf.types import EventContext

NPC = 0x501


def test_clips_and_nodes(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    assert spf.get_active_clips(NPC) is None and spf.get_node_positions(NPC) is None
    clip = {"node": "Dance", "animation": "dance.hkx", "time": 1.0, "duration": 4.0, "speed": 1.0}
    mock.active_clips[NPC] = [{**clip, "looping": False, "finished": False}]
    clips = spf.get_active_clips(NPC)
    assert clips is not None and clips[0].animation == "dance.hkx" and clips[0].duration == 4.0

    head = {"x": 1.0, "y": 2.0, "z": 3.0}
    mock.node_positions[NPC] = {spf.BODY_NODES["head"]: head, "WEAPON": head}
    assert spf.get_node_positions(NPC) == {"head": spf.Vec3(1.0, 2.0, 3.0)}
    assert set(spf.get_node_positions(NPC, ["head", "WEAPON", "Tail"]) or {}) == {"head", "WEAPON"}
    assert set(spf.get_node_positions(NPC, "WEAPON") or {}) == {"WEAPON"}


def test_sounds(isolated_spf_runtime) -> None:
    sound = {"name": "Mug", "category": "", "descriptor_id": 5, "pos": {"x": 1, "y": 0, "z": 0}}
    sound |= {"volume": 1.0, "duration": 1.0}
    isolated_spf_runtime.recent_sounds = [
        {**sound, "distance": 10.0, "age": 9.0, "is_playing": False},
        {**sound, "distance": 10.0, "age": 9.0, "is_playing": True},
        {**sound, "distance": 900.0, "age": 1.0, "is_playing": False},
    ]
    assert [s.is_playing for s in spf.get_recent_sounds(5, 100) or []] == [True]
    assert len(spf.get_recent_sounds(5) or []) == 2


def test_path_and_navmesh(isolated_spf_runtime) -> None:
    path = spf.find_path((0, 0, 0), spf.Vec3(30.0, 40.0, 0.0))
    assert path is not None and path.reachable and path.length == 50.0
    assert spf.find_path(0x999, (0, 0, 0)) is None
    isolated_spf_runtime.ref_details[7] = {"pos": {"x": 3, "y": 4, "z": 0}}
    path = spf.find_path(7, (0, 0, 0))
    assert path is not None and path.length == 5.0
    isolated_spf_runtime.navmesh = [float(i) for i in range(18)]
    mesh = spf.get_navmesh((0, 0, 0))
    assert mesh is not None and len(mesh) == 2 and mesh[1][2] == spf.Vec3(15.0, 16.0, 17.0)


def test_screenshot(isolated_spf_runtime) -> None:
    def saved(name: str, ok: bool) -> None:
        payload = {"name": name, "ok": ok, "path": f"C:/x/{name}.jpg" if ok else ""}
        bus.dispatch(EventContext.from_dict({"name": "screenshot_saved", "payload": payload}))

    good = spf.spawn_task(spf.take_screenshot("one", 640))
    bad = spf.spawn_task(spf.take_screenshot("two"))
    assert ("request_screenshot", ("one", 640, False)) in isolated_spf_runtime.mutations
    saved("two", False)
    saved("one", True)
    assert good.done and good.result is not None and good.result.name == "one.jpg"
    assert bad.done and bad.result is None
