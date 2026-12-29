"""The AI assistant directs an NPC: a list of steps, then the NPC goes back to its own life."""

from __future__ import annotations

import math
from typing import TYPE_CHECKING, Any

import spf
from spf import _agent_tools as tools
from spf._agent_link import Reply
from spf.acting import BorrowedNpc, NpcInterrupted, NpcUnavailable, borrow_npcs
from spf.types import PLAYER_FORM_ID, Vec3

if TYPE_CHECKING:
    from spf._agent_link import Link

Args = dict[str, Any]

_WHY = {
    "asleep": "asleep; wake them first or take somebody else",
    "dead": "dead",
    "gone": "not loaded here",
    "combat": "in a fight",
    "dialogue": "talking with the player",
    "scene": "in a scene of the game",
    "taken": "taken by another script",
    "under orders": "under the orders of another script",
}
_ENDS = {
    "stuck": "found no way there",
    "blocked": "something or somebody stands in the way",
    "overruled": "the game or another mod gave them something else to do",
    "timeout": "did not get there in time",
    "refused": "the game refused the order",
    "occupied": "the place is taken",
}
# For a seat, then for those who stand
_LASTING: dict[str, tuple[tuple[str, ...], tuple[str, ...]]] = {
    "eat": (("ChairEatingStart",), ("IdleEatingStandingStart",)),
    "drink": (("ChairDrinkingStart", "IdleTableDrinkEnter"), ("IdleDrinkingStandingStart",)),
    "read": (("ChairReadingStart",), ("IdleNoteRead",)),
}
_NEED_TARGET = {"go", "face"}
_STEPS = ("go", "sit", *_LASTING, "play", "look", "face", "mood", "wait")


class _Failed(Exception):  # noqa: N818
    """A step without which the next ones make no sense."""


def _target(raw: Any) -> int | Vec3:
    return PLAYER_FORM_ID if str(raw).strip().lower() == "player" else tools._target(raw)


def _checked(raw: Any) -> list[tuple[str, Args, int | Vec3 | None]]:
    """All steps are read before the first one begins: no half of a scene for a wrong word."""
    if not isinstance(raw, list) or not raw or not all(isinstance(s, dict) for s in raw):
        raise ValueError('`steps` is a list like [{"do": "sit"}, {"do": "eat", "seconds": 20}]')
    out = []
    for step in raw[:30]:
        do = str(step.get("do", ""))
        if do not in _STEPS:
            raise ValueError(f"no step {do!r}; there are: {', '.join(_STEPS)}")
        if do in _NEED_TARGET and step.get("target") is None:
            raise ValueError(f"the step {do!r} needs a `target`")
        if do in ("play", "mood") and not step.get("name"):
            raise ValueError(f"the step {do!r} needs a `name`")
        if do == "mood" and step["name"] not in spf.MOODS:
            raise ValueError(f"no mood {step['name']!r}; there are: {', '.join(spf.MOODS)}")
        target = None if step.get("target") is None else _target(step["target"])
        if do == "sit" and isinstance(target, Vec3):
            raise ValueError("a seat is a thing, not a point")
        out.append((do, step, target))
    return out


def _seconds(step: Args, usual: float) -> float:
    return min(max(float(step.get("seconds", usual)), 0.0), 600.0)


async def _sit(who: BorrowedNpc, target: int | None, meal: bool) -> str:
    if target is not None:
        result = await who.sit_on(target)
        if result != "arrived":
            raise _Failed(f"sit: {_ENDS.get(result, result)}")
        return f"sat on {tools._name(target)}"
    result = "no free seat near"
    for seat in await spf.find_seats(who.form_id, limit=3, at_table=meal):
        result = await who.sit_on(seat, timeout=40.0)
        if result == "arrived":
            return f"sat on {tools._name(seat)} 0x{seat:X}"
    raise _Failed(f"sit: {_ENDS.get(result, result)}")


async def _last(who: BorrowedNpc, names: tuple[str, ...], seconds: float) -> str:
    """Play what may last until it is stopped. The name that played, or ""."""
    for _ in range(3):  # who has just sat down refuses for a moment
        before = who._clips()
        name = spf.play_any_animation(who.form_id, *names)
        if name is not None:
            who._changed.add("anim")
            await who.wait(0.8)
            if who._clips() - before:
                await who.wait(max(seconds - 0.8, 0.0))
                for _ in range(8):
                    if spf.stop_animation(who.form_id):
                        break
                    await who.wait(0.5)
                await who.wait(1.5)  # hands put the things away
                return str(name)
        await who.wait(0.8)
    return ""


async def _step(who: BorrowedNpc, do: str, step: Args, target: Any, meal: bool) -> tuple[str, bool]:
    if do == "go":
        place = (target.x, target.y, target.z) if isinstance(target, Vec3) else target
        result = await who.go_to(place, radius=90.0, timeout=_seconds(step, 60.0))
        if result != "arrived":
            raise _Failed(f"go: {_ENDS.get(result, result)}")
        return f"came to {step['target']}", True
    if do == "sit":
        return await _sit(who, target, meal), True
    if do in _LASTING or do == "play":
        names = _LASTING[do][not who.is_seated] if do in _LASTING else (str(step["name"]),)
        played = await _last(who, names, _seconds(step, 10.0 if do in _LASTING else 4.0))
        what = do if do in _LASTING else f"play {step['name']}"
        if played:
            return f"{what}: done", True
        return f"{what}: the animation did not play (children and some races have none)", False
    if do == "look":
        who.look_at(target)
        await who.wait(_seconds(step, 0.0))
        return "looks there" if target is not None else "looks away", True
    if do == "face":
        await who.face((target.x, target.y, target.z) if isinstance(target, Vec3) else target)
        return "turned", True
    if do == "mood":
        who.mood(str(step["name"]))
        return f"mood {step['name']}", True
    await who.wait(_seconds(step, 3.0))
    return "waited", True


async def _back(who: BorrowedNpc, home: Vec3, yaw: float, seat: int) -> str:
    if seat and (who.form_id in spf.users_of(seat) or await who.sit_on(seat) == "arrived"):
        return "is in the old seat again"
    result = await who.go_to((home.x, home.y, home.z), radius=40.0, timeout=60.0)
    if result != "arrived":
        return f"did not get back: {_ENDS.get(result, result)}"
    await who.face((home.x + 200.0 * math.sin(yaw), home.y + 200.0 * math.cos(yaw), home.z))
    return "went back"


async def npc(link: Link, args: Args) -> Reply:
    if (no := tools._in_game()) is not None:
        return no
    ref = tools._ref(args["npc"])
    if ref == PLAYER_FORM_ID:
        raise ValueError("this is the player: use spf_go, spf_use and spf_move")
    steps = _checked(args.get("steps"))
    then = str(args.get("then", "back"))
    if then not in ("back", "free"):
        raise ValueError(f"then={then!r}; there are: back, free")
    before, more = spf.get_actor(ref), spf.get_actor_extended(ref)
    if before is None or more is None:
        return tools._done(f"{tools._name(ref)} is no person, or is not loaded here.", False)
    for job in list(link.jobs.values()):  # a new order replaces the old one of the same NPC
        if job.args is not args and _directs.get(job.id) == ref:
            link.stop(job, "replaced by a new order")
    mine = next((j.id for j in link.jobs.values() if j.args is args), "")
    _directs[mine] = ref
    said, ok = [], True
    try:
        async with borrow_npcs(ref) as (who,):
            try:
                for at, (do, step, target) in enumerate(steps):
                    meal = any(later in _LASTING for later, *_ in steps[at + 1 :])
                    text, good = await _step(who, do, step, target, meal)
                    said.append(text)
                    ok = ok and good
            except _Failed as exc:
                said.append(f"{exc}; the rest was left out")
                ok = False
            if then == "back":
                seat = more.occupied_furniture_ref_id
                said.append(await _back(who, before.pos, before.angle.z, seat))
                ok = ok and not said[-1].startswith("did not")
    except NpcInterrupted as exc:
        said.append(f"broken off: {_WHY.get(exc.reason, exc.reason)}")
        ok = False
    except NpcUnavailable as exc:
        text = f"{before.name} cannot be directed now: {_WHY.get(exc.reason, exc.reason)}."
        return tools._done(text, False)
    finally:
        _directs.pop(mine, None)
    lines = "\n".join(f"  {n}. {text}" for n, text in enumerate(said, 1))
    return tools._done(f"{before.name}:\n{lines}\nLives its own life again.", ok)


_directs: dict[str, int] = {}  # job -> the NPC it directs
