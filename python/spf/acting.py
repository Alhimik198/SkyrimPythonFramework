"""Borrowing NPCs for a scene: walk, look, talk and gesture, then give everything back.

``async with borrow_npcs(a, b) as (a, b):`` takes the NPCs or refuses, so two modules never pull
at the same NPC. Inside, every ``await`` checks that the NPCs are still free to act and raises
``NpcInterrupted`` when they are not. Leaving the block, for whatever reason, puts everything back.
"""

from __future__ import annotations

import math
import time
from collections.abc import Iterable, Sequence
from dataclasses import dataclass, field
from typing import Any

from spf._backend import get_current_owner, module_owner_context, safe_call
from spf.actor_ai import (
    TRAVEL_WALK,
    clear_expression_override,
    clear_headtrack_target,
    get_ref_details,
    move_to_nearest_navmesh,
    say_topic,
    set_expression,
    set_headtrack_position,
    set_headtrack_target,
)
from spf.animation import play_any_animation, stop_animation
from spf.api import emit_event, get_actor, is_in_dialogue_with_player, set_angle
from spf.batch import read_many
from spf.events import bus
from spf.npc_control import (
    NpcAiState,
    hold_position,
    release_npc,
    travel_to,
    turn_to,
    use_furniture,
    use_magic,
)
from spf.observe import get_active_clips, get_node_positions, get_recent_sounds
from spf.seats import is_seat_free, users_of
from spf.tasks import sleep, wait_for_event
from spf.types import PLAYER_FORM_ID, SIT_SLEEP_SITTING, ActorSnapshot, EventContext, Vec3

__all__ = [
    "MOODS",
    "BorrowedNpc",
    "NpcInterrupted",
    "NpcUnavailable",
    "borrow_npcs",
    "is_speaking",
]

MOODS = {
    "anger": 8,
    "fear": 9,
    "happy": 10,
    "sad": 11,
    "surprise": 12,
    "puzzled": 13,
    "disgusted": 14,
}

_STEP = 0.4  # seconds between the checks that the NPC is still free to act
_VOICE_REACH = 80.0  # a voice sounds at the head, and the head moves while it does


class NpcUnavailable(Exception):  # noqa: N818 - reads as a statement in `except`
    """The NPC cannot be borrowed now; `reason` says why."""

    def __init__(self, actor_id: int, reason: str) -> None:
        super().__init__(f"0x{actor_id:08X}: {reason}")
        self.actor_id, self.reason = actor_id, reason


class NpcInterrupted(NpcUnavailable):
    """A borrowed NPC can no longer act its part: a fight, a talk with the player, a quest scene."""


@dataclass(eq=False, slots=True)
class _Loan:
    owner: str
    priority: int
    npcs: tuple[int, ...] = ()
    checked: float = float("-inf")
    left: dict[int, set[str]] = field(default_factory=dict)  # what the scene before has not undone


_loans: dict[int, _Loan] = {}


def forget_all() -> None:
    """Another save: nobody is borrowed in it."""
    _loans.clear()


def forget_owner(owner: str) -> None:
    """A module is gone, and its scenes with it, however they have ended."""
    for npc in [n for n, loan in _loans.items() if loan.owner == owner]:
        del _loans[npc]


_talk = [float("-inf"), False]  # when it was asked, and whether the player talks to anybody
_FRESH = 0.3


def _in_talk(npc: int) -> bool:
    """Each question to the game costs a frame, and this one is asked for everybody all the time."""
    now = time.monotonic()
    if not 0.0 <= now - _talk[0] < _FRESH:
        _talk[:] = now, bool(is_in_dialogue_with_player())
    return bool(_talk[1]) and bool(is_in_dialogue_with_player(npc))


def _why_not(npc: int, actor: ActorSnapshot | None, state: NpcAiState | None) -> str:
    """Why the game itself does not let this NPC act, or ""."""
    if actor is None:
        return "gone"
    if actor.is_dead:
        return "dead"
    if actor.is_in_combat:
        return "combat"
    if actor.sit_sleep_state > SIT_SLEEP_SITTING + 1:
        return "asleep"
    if state is None:
        return "gone"
    if state.scene_id:
        return "scene"
    return "dialogue" if _in_talk(npc) else ""


def _look(npcs: Iterable[int]) -> list[tuple[int, ActorSnapshot | None, NpcAiState | None]]:
    """All of them at the price of one question."""
    ids = list(npcs)
    found = read_many([(op, n) for n in ids for op in ("get_actor", "get_npc_ai_state")])
    return list(zip(ids, found[::2], found[1::2], strict=True))


def _face_player(target: int | Sequence[float]) -> None:
    here = get_actor(PLAYER_FORM_ID)
    there: Any = target
    if isinstance(target, int):
        ref = get_ref_details(target)
        there = (ref.pos.x, ref.pos.y) if ref else None
    if here and there:
        x, y = float(there[0]) - here.pos.x, float(there[1]) - here.pos.y
        set_angle(PLAYER_FORM_ID, 0.0, 0.0, math.atan2(x, y))


def _voice(npc: int, since: float) -> float:
    """Seconds left of what the NPC says now (began less than `since` seconds ago), or 0."""
    head = (get_node_positions(npc, "head") or {}).get("head")
    if head is None:
        return 0.0
    left = 0.0
    for s in get_recent_sounds(since) or ():
        # The game gives no name, category or descriptor to spoken lines, and to them alone.
        if s.descriptor_id or s.category or s.name or not s.is_playing:
            continue
        if math.dist((s.pos.x, s.pos.y, s.pos.z), (head.x, head.y, head.z)) <= _VOICE_REACH:
            left = max(left, s.duration - s.age)
    return left


def is_speaking(actor_id: int) -> bool:
    """Is the NPC saying a voiced line now?"""
    return _voice(int(actor_id), 30.0) > 0.0


@dataclass(eq=False, slots=True)
class BorrowedNpc:
    """One NPC inside ``borrow_npcs``."""

    form_id: int
    name: str
    _loan: _Loan
    _changed: set[str] = field(default_factory=set)
    _blocker: int = 0  # who stood in the way of the last walk

    def check(self) -> None:
        """Raise ``NpcInterrupted`` when any NPC of the scene can no longer act."""
        for npc in self._loan.npcs:
            if _loans.get(npc) is not self._loan:
                raise NpcInterrupted(npc, "taken")
        # Several parts of a scene wait at once, and each asks
        now = time.monotonic()
        if 0.0 <= now - self._loan.checked < _FRESH / 2.0:
            return
        self._loan.checked = now
        for npc, actor, state in _look(self._loan.npcs):
            if reason := _why_not(npc, actor, state):
                raise NpcInterrupted(npc, reason)

    @property
    def is_seated(self) -> bool:
        actor = get_actor(self.form_id)
        return actor is not None and actor.sit_sleep_state == SIT_SLEEP_SITTING

    async def wait(self, seconds: float) -> None:
        """Sleep, but wake with ``NpcInterrupted`` when the scene breaks."""
        self.check()
        while seconds > 0.0:  # counted in steps: time spent in menus is not the scene's time
            await sleep(min(seconds, _STEP))
            seconds -= _STEP
            self.check()

    async def _result(self, event: str, timeout: float) -> str:
        while timeout > 0.0:
            began = time.monotonic()
            ev = await wait_for_event(
                event, predicate=lambda e: e.payload.get("actor_id") == self.form_id, timeout=_STEP
            )
            self.check()
            if ev is not None:
                self._blocker = int(ev.payload.get("blocker_id") or 0)
                return str(ev.payload.get("result", ""))
            timeout -= min(time.monotonic() - began, _STEP) or _STEP
        return "timeout"

    async def go_to(
        self,
        place: int | Sequence[float],
        *,
        radius: float = 60.0,
        speed: int = TRAVEL_WALK,
        timeout: float = 45.0,
    ) -> str:
        """Walk there and stay. Returns "arrived" or why not, as `npc_travel_end` does."""
        result = "refused"
        for _ in range(2):
            self.check()
            if not travel_to(self.form_id, place, radius, speed, stay=True, timeout=timeout):
                return "refused"
            result = await self._result("npc_travel_end", timeout + 5.0)
            if result == "stuck":
                move_to_nearest_navmesh(self.form_id)
                await self.wait(0.5)
            elif result == "blocked" and self._blocker:
                await self.wait(1.5)  # a person: they usually go on
            else:
                break
        if result == "arrived":
            await self._settle()
        return result

    async def _settle(self) -> None:
        """The game says "arrived" up to 64 units early: wait for the last steps."""
        last = None
        for _ in range(10):
            await self.wait(0.3)
            now = get_actor(self.form_id)
            if now is None:
                return
            if last is not None and math.dist((now.pos.x, now.pos.y), last) < 4.0:
                return
            last = (now.pos.x, now.pos.y)

    async def sit_on(self, furniture: int, *, timeout: float = 45.0) -> str:
        """Walk to a chair, a bed or a workbench and use it.

        Returns the same as `go_to`, and "occupied" at once when no place is left there.
        """
        self.check()
        if self.form_id not in users_of(furniture) and await self._no_room(furniture):
            return "occupied"
        self.check()
        if not use_furniture(self.form_id, furniture, timeout=timeout):
            return "refused"
        result = await self._result("npc_travel_end", timeout + 5.0)
        # Somebody was faster: the game only says that the NPC did not get there.
        others = result in ("stuck", "blocked") and set(users_of(furniture)) - {self.form_id}
        return "occupied" if others and await self._no_room(furniture) else result

    async def _no_room(self, furniture: int) -> bool:
        return await is_seat_free(furniture, self.form_id) is False

    async def face(self, target: int | Sequence[float]) -> None:
        """Turn the whole body there. Seated NPCs stay as they are: use `look_at` for them."""
        self.check()
        if self.form_id == PLAYER_FORM_ID:
            _face_player(target)
        elif not self.is_seated and turn_to(self.form_id, target):
            await self._result("npc_turn_end", 6.0)

    def look_at(self, target: int | Vec3 | Sequence[float] | BorrowedNpc | None) -> None:
        """Turn the head to somebody or to a point; None looks away."""
        self._changed.add("look")
        if target is None:
            clear_headtrack_target(self.form_id)
        elif isinstance(target, BorrowedNpc):
            set_headtrack_target(self.form_id, target.form_id)
        elif isinstance(target, int):
            set_headtrack_target(self.form_id, target)
        else:
            x, y, z = (target.x, target.y, target.z) if isinstance(target, Vec3) else target
            set_headtrack_position(self.form_id, x, y, z)

    def mood(self, name: str | None, strength: float = 0.8) -> None:
        """Face expression, one of `MOODS`; None is the usual face."""
        if name is not None and name not in MOODS:
            raise ValueError(f"unknown mood {name!r}; expected one of {', '.join(MOODS)}")
        self._changed.add("mood")
        clear_expression_override(self.form_id)
        if name is not None:
            set_expression(self.form_id, MOODS[name], strength)

    def _clips(self) -> set[str]:
        return {c.animation for c in get_active_clips(self.form_id) or () if not c.finished}

    async def perform(
        self, animation: str | int | tuple[str | int, ...], *, longest: float = 6.0, clip: str = ""
    ) -> bool:
        """Play an animation to its end, `longest` seconds at most. True when it really played.

        Of a tuple the first one the NPC takes is played: names from mods first, a vanilla one last.

        The game may accept an animation and drop it at once, so the files that play are compared
        with those from before. With `clip`, only a file with that text in its name counts.
        """
        options = animation if isinstance(animation, tuple) else (animation,)
        for _ in range(3):
            self.check()
            before = self._clips()
            if play_any_animation(self.form_id, *options) is None:
                await self.wait(0.8)
                continue
            self._changed.add("anim")
            await self.wait(_STEP)
            new = {c for c in self._clips() - before if clip.lower() in c.lower()}
            if not new:
                continue
            end = time.monotonic() + longest - _STEP
            while new & self._clips():
                if time.monotonic() >= end:
                    stop_animation(self.form_id)
                    break
                await self.wait(0.2)
            return True
        return False

    async def cast(
        self,
        spell: int,
        target: int | BorrowedNpc = 0,
        *,
        seconds: float = 0.0,
        timeout: float = 12.0,
    ) -> bool:
        """Cast a spell or a shout once, at itself by default. True when the spell went off.

        `seconds` is for spells that are held. The NPC stays where it stands afterwards.
        """
        self.check()
        at = target.form_id if isinstance(target, BorrowedNpc) else target
        gone: list[bool] = []

        def went_off(ev: EventContext) -> None:
            data = ev.payload
            if ev.name == "spell_cast":  # a shout raises it with the spell of a word
                if (data.get("caster_id"), data.get("spell_id")) == (self.form_id, spell):
                    gone.append(True)
            elif (data.get("actor_id"), data.get("action_name")) == (self.form_id, "voice_fire"):
                gone.append(True)

        listening = [bus.subscribe(name, went_off) for name in ("spell_cast", "actor_action")]
        try:
            if not use_magic(self.form_id, spell, at, seconds):
                return False
            while timeout > 0.0 and not gone:
                await self.wait(0.1)
                timeout -= 0.1
            if gone:
                await self.wait(max(seconds, 0.5))  # the hands finish the gesture
        finally:
            for sub in listening:
                bus.unsubscribe(sub)
        release_npc(self.form_id, "package")
        hold_position(self.form_id)
        return bool(gone)

    async def say(self, topics: int | Iterable[int]) -> float:
        """Speak the first of `topics` this NPC has a line for. Returns its seconds, 0 for silence.

        The game picks the line by its own conditions and says nothing when none fits, which is
        usual: a topic holds lines only for some voices. Topics whose lines carry quest scripts
        run them, so choose generic ones.
        """
        for topic in (topics,) if isinstance(topics, int) else topics:
            self.check()
            await say_topic(self.form_id, topic)
            began = time.monotonic()
            while time.monotonic() - began < 1.2:
                await self.wait(0.2)
                if left := _voice(self.form_id, time.monotonic() - began + 0.2):
                    await self.wait(left)
                    return time.monotonic() - began
        return 0.0

    def _give_back(self) -> None:
        # A cancelled task is closed from outside, where the current module may be another one.
        with module_owner_context(self._loan.owner or None):
            self._put_back()

    def _put_back(self) -> None:
        now = _loans.get(self.form_id)
        if now is not None and now is not self._loan:  # someone else directs the NPC already
            now.left.setdefault(self.form_id, set()).update(self._changed)
            if now.owner != self._loan.owner:  # else these are the orders of the new scene
                release_npc(self.form_id, "package", "movement")
            return
        release_npc(self.form_id, "package", "movement")
        changed = self._changed | self._loan.left.get(self.form_id, set())
        if "look" in changed:
            clear_headtrack_target(self.form_id)
        if "mood" in changed:
            clear_expression_override(self.form_id)
        if "anim" in changed:
            stop_animation(self.form_id)


class borrow_npcs:  # noqa: N801 - used like a function
    """Take NPCs for a scene: all of them or, with ``NpcUnavailable``, none.

    A higher `priority` takes NPCs from a lower one, whose scene then ends with
    ``NpcInterrupted("taken")``. With `idle_only` an NPC with business of its own (it travels,
    escorts, runs an errand of a quest: `NpcAiState.busy`) is refused as "busy". The events
    ``npc_borrowed`` and ``npc_returned`` tell the rest.
    """

    __slots__ = ("_idle_only", "_ids", "_loan", "_npcs", "_priority")

    def __init__(self, *actor_ids: int, priority: int = 0, idle_only: bool = False) -> None:
        self._ids = tuple(dict.fromkeys(int(i) for i in actor_ids))
        if not self._ids:
            raise ValueError("borrow_npcs needs at least one NPC")
        self._priority = int(priority)
        self._idle_only = bool(idle_only)
        self._npcs: list[BorrowedNpc] = []
        self._loan: _Loan | None = None

    @staticmethod
    def holder(actor_id: int) -> str | None:
        """Id of the module that has borrowed the NPC, or None."""
        loan = _loans.get(int(actor_id))
        return loan.owner if loan else None

    async def __aenter__(self) -> tuple[BorrowedNpc, ...]:
        owner = get_current_owner() or ""
        for npc in self._ids:
            held = _loans.get(npc)
            if held is not None and held.priority >= self._priority:
                raise NpcUnavailable(npc, f"borrowed by {held.owner or 'a script'}")
        seen = _look(self._ids)
        for npc, actor, state in seen:
            held = _loans.get(npc)
            if reason := _why_not(npc, actor, state):
                raise NpcUnavailable(npc, reason)
            if held is None and state is not None and {"package", "movement"} & set(state.controls):
                raise NpcUnavailable(npc, "under orders")
            if self._idle_only and held is None and state is not None and state.busy:
                raise NpcUnavailable(npc, "busy")
        loan = _Loan(owner, self._priority, self._ids)
        for npc, actor, _state in seen:
            _loans[npc] = loan
            self._npcs.append(BorrowedNpc(npc, actor.name if actor else "", loan))
        self._loan = loan
        try:
            self._tell("npc_borrowed")
        except BaseException:
            self._end()  # without `__aenter__` there is no `__aexit__`
            raise
        return tuple(self._npcs)

    async def __aexit__(self, *_exc: Any) -> None:
        # No await here: a cancelled task is closed, and a closed coroutine cannot wait.
        self._end()

    def _end(self) -> None:
        owner = self._loan.owner if self._loan else ""
        mine = [n for n in self._ids if _loans.get(n) is self._loan]
        try:
            for npc in self._npcs:
                safe_call(npc._give_back, f"End of a scene with '{npc.name}'", owner)
        finally:
            for npc_id in mine:
                if _loans.get(npc_id) is self._loan:
                    del _loans[npc_id]
        self._ids = tuple(mine)
        self._npcs = []
        self._tell("npc_returned")

    def _tell(self, event: str) -> None:
        for npc in self._ids:
            owner = self._loan.owner if self._loan else ""
            emit_event(event, {"actor_id": npc, "owner": owner})
