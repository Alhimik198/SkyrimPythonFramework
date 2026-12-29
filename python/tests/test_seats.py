"""Free seats, and scenes that meet a taken one."""

from __future__ import annotations

import pytest

import spf
from spf import acting, seats

NPC, OTHER, CHAIR = 0x501, 0x502, 0x900


@pytest.fixture
def inn(isolated_spf_runtime, monkeypatch):
    game = isolated_spf_runtime
    game.actors[NPC] = {"form_id": NPC, "name": "N", "health": 10.0, "max_health": 10.0}
    game.npc_ai_states[NPC] = {"form_id": NPC}
    game.free, game.users = True, []

    async def free(_ref, _npc=0):
        return game.free

    monkeypatch.setattr(acting, "is_seat_free", free)
    monkeypatch.setattr(acting, "users_of", lambda _ref: game.users)
    return game


def _sit() -> list[str]:
    out: list[str] = []

    async def scene():
        async with spf.borrow_npcs(NPC) as (npc,):
            out.append(await npc.sit_on(CHAIR))

    spf.spawn_task(scene())
    return out


def _orders(game) -> int:
    return sum(name == "npc_use_furniture" for name, _ in game.mutations)


def test_a_taken_seat_is_told_at_once(inn):
    inn.free, inn.users = False, [OTHER]
    assert _sit() == ["occupied"] and not _orders(inn)


@pytest.mark.parametrize("answer", [True, None])
def test_a_free_seat_or_no_answer_lets_the_npc_go(inn, answer):
    inn.free = answer
    assert _sit() == [] and _orders(inn) == 1


def test_the_own_seat_is_not_taken(inn):
    inn.free, inn.users = False, [NPC]
    _sit()
    assert _orders(inn) == 1


@pytest.mark.parametrize(("used", "said"), [(True, False), (False, True), (None, None)])
def test_what_the_game_says(monkeypatch, used, said):
    class Chair:
        async def IsFurnitureInUse(self, ignore_reserved):  # noqa: N802
            assert not ignore_reserved
            return used

    monkeypatch.setattr(seats, "bind", lambda ref, script: Chair())
    with pytest.raises(StopIteration) as end:
        seats.is_seat_free(CHAIR).send(None)
    assert end.value.value is said
