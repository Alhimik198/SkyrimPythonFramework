"""spf.drag_body: walk to the body, take it, walk on, let go whatever happens."""

from __future__ import annotations

import pytest

import spf
from spf import _undo
from spf._backend import module_owner_context

NPC, BODY = 0x501, 0x502


def names(mock) -> list[str]:
    return [m[0] for m in mock.mutations]


def test_start_and_stop(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    assert spf.get_body_drag(NPC) is None
    assert spf.start_body_drag(NPC, BODY, "foot")
    assert ("body_drag", (NPC, BODY, 2, True)) in mock.mutations
    state = spf.get_body_drag(NPC)
    assert state is not None and state.active and state.ended == ""
    spf.stop_body_drag(NPC)
    assert names(mock).count("body_drag_stop") == 1
    with pytest.raises(ValueError):
        spf.start_body_drag(NPC, BODY, "tail")


def test_a_module_that_goes_lets_go(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    with module_owner_context("undertaker"):
        assert spf.start_body_drag(NPC, BODY)
    _undo.undo_for("undertaker")
    assert names(mock).count("body_drag_stop") == 1


def test_without_the_core(isolated_spf_runtime) -> None:
    isolated_spf_runtime.body_drag = lambda *_a: False
    assert spf.start_body_drag(NPC, BODY) is False


def test_a_foot_first_then_what_is_there(isolated_spf_runtime) -> None:
    asked: list[int] = []
    isolated_spf_runtime.body_drag = lambda _a, _b, limb, _arm: asked.append(limb) or limb == 0
    assert spf.start_body_drag(NPC, BODY)
    assert asked == [2, 0]
    asked.clear()
    assert not spf.start_body_drag(NPC, BODY, "hand") and asked == [1]
