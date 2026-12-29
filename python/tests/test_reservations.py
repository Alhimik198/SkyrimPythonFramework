"""spf.reservations: places promised before the NPC is there, and scenes that respect them."""

from __future__ import annotations

import pytest

import spf
from spf import reservations, seats
from spf._backend import module_owner_context

A, B, C = 0x501, 0x502, 0x503
CHAIR, BENCH = 0x900, 0x901


@pytest.fixture
def room(isolated_spf_runtime, monkeypatch):
    clock = [100.0]
    monkeypatch.setattr("time.monotonic", lambda: clock[0])
    monkeypatch.setattr(reservations, "places_of", lambda ref: 2 if ref == BENCH else 1)
    monkeypatch.setattr(seats, "places_of", lambda ref: 2 if ref == BENCH else 1)
    reservations.forget_all()
    yield clock
    reservations.forget_all()


def test_one_chair_one_promise(room) -> None:
    assert spf.reserve_place(CHAIR, A) and spf.reserve_place(CHAIR, A)
    assert not spf.reserve_place(CHAIR, B)
    assert spf.reserved_for(CHAIR) == (A,)
    spf.unreserve_place(CHAIR, A)
    assert spf.reserve_place(CHAIR, B)


def test_a_bench_and_a_number_of_places(room) -> None:
    assert spf.reserve_place(BENCH, A) and spf.reserve_place(BENCH, B)
    assert not spf.reserve_place(BENCH, C)
    assert spf.reserve_place(BENCH, C, places=3)


def test_a_promise_ends_by_itself_and_is_prolonged(room) -> None:
    spf.reserve_place(CHAIR, A, 10.0)
    room[0] += 9.0
    spf.reserve_place(CHAIR, A, 10.0)
    room[0] += 9.0
    assert spf.reserved_for(CHAIR) == (A,)
    room[0] += 2.0
    assert spf.reserved_for(CHAIR) == () and spf.reserve_place(CHAIR, B, None)
    room[0] += 1e6
    assert spf.reserved_for(CHAIR) == (B,)


def test_modules_keep_to_their_own_and_leave_nothing(room) -> None:
    with module_owner_context("one"):
        spf.reserve_place(CHAIR, A)
    with module_owner_context("two"):
        assert not spf.reserve_place(CHAIR, A)
        spf.unreserve_place(CHAIR)
        assert spf.reserved_for(CHAIR) == (A,)
    reservations.forget_owner("one")
    assert spf.reserved_for(CHAIR) == ()


@pytest.mark.parametrize(
    ("place", "promised", "sitting", "free_for_c"),
    [
        (CHAIR, [A], [], False),
        (CHAIR, [C], [], True),
        (BENCH, [A], [], True),
        (BENCH, [A], [B], False),
        (BENCH, [A], [A], True),
    ],
)
def test_free_seats_know_the_promises(room, monkeypatch, place, promised, sitting, free_for_c):
    class Seat:
        async def IsFurnitureInUse(self, _ignore):  # noqa: N802
            return False

    monkeypatch.setattr(seats, "bind", lambda ref, script: Seat())
    monkeypatch.setattr(seats, "users_of", lambda ref: sitting)
    for npc in promised:
        spf.reserve_place(place, npc)
    with pytest.raises(StopIteration) as end:
        seats.is_seat_free(place, C).send(None)
    assert end.value.value is free_for_c
