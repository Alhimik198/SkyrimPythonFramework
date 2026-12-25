"""Tests for spf.Batch / spf.read_many (single round-trip batched reads)."""

from __future__ import annotations

import pytest

import spf
from spf._backend import InMemoryBackend, reset_backend, set_backend
from spf.types import ActorSnapshot


@pytest.fixture()
def backend():
    be = InMemoryBackend()
    be.player = {
        "form_id": 0x14,
        "stable_key": "Skyrim.esm|0x000014",
        "name": "Prisoner",
        "editor_id": "Player",
        "level": 5,
        "health": 45.0,
        "max_health": 100.0,
        "pos": {"x": 1.0, "y": 2.0, "z": 3.0},
        "angle": {"x": 0.0, "y": 0.0, "z": 90.0},
    }
    set_backend(be)
    yield be
    reset_backend()


def test_batch_converts_like_public_api(backend):
    with spf.Batch() as b:
        player = b.get_player()
        actor = b.get_actor(0x14)
        refs = b.get_references_in_range(0x14, 512.0, actors_only=True)
        missing = b.lookup_form(0xDEADBEEF)
    assert backend.batch_calls == 1
    assert isinstance(player.value, ActorSnapshot)
    assert player.value == spf.get_player()
    assert actor.value == spf.get_actor(0x14)
    assert refs.value == spf.get_references_in_range(0x14, 512.0, actors_only=True)
    assert missing.value is None


def test_read_many_and_errors(backend):
    world, los = spf.read_many([("get_world",), ("has_line_of_sight", 0x14, 0x14)])
    assert world == spf.get_world()
    assert los == spf.has_line_of_sight(0x14, 0x14)
    with pytest.raises(ValueError):
        spf.Batch().add("delete_reference", 1)
    b = spf.Batch()
    r = b.get_player()
    with pytest.raises(RuntimeError):
        _ = r.value
    with pytest.raises(AttributeError):
        b.not_an_op()  # noqa: B018


def test_batch_not_run_on_exception(backend):
    with pytest.raises(KeyError), spf.Batch() as b:
        b.get_player()
        raise KeyError("boom")
    assert getattr(backend, "batch_calls", 0) == 0


def test_batch_reads_references_and_ai_state(isolated_spf_runtime) -> None:
    isolated_spf_runtime.ref_details[0x99] = {"form_id": 0x99}
    isolated_spf_runtime.actors[0x501] = {"form_id": 0x501}
    isolated_spf_runtime.npc_ai_states[0x501] = {"scene_id": 7}
    with spf.Batch() as b:
        ref, missing = b.get_ref_details(0x99), b.get_ref_details(0x98)
        state = b.get_npc_ai_state(0x501)
    assert isinstance(ref.value, spf.RefDetailsSnapshot)
    assert missing.value is None
    assert state.value.scene_id == 7


def test_looks_up_by_plugin_in_a_batch(isolated_spf_runtime) -> None:
    form = {"valid": True, "form_id": 0x5000801, "local_form_id": 0x801, "name": "Mug"}
    isolated_spf_runtime.forms_by_mod_id[("a.esp", 0x801)] = form
    with spf.Batch() as b:
        found, none = (b.lookup_form_by_mod_and_id("A.esp", i) for i in (0x801, 0x802))
    assert found.value.form_id == 0x5000801 and none.value is None
    assert spf.get_game_language() == "english"
