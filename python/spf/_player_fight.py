"""Part of spf.player. Weapons, spells and shouts in the hands of the player."""

from __future__ import annotations

import time
from contextlib import nullcontext

from spf._player_keys import holding, key_of, press
from spf._player_sight import Place, _flat, _spot, find, look_at
from spf._player_ui import _wait, get_ui
from spf._player_view import focus
from spf._player_walk import go
from spf.api import get_actor, get_actor_extended, get_player, get_references_in_range
from spf.events import bus
from spf.types import PLAYER_FORM_ID, EventContext

# -- Fighting --------------------------------------------------------------------------------


async def _draw() -> bool:
    for i in range(30):
        me = get_actor(PLAYER_FORM_ID)
        if me is None:
            return False
        if me.is_weapon_drawn:
            return True
        if i % 15 == 0:
            await press("draw")
        await _wait(0.1)
    return False


_SWINGS = ("weapon_swing", "spell_cast", "spell_fire")


class _Deeds:
    """Counts what the player's character really does, as the game reports it."""

    def __init__(self, *names: str) -> None:
        self.count = 0
        self._names = names
        self._id = 0

    def __enter__(self) -> _Deeds:
        self._id = bus.subscribe("actor_action", self._note)
        return self

    def __exit__(self, *_: object) -> None:
        bus.unsubscribe(self._id)

    def _note(self, event: EventContext) -> None:
        at = event.payload
        if at.get("actor_id") == PLAYER_FORM_ID and at.get("action_name") in self._names:
            self.count += 1

    async def reach(self, count: int, seconds: float) -> bool:
        """Wait until there were this many."""
        end = time.monotonic() + seconds
        while self.count < count and time.monotonic() < end:
            await _wait(0.05)
        return self.count >= count


async def attack(target: Place | None = None, *, times: int = 1, power: bool = False) -> bool:
    """Swing the weapon in the right hand, at a target if given. Draws it first.

    True when the character swung every time, whether it hit or not.
    """
    if not await _draw():
        return False
    if isinstance(target, str):
        target = find(target)
    if target is not None and not await look_at(target):
        return False
    # A foe does not stand still: the view stays on it through the whole swing.
    hold = focus(target) if isinstance(target, int) else nullcontext()
    with hold, _Deeds(*_SWINGS) as deeds:
        for _ in range(max(1, times)):
            before = deeds.count
            for _ in range(3):  # a press while the last swing still ends is lost
                if target is not None and _spot(target) is None:
                    return False
                await press("attack", 0.7 if power else 0.1)  # a tap of one frame does nothing
                if await deeds.reach(before + 1, 0.9):
                    break
            else:
                return False
            await _wait(0.8 if power else 0.4)
    return True


async def fight(target: int | str, *, ranged: bool = False, timeout: float = 60.0) -> bool:
    """Fight an actor until it is dead (then True): keep close to it, or shoot when `ranged`."""
    if isinstance(target, str):
        target = find(target)
    end = time.monotonic() + timeout
    blows = missed = 0
    while time.monotonic() < end:
        foe, me, ui = get_actor(target), get_player(), get_ui()
        if foe is not None and foe.is_dead:
            return True
        if foe is None or me is None or me.health <= 0.0 or (ui is not None and ui.is_paused):
            return False
        if missed > 4:  # nothing to strike with, or held by an animation
            return False
        if ranged:
            missed = 0 if await shoot(target) else missed + 1
            continue
        if _flat(me.pos, foe.pos) > 140.0:
            left = max(0.5, min(4.0, end - time.monotonic()))
            walk = await go(target, reach=110.0, timeout=left)
            if not walk and walk.reason not in ("timeout", "stuck", "no way"):
                return False
        blows += 1
        missed = 0 if await attack(target, power=blows % 4 == 0) else missed + 1
    return False


def _in_the_way(target: Place) -> int:
    """Somebody alive who stands on the line between the player and a target, or 0."""
    me, goal = get_player(), _spot(target)
    if me is None or goal is None:
        return 0
    dx, dy, far = goal.x - me.pos.x, goal.y - me.pos.y, _flat(me.pos, goal)
    if far < 1.0:
        return 0
    for ref in get_references_in_range(PLAYER_FORM_ID, far, 64, actors_only=True) or []:
        if ref.form_id in (PLAYER_FORM_ID, target) or ref.is_dead:
            continue
        x, y = ref.pos.x - me.pos.x, ref.pos.y - me.pos.y
        along, aside = (x * dx + y * dy) / far, abs(x * dy - y * dx) / far
        level = me.pos.z + (goal.z - me.pos.z) * along / far  # height of the line there
        if 0.0 < along < far - 60.0 and aside < 60.0 and abs(ref.pos.z - level) < 150.0:
            return ref.form_id
    return 0


async def shoot(target: Place | None = None, *, draw_time: float = 1.6) -> bool:
    """Draw the bow in hand (or load a crossbow), aim and let go. Aims straight at the target.

    True when the arrow left the bow. With somebody else on the line to the target it waits up to
    3 s for a clear shot, then puts the arrow away.
    """
    if isinstance(target, str):
        target = find(target)
    if not await _draw() or not (key := key_of("attack")):
        return False
    hold = focus(target) if isinstance(target, int) else nullcontext()
    with hold, _Deeds("bow_release") as deeds:
        with holding(key):
            await _wait(max(0.3, draw_time - 0.4))
            if target is not None:
                patience = time.monotonic() + 3.0
                while _in_the_way(target):
                    if time.monotonic() > patience:
                        await press("draw")
                        await _wait(0.5)
                        return False
                    await _wait(0.2)
                await look_at(target)
        shot = await deeds.reach(1, 1.0)
    await _wait(0.6)
    return shot


async def block(seconds: float = 1.0) -> bool:
    """Hold the block. True when the character did raise it."""
    if not await _draw() or not (key := key_of("block")):
        return False
    raised = False
    end = time.monotonic() + seconds
    with holding(key):
        while time.monotonic() < end:
            await _wait(0.1)
            me = None if raised else get_actor_extended(PLAYER_FORM_ID)
            raised = raised or (me is not None and me.is_blocking)
    return raised


async def shout(seconds: float = 1.2) -> bool:
    """Use the equipped shout or power. Held longer, the shout has more words.

    True when the voice was used: not while it recovers, nor with nothing equipped.
    """
    with _Deeds("voice_cast", "voice_fire") as deeds:
        return await press("shout", seconds) and await deeds.reach(1, 1.5)


async def jump() -> bool:
    return await press("jump")


async def sneak(on: bool = True) -> bool:
    """Start or stop sneaking. True when the player is as asked."""
    for _ in range(3):
        me = get_actor(PLAYER_FORM_ID)
        if me is not None and me.is_sneaking == on:
            return True
        await press("sneak")
        await _wait(0.7)
    me = get_actor(PLAYER_FORM_ID)
    return me is not None and me.is_sneaking == on
