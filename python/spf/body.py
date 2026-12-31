"""The body of an actor beyond its animations: stretch out an arm to a thing."""

from __future__ import annotations

from collections.abc import Callable, Sequence
from typing import Any

from spf._backend import get_backend
from spf.tasks import sleep
from spf.types import Vec3

__all__ = ["reach_for"]

_OUT, _REST = 0.7, 0.9  # seconds until the hand is there; until it is back
_HANDS = {"": 0, "right": 1, "left": 2}
_WHERE = 4  # when in the frame the core turns the bones: 1 and 2 were seen to change nothing


async def reach_for(
    actor_id: int,
    point: Sequence[float] | Vec3,
    at_moment: Callable[[], Any] | None = None,
    *,
    hand: str = "",
) -> bool:
    """Stretch out an arm to a point in the world, seated or standing, over any animation.

    `at_moment` runs when the hand is there: hide the thing that is taken, show the one that is
    put down. The nearer hand is used unless `hand` is "right" or "left". The body leans when the
    arm is too short; what is farther still is only pointed at. False, with `at_moment` run
    nevertheless, when the actor cannot do it: not loaded, dead, not a person.
    """
    if hand not in _HANDS:
        raise ValueError(f"unknown hand {hand!r}; expected 'right', 'left' or ''")
    x, y, z = (point.x, point.y, point.z) if isinstance(point, Vec3) else point
    start = getattr(get_backend(), "arm_reach", None)
    reaches = callable(start) and bool(
        start(int(actor_id), float(x), float(y), float(z), _HANDS[hand], _WHERE)
    )
    done = False
    try:
        await sleep(_OUT)
        if at_moment is not None:
            at_moment()
        await sleep(_REST)
        done = True
    finally:
        if reaches and not done:  # cancelled: the arm does not stay out
            get_backend().arm_reach_stop(int(actor_id))
    return reaches
