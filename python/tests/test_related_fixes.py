"""Regressions: unsubscribing bound methods, behaviour form_types on placed references."""

from __future__ import annotations

from types import SimpleNamespace

import spf
from spf import behaviors
from spf.events import bus
from spf.types import FormDetailsSnapshot

ALCH = 46
REFR = 61


class _Listener:
    def __init__(self) -> None:
        self.hits = 0

    def on_event(self, _ev: object) -> None:
        self.hits += 1


def test_unsubscribe_bound_method() -> None:
    listener = _Listener()
    bus.subscribe("test_bound_unsub", listener.on_event)
    assert bus.unsubscribe(listener.on_event) == 1
    assert "test_bound_unsub" not in bus._listeners


def test_form_details_base_type_defaults_to_form_type() -> None:
    snap = FormDetailsSnapshot.from_dict({"valid": True, "form_id": 1, "form_type": ALCH})
    assert snap.base_form_type == ALCH


def _registration(form_types: set[int]) -> SimpleNamespace:
    return SimpleNamespace(
        has_static_filter=False,
        keywords_lower=(),
        form_types=form_types,
        predicate=None,
    )


def test_behavior_form_types_match_base_of_reference(monkeypatch) -> None:
    mgr = behaviors.BehaviorManager()
    details = FormDetailsSnapshot.from_dict(
        {"valid": True, "form_id": 0x1234, "form_type": REFR, "base_form_type": ALCH}
    )
    monkeypatch.setattr(mgr, "_get_details_cached", lambda _fid: details)
    assert mgr._matches(_registration({ALCH}), 0x1234, SimpleNamespace(payload={}))
    assert mgr._matches(_registration({REFR}), 0x1234, SimpleNamespace(payload={}))
    assert not mgr._matches(_registration({41}), 0x1234, SimpleNamespace(payload={}))


def test_travel_to_ref_is_exposed_and_recorded():
    assert spf.travel_to_ref(0x501, 0x14, radius=100.0, speed=spf.TRAVEL_JOG) is True
    assert spf.clear_travel_package(0x501) is True


def test_ref_details_start_position_parsed():
    from spf.types import RefDetailsSnapshot

    d = RefDetailsSnapshot.from_dict(
        {"valid": True, "has_start_position": True, "start_pos": {"x": 1, "y": 2, "z": 3}}
    )
    assert d.has_start_position and d.start_pos is not None and d.start_pos.z == 3
    assert RefDetailsSnapshot.from_dict({"valid": True}).start_pos is None


def test_references_in_range_base_type_filter():
    backend = spf.api.get_backend()
    backend.nearby_refs = [
        {"form_id": 1, "distance": 10.0, "form_type": 61, "base_form_type": 46},
        {"form_id": 2, "distance": 5.0, "form_type": 61, "base_form_type": 24},
    ]
    refs = spf.get_references_in_range(0x14, 100.0, 10, base_form_types=[46])
    assert [r.form_id for r in refs] == [1]


def test_references_in_range_skips_disabled():
    backend = spf.api.get_backend()
    backend.nearby_refs = [
        {"form_id": 1, "distance": 10.0, "is_actor": True},
        {"form_id": 2, "distance": 5.0, "is_actor": True, "is_disabled": True},
    ]
    assert [r.form_id for r in spf.get_references_in_range(0x14, 100.0)] == [1]
    every = spf.get_references_in_range(0x14, 100.0, include_disabled=True)
    assert [r.form_id for r in every] == [2, 1]


def test_get_camera_returns_view() -> None:
    cam = spf.get_camera()
    assert cam is not None
    assert cam.forward.y == 1.0 and cam.first_person


def test_get_projectiles_filters_shooter() -> None:
    from spf._backend import get_backend

    get_backend().projectiles = [
        {
            "ref_id": 0xFF000001,
            "shooter_id": 0x14,
            "kind": "arrow",
            "has_impact": True,
            "impact_pos": {"x": 1.0, "y": 2.0, "z": 3.0},
            "impact_ref_id": 0x1234,
        },
        {"ref_id": 0xFF000002, "shooter_id": 0x99, "kind": "missile"},
    ]
    try:
        mine = spf.get_projectiles(spf.PLAYER_FORM_ID)
        assert [p.ref_id for p in mine] == [0xFF000001]
        assert mine[0].impact_pos is not None and mine[0].impact_pos.z == 3.0
        assert len(spf.get_projectiles()) == 2
    finally:
        get_backend().projectiles = []


def test_projectile_impact_event_dispatches() -> None:
    from spf.events import EventBus, EventContext

    bus = EventBus()
    seen: list[dict] = []
    bus.subscribe("projectile_impact", lambda ctx: seen.append(ctx.payload))
    payload = {
        "ref_id": 0xFF000801,
        "shooter_is_player": True,
        "kind": "arrow",
        "prev_pos": {"x": 0.0, "y": 0.0, "z": 0.0},
        "impact_pos": {"x": 0.0, "y": 50.0, "z": 0.0},
        "impact_ref_id": 0,
    }
    bus.dispatch(EventContext("projectile_impact", "native", 0, 0, payload))
    assert seen == [payload]
