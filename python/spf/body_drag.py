"""People drag the dead behind them. Experimental: the body is moved by the physics of the game.

One hand or foot is pulled to a point beside the walking NPC, the rest trails along. A body that
gets caught goes through the obstacle for a moment. Nothing of it is saved: after loading a save
the body lies where it was.
"""

from __future__ import annotations

import math
import time
from collections.abc import Sequence
from dataclasses import dataclass

from spf._backend import get_backend
from spf._undo import forget, remember
from spf.acting import BorrowedNpc, NpcInterrupted, NpcUnavailable, borrow_npcs
from spf.actor_ai import TRAVEL_WALK, get_ref_details
from spf.api import get_actor
from spf.events import bus
from spf.npc_control import travel_to
from spf.observe import get_node_positions
from spf.types import EventContext, Vec3

__all__ = ["BodyDrag", "drag_body", "get_body_drag", "start_body_drag", "stop_body_drag"]

_LIMBS = {"": 0, "hand": 1, "foot": 2}
_MIDDLE = "NPC Spine2 [Spn2]"
_ENDS = {
    "foot": ("NPC L Foot [Lft ]", "NPC R Foot [Rft ]"),
    "hand": ("NPC L Hand [LHnd]", "NPC R Hand [RHnd]"),
}


@dataclass(frozen=True, slots=True)
class BodyDrag:
    """How the dragging goes. `ended` is "" or why it is over: "released", "actor", "body" (dead,
    gone or not loaded) or "far". `gap`: units between the limb and the place it should be at.
    `freed`: how often the body was caught and went through an obstacle; `passing`: it does now."""

    active: bool
    ended: str
    limb: str
    gap: float
    seconds: float
    freed: int
    passing: bool


def start_body_drag(actor_id: int, body_id: int, limb: str = "", *, arm: bool = True) -> bool:
    """Take a dead body by the nearer foot, which looks most natural, or by a "hand": it follows
    wherever the NPC walks, until `stop_body_drag`. The NPC must stand beside it. Persons only,
    for both.
    `arm`: the NPC holds the limb with the right hand; without it the arm just swings."""
    if limb not in _LIMBS:
        raise ValueError(f"unknown limb {limb!r}; expected 'hand', 'foot' or ''")
    start = getattr(get_backend(), "body_drag", None)
    if not callable(start):
        return False
    # A foot first; whatever is near when it has none
    order = (_LIMBS[limb],) if limb else (_LIMBS["foot"], _LIMBS[""])
    if not any(start(int(actor_id), int(body_id), which, bool(arm)) for which in order):
        return False
    remember(("body_drag", int(actor_id)), lambda: get_backend().body_drag_stop(int(actor_id)))
    return True


def stop_body_drag(actor_id: int) -> None:
    """Let go of the body: it stays where it is."""
    forget(("body_drag", int(actor_id)))
    stop = getattr(get_backend(), "body_drag_stop", None)
    if callable(stop):
        stop(int(actor_id))


def get_body_drag(actor_id: int) -> BodyDrag | None:
    """The dragging of this NPC, also the last one that is over; None when there was none."""
    ask = getattr(get_backend(), "body_drag_state", None)
    raw = ask(int(actor_id)) if callable(ask) else None
    return BodyDrag(**raw) if raw else None


async def drag_body(
    npc: int | BorrowedNpc,
    body_id: int,
    place: int | Sequence[float] | Vec3,
    *,
    limb: str = "",
    arm: bool = True,
    radius: float = 90.0,
    timeout: float = 90.0,
) -> str:
    """Let an NPC walk to a dead body, take it and drag it to a place. Returns how it ended:

    "arrived"; "no way" (could not get to the body or on to the place), "refused" (the body cannot
    be taken), "lost" (it was left behind), "interrupted" (a fight, a talk, a scene) or "timeout".
    The body then lies where it was let go. Not through doors with a loading screen.
    """
    try:
        if isinstance(npc, BorrowedNpc):
            return await _drag(npc, int(body_id), place, limb, arm, radius, timeout)
        async with borrow_npcs(int(npc)) as (one,):
            return await _drag(one, int(body_id), place, limb, arm, radius, timeout)
    except NpcInterrupted:
        return "interrupted"
    except NpcUnavailable:
        return "refused"


def _where(body_id: int, limb: str) -> Vec3 | None:
    """The end of the body to stand at: its reference may stay at the place of the death."""
    ends = _ENDS[limb or "foot"]
    found = get_node_positions(body_id, [*ends, _MIDDLE]) or {}
    at = [found[n] for n in ends if n in found] or [found[n] for n in (_MIDDLE,) if n in found]
    if at:
        n = len(at)
        return Vec3(sum(p.x for p in at) / n, sum(p.y for p in at) / n, sum(p.z for p in at) / n)
    actor = get_actor(body_id)
    return actor.pos if actor else None


async def _drag(
    npc: BorrowedNpc,
    body_id: int,
    place: int | Sequence[float] | Vec3,
    limb: str,
    arm: bool,
    radius: float,
    timeout: float,
) -> str:
    lies = _where(body_id, limb)
    if lies is None:
        return "refused"
    if await npc.go_to((lies.x, lies.y, lies.z), radius=40.0) != "arrived":
        return "no way"
    if isinstance(place, int):
        ref = get_ref_details(place)
        if ref is None:
            return "no way"
        goal = ref.pos
    else:
        goal = place if isinstance(place, Vec3) else Vec3(*(float(v) for v in place))

    ends: list[str] = []

    def ended(ev: EventContext) -> None:
        if ev.payload.get("actor_id") == npc.form_id:
            ends.append(str(ev.payload.get("result", "")))

    if not start_body_drag(npc.form_id, body_id, limb, arm=arm):
        return "refused"
    listening = bus.subscribe("npc_travel_end", ended)
    try:
        await npc.wait(0.8)  # the limb is lifted
        until = time.monotonic() + timeout
        for attempt in range(3):
            ends.clear()
            point = (goal.x, goal.y, goal.z)
            if not travel_to(npc.form_id, point, radius, TRAVEL_WALK, stay=True, timeout=timeout):
                return "no way"
            while not ends:
                await npc.wait(0.3)
                state = get_body_drag(npc.form_id)
                if state is None or not state.active:
                    return "lost"
                if time.monotonic() > until:
                    return "timeout"
            if ends[0] == "arrived":
                await npc.wait(0.6)
                return "arrived"
            here = get_actor(npc.form_id)
            if here and math.dist((here.pos.x, here.pos.y), point[:2]) < radius * 1.5:
                return "arrived"
            await npc.wait(1.0 + attempt)
        return "no way"
    finally:
        bus.unsubscribe(listening)
        stop_body_drag(npc.form_id)
