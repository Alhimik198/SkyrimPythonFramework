"""Things in each other, on the side of the scripts; the geometry is tested in C++."""

from __future__ import annotations

import math

import pytest

import spf
from spf._backend import get_backend


@pytest.fixture
def game():
    backend = get_backend()
    backend.mutations.clear()
    backend.overlaps = []
    return backend


def _found(two, depth, *, one=0x10, part=-1, share=0.5, twins=False):
    spot = {"x": 1.0, "y": 2.0, "z": 3.0}
    return {
        "one": one, "part": part, "two": two, "depth": depth, "share": share, "twins": twins,
        "pos": spot, "low": spot, "high": spot,
    }  # fmt: skip


def _calls(game, name):
    return [args for call, args in game.mutations if call == name]


def test_what_a_thing_is_in(game):
    game.overlaps = [_found(0x20, 9.0), _found(0x30, 3.0)]
    deep, shallow = spf.find_overlaps(0x10)
    assert (deep.two, deep.depth, deep.part) == (0x20, 9.0, "")
    assert "9 deep" in str(deep) and shallow.two == 0x30
    assert _calls(game, "find_overlaps")[0][0] == 0x10


def test_no_answer_is_not_nothing(game):
    game.overlaps = None
    assert spf.find_overlaps(0x10) is None
    assert spf.overlaps_near((0, 0, 0)) is None
    assert spf.body_overlaps((0, 0, 0)) is None


def test_only_what_is_suspicious_around_a_place(game):
    game.overlaps = [
        _found(0x20, 9.0, share=0.8),
        _found(0x30, 5.0, share=0.1),  # a chest that stands a little in the floor
        _found(0x40, 0.0, share=0.0, twins=True),
    ]
    assert [f.two for f in spf.overlaps_near((0, 0, 0), 200)] == [0x20, 0x40]
    assert "twice" in str(spf.overlaps_near((0, 0, 0))[1])


def test_a_body_in_a_wall(game):
    # Both legs in one wall are one answer, the deeper one.
    game.overlaps = [_found(0x20, 7.0, one=0, part=1), _found(0x20, 4.0, one=0, part=0)]
    game.overlaps.append(_found(0x20, 3.0, one=0, part=4))
    legs, head = spf.body_overlaps((100, 0, 0), 0.0)
    assert (legs.part, legs.depth, head.part) == ("legs", 7.0, "head")
    assert str(legs).startswith("legs: 7 deep")
    assert spf.body_overlaps((100, 0, 0), ignore=[0x20]) == []
    with pytest.raises(KeyError):
        spf.body_overlaps((0, 0, 0), pose="fly")


@pytest.mark.parametrize("pose", ["stand", "sit", "lean_back", "lean_on"])
def test_the_body_turns_with_the_yaw(game, pose):
    spf.body_overlaps((0, 0, 0), 0.0, pose)
    spf.body_overlaps((0, 0, 0), math.pi / 2, pose)
    north, east = (args[3] for args in _calls(game, "find_overlaps"))
    for a, b in zip(north, east, strict=True):
        assert b[0] == pytest.approx(a[1]) and b[1] == pytest.approx(-a[0])  # ahead is now +x
        assert b[2] == a[2] and b[6] == a[6]


def test_colours(game):
    assert spf.highlight([0x10, 0, 0x20], "red", 5)
    assert spf.highlight(0x30, (0, 1, 0))
    assert not spf.highlight([])
    refs, color, seconds = _calls(game, "highlight")[0]
    assert refs == [0x10, 0x20] and color[0] == 1.0 and seconds == 5.0
    with pytest.raises(KeyError):
        spf.highlight(0x10, "colour of the night")
    spf.highlight_off()
    assert _calls(game, "highlight_clear")


def test_overlaps_on_the_screen(game):
    game.overlaps = [_found(0x20, 9.0), _found(0x40, 0.0, twins=True)]
    spf.show_overlaps(spf.find_overlaps(0x10))
    painted = [args[0] for args in _calls(game, "highlight")]
    assert painted == [[0x20, 0x40], [0x10]]
    ((low, high, label, _, _),) = _calls(game, "highlight_frame")  # none for twins that do not meet
    assert label == "9" and high[0] - low[0] == pytest.approx(6)
