"""Who is around and what they have before their eyes."""

from __future__ import annotations

import spf

HULDA, SIGURD, INN, LAW = 0x501, 0x502, 0x9E1B4, 0x267EA


def _person(mock, ref: int, x: float, facing: float, **actor) -> None:
    pos = {"x": x, "y": 0.0, "z": 0.0}
    mock.nearby_refs.append({"form_id": ref, "is_actor": True, "distance": abs(x), "pos": pos})
    mock.actors[ref] = {
        "form_id": ref,
        "name": f"N{ref}",
        "base_form_id": ref + 0x1000,
        "pos": pos,
        "angle": {"x": 0.0, "y": 0.0, "z": facing},
        **actor,
    }
    mock.actors_extended[ref] = {
        "valid": True,
        "form_id": ref,
        "keywords": ["ActorTypeNPC"],
        "factions": [{"form_id": INN, "rank": 0}, {"form_id": 0x77, "rank": -1}],
        "crime_faction_form_id": LAW,
    }
    mock.npc_ai_states[ref] = {"valid": True, "form_id": ref}


def test_owners_guards_and_sleepers(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    _person(mock, HULDA, 100.0, 0.0)
    _person(mock, SIGURD, 200.0, 0.0, is_guard=True)
    _person(mock, 0x503, 300.0, 0.0, sit_sleep_state=7)
    people = spf.onlookers()
    assert people is not None and [p.form_id for p in people] == [HULDA, SIGURD]
    hulda = people[0]
    assert (
        hulda.owns(INN)
        and hulda.owns(HULDA + 0x1000)
        and not hulda.owns(0x77)
        and not hulda.owns(0)
    )
    assert [g.form_id for g in spf.guards_near(LAW)] == [SIGURD]
    assert spf.guards_near(0x1) == []


def test_place_is_seen_from_the_front_and_not_through_a_wall(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    _person(mock, HULDA, 100.0, 0.0)  # looks north
    people = spf.onlookers() or []
    north, south = (100.0, 300.0, 60.0), (100.0, -300.0, 60.0)
    assert [p.form_id for p in spf.who_sees_place(people, north)] == [HULDA]
    assert spf.who_sees_place(people, south) == []
    assert spf.who_sees_place(people, north, within=200.0) == []
    mock.ray_hit = {"hit": True, "distance": 100.0}
    assert spf.who_sees_place(people, north) == []
