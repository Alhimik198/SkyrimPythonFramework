"""spf.reach_for: the arm is asked for, the act happens when the hand is there."""

from __future__ import annotations

import pytest

import spf
from spf.timers import scheduler

NPC = 0x501
CLOCK = [0.0]


@pytest.fixture
def mock(isolated_spf_runtime, monkeypatch):
    CLOCK[0] = 0.0
    monkeypatch.setattr("time.monotonic", lambda: CLOCK[0])
    monkeypatch.setattr(scheduler, "_clock", lambda: CLOCK[0])
    return isolated_spf_runtime


def run(seconds: float) -> None:
    for _ in range(round(seconds / 0.05)):
        CLOCK[0] += 0.05
        scheduler.tick(CLOCK[0])


def test_reaches_and_acts_in_time(mock) -> None:
    taken: list[float] = []
    task = spf.spawn_task(
        spf.reach_for(NPC, spf.Vec3(1.0, 2.0, 3.0), lambda: taken.append(CLOCK[0]), hand="left")
    )
    run(0.4)
    assert not taken and not task.done
    run(1.6)
    assert 0.6 <= taken[0] <= 0.9 and task.done and task.result is True
    assert ("arm_reach", (NPC, (1.0, 2.0, 3.0), 2)) in mock.mutations


def test_acts_even_when_the_arm_cannot(mock) -> None:
    mock.arm_reach = lambda *_a: False
    taken: list[int] = []
    task = spf.spawn_task(spf.reach_for(NPC, (1, 2, 3), lambda: taken.append(1)))
    run(2.0)
    assert taken == [1] and task.result is False
