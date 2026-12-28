"""Sentries: code in the game notices what looks broken, so that nobody has to stare at it.

sentry = spf.post_sentry(2500)
...                              # play the scene
for alarm in sentry.read():
    print(alarm)                 # "12s Hulda 0x1A66E falls: 1400 down in 2 s"
sentry.stop()
"""

from __future__ import annotations

import math
import time
from collections import deque
from dataclasses import dataclass, field

from spf.api import get_actor, get_references_in_range, is_game_paused
from spf.events import bus
from spf.observe import cast_ray, get_active_clips
from spf.tasks import sleep, spawn_task
from spf.types import PLAYER_FORM_ID, ActorSnapshot, EventContext, NearbyRefSnapshot, Vec3

__all__ = ["Alarm", "Sentry", "post_sentry"]

_EVERY = 0.5  # seconds between two looks
_FALL = 700.0  # units down within _FALL_TIME: more than any jump or stairs
_FALL_TIME = 2.0
_WAYS = ("walk", "run", "sprint")
_ON_THE_SPOT = 5.0  # seconds of walking without getting anywhere
_FROZEN = 6.0  # seconds without any movement in the animation
_STANDSTILL = 0.7  # seconds between two turns of the scripts


@dataclass(frozen=True, slots=True)
class Alarm:
    """Something that looks broken. `kind`: "falls", "no floor", "walks on the spot", "frozen"
    or "standstill". `form_id` is who it is about, 0 for the game itself."""

    seconds: float
    kind: str
    text: str
    form_id: int = 0

    def __str__(self) -> str:
        return f"{self.seconds:.0f}s {self.text}"


@dataclass(slots=True)
class _Seen:
    trail: deque[tuple[float, Vec3]] = field(default_factory=lambda: deque(maxlen=12))
    walks_since: float = 0.0
    walks_from: Vec3 | None = None
    clips: tuple[tuple[str, float], ...] = ()
    clips_since: float = 0.0
    no_floor: int = 0


class Sentry:
    """Watches the people around the player, from `post_sentry`."""

    def __init__(self, radius: float, people: int) -> None:
        self._radius, self._people = radius, people
        self._began = time.monotonic()
        self._alarms: deque[Alarm] = deque(maxlen=60)
        self._told: dict[tuple[int, str], float] = {}
        self._seen: dict[int, _Seen] = {}
        self._turn = 0
        self._handler = bus.subscribe("game_pre_load", self._on_load)
        self._task = spawn_task(self._stand(), name="sentry", session_bound=False)

    def read(self) -> list[Alarm]:
        """Alarms since the last `read`, oldest first. The same one is not repeated for 30 s."""
        found = list(self._alarms)
        self._alarms.clear()
        return found

    def stop(self) -> None:
        self._task.cancel()
        bus.unsubscribe(self._handler)

    def _on_load(self, _event: EventContext) -> None:
        self._seen.clear()

    def _tell(self, kind: str, text: str, form_id: int = 0) -> None:
        now = time.monotonic()
        if now - self._told.get((form_id, kind), -math.inf) >= 30.0:
            self._told[form_id, kind] = now
            self._alarms.append(Alarm(now - self._began, kind, text, form_id))

    async def _stand(self) -> None:
        while True:
            asked = time.monotonic()
            await sleep(_EVERY, pause_in_menus=False)
            late = time.monotonic() - asked - _EVERY
            if is_game_paused():
                self._seen.clear()  # time stood still: nothing can be compared
                continue
            if late > _STANDSTILL:
                self._tell("standstill", f"the game or its scripts stood still for {late:.1f} s")
                self._seen.clear()
                continue
            found = get_references_in_range(
                PLAYER_FORM_ID, self._radius, self._people, actors_only=True
            )
            if found is not None:
                self._look([ref for ref in found if ref.is_3d_loaded and not ref.is_dead])

    def _look(self, people: list[NearbyRefSnapshot]) -> None:
        now = time.monotonic()
        here = {ref.form_id for ref in people}
        for gone in self._seen.keys() - here:
            del self._seen[gone]
        for ref in people:
            seen = self._seen.setdefault(ref.form_id, _Seen())
            seen.trail.append((now, ref.pos))
            before = [p for t, p in seen.trail if now - t <= _FALL_TIME]
            down = before[0].z - ref.pos.z
            far = math.hypot(before[0].x - ref.pos.x, before[0].y - ref.pos.y)
            # A teleport goes sideways too; what flies is not seen to fall this straight
            if down > _FALL and far < down:
                self._tell("falls", f"{_who(ref)} falls: {down:.0f} down", ref.form_id)
        if people:  # the animation of one person a turn: each question takes a frame
            self._turn = (self._turn + 1) % len(people)
            self._check(people[self._turn], now)

    def _check(self, ref: NearbyRefSnapshot, now: float) -> None:
        actor, clips = get_actor(ref.form_id), get_active_clips(ref.form_id)
        if actor is None or actor.is_dead or clips is None:
            return
        seen, playing = self._seen[ref.form_id], [c for c in clips if not c.finished]
        shape = tuple(sorted((c.animation, round(c.time, 2)) for c in playing))
        if shape != seen.clips or not seen.clips_since:
            seen.clips, seen.clips_since = shape, now
        elif now - seen.clips_since > _FROZEN:
            what = "no animation plays" if not shape else "its animation stands still"
            self._tell("frozen", f"{_who(ref)} is frozen: {what}", ref.form_id)
        walks = any(w in c.animation.lower() for c in playing for w in _WAYS)
        start = seen.walks_from
        if not walks or start is None or _flat(start, ref.pos) > 40.0:
            seen.walks_from, seen.walks_since = (ref.pos if walks else None), now
        elif now - seen.walks_since > _ON_THE_SPOT:
            self._tell("walks on the spot", f"{_who(ref)} walks but stays in place", ref.form_id)
        self._floor(ref, actor, seen)

    def _floor(self, ref: NearbyRefSnapshot, actor: ActorSnapshot, seen: _Seen) -> None:
        if actor.is_swimming or actor.sit_sleep_state:
            return
        at = ref.pos
        hit = cast_ray((at.x, at.y, at.z + 70.0), (at.x, at.y, at.z - 3000.0), "body")
        if hit is None:
            return
        seen.no_floor = 0 if hit else seen.no_floor + 1
        if seen.no_floor >= 2:
            self._tell("no floor", f"{_who(ref)} has no floor under the feet", ref.form_id)


def _who(ref: NearbyRefSnapshot) -> str:
    name = "the player" if ref.form_id == PLAYER_FORM_ID else ref.name
    return f"{name} 0x{ref.form_id:X} at ({ref.pos.x:.0f}, {ref.pos.y:.0f}, {ref.pos.z:.0f})"


def _flat(a: Vec3, b: Vec3) -> float:
    return math.hypot(a.x - b.x, a.y - b.y)


def post_sentry(radius: float = 2500.0, *, people: int = 24) -> Sentry:
    """Watch the nearest `people` around the player for what looks broken: somebody falls out of
    the world, stands over nothing, walks on the spot or is frozen; the game stands still.

    Costs two or three frames of the script thread every half a second. Call `stop` when done.
    """
    return Sentry(float(radius), max(1, int(people)))
