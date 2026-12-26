"""Part of spf.player. Hearing and touch: what sounds and from where, what the player is against."""

from __future__ import annotations

import math
from dataclasses import dataclass

from spf._player_body import _body, _towards
from spf._player_sight import _SIDES, _apart, _flat
from spf._player_ui import get_ui
from spf.actor_ai import get_ref_details
from spf.api import get_player, get_references_in_range
from spf.observe import SoundSnapshot, cast_rays, get_recent_sounds
from spf.types import PLAYER_FORM_ID, ActorSnapshot, Vec3

_NEAR_SOURCE = 170.0  # a sound comes from the feet, the mouth or the hands of somebody
_WALK_ON = 120.0  # who made it has gone on since, so many units a second
_RUN_ON = 400.0  # the player runs
_REACH = 45.0
_KNEE, _HEAD = 32.0, 110.0


def _side(me: ActorSnapshot, at: Vec3) -> str:
    """Where a point lies, counted from where the player faces."""
    side = _SIDES[
        round((math.atan2(at.x - me.pos.x, at.y - me.pos.y) - me.angle.z) / (math.pi / 4)) % 8
    ]
    up = at.z - me.pos.z
    if abs(up) > 200.0 and abs(up) > _flat(me.pos, at) * 0.5:
        return f"{side}, {'above' if up > 0 else 'below'}"
    return side


@dataclass(frozen=True, slots=True)
class Heard:
    """A sound, from `listen`. `source_id` is who stands where it sounds, 0 when nobody does.

    `kind`: "voice", "steps", or what the game calls the sort of the sound. `times` counts equal
    sounds of one source, `ago` is the time since the last one began.
    """

    kind: str
    source_id: int
    source: str
    side: str
    distance: float
    ago: float
    times: int
    text: str = ""

    def __str__(self) -> str:
        who = self.source or "somewhere"
        many = f" x{self.times}" if self.times > 1 else ""
        said = f": {self.text}" if self.text else ""
        return f"{self.kind}{many}, {who}, {self.distance:.0f} {self.side}{said}"


def _kind(sound: SoundSnapshot) -> str:
    # The game gives spoken lines no name, no sort and no descriptor, and them alone.
    if not (sound.descriptor_id or sound.category or sound.name):
        return "voice"
    sort = sound.category.removeprefix("$").removeprefix("AOS_")
    low = f"{sort} {sound.name}".casefold()
    if "foot" in low or "шаг" in low:
        return "steps"
    if low.startswith("audiocategory"):  # a rule of the mixer, not a sort of sound
        return sound.name or "sound"
    return sort or sound.name or "sound"


def listen(seconds: float = 5.0, radius: float = 2500.0) -> list[Heard] | None:
    """What was heard around the player in the last `seconds`: the sort of sound, who makes it and
    on which side. Nearest first; the player's own sounds are left out.

    The first call only begins to listen; a minute after the last one it ends. The source is a
    guess: whoever stands where it sounded.
    """
    me, sounds = get_player(), get_recent_sounds(seconds, radius)
    if me is None or sounds is None:
        return None
    people = get_references_in_range(PLAYER_FORM_ID, radius, 64, actors_only=True) or []
    people = [p for p in people if p.form_id != PLAYER_FORM_ID]
    ui = get_ui()
    lines = dict(ui.subtitles) if ui else {}
    groups: dict[tuple[str, int, str], tuple[SoundSnapshot, str, str, int]] = {}
    for sound in sounds:
        by = min(people, key=lambda p, sound=sound: _apart(p.pos, sound.pos), default=None)
        kind = _kind(sound)
        near = _NEAR_SOURCE + (min(sound.age, 5.0) * _WALK_ON if kind == "steps" else 0.0)
        if "ambien" in kind.casefold():  # wind and water, whoever stands there
            near = 0.0
        if by is not None and _apart(by.pos, sound.pos) > near:
            by = None
        own = _apart(me.pos, sound.pos)
        if "player" in sound.category.casefold():
            continue
        mine = _NEAR_SOURCE + (sound.age * _RUN_ON if kind == "steps" else 0.0)
        if own < mine and (by is None or _apart(by.pos, sound.pos) > own):
            continue
        side = _side(me, sound.pos)
        key = (kind, by.form_id if by else 0, "" if by else side)
        times = groups[key][3] if key in groups else 0
        groups[key] = (sound, by.name if by else "", side, times + 1)  # the latest one counts
    heard = [
        Heard(
            kind,
            who,
            name,
            side,
            sound.distance,
            sound.age,
            times,
            lines.get(who, "") if kind == "voice" and sound.is_playing else "",
        )
        for (kind, who, _), (sound, name, side, times) in groups.items()
    ]
    return sorted(heard, key=lambda h: h.distance)


@dataclass(frozen=True, slots=True)
class Touch:
    """What the player's body is against, from `touching`. `print` it to read it.

    `ground_id` and the ids in `against` are references, 0 for the land or a part of the building.
    """

    ground_id: int
    ground: str
    height: float  # of the feet over the ground: more than a step means the player is in the air
    against: tuple[tuple[str, int, str], ...]  # side, FormID, what it is

    def __str__(self) -> str:
        on = f"stands on {self.ground}" if self.height < 40.0 else "in the air"
        return "; ".join([on, *(f"{side}: {what}" for side, _, what in self.against)])


def _what(ref_id: int, low_only: bool) -> str:
    ref = get_ref_details(ref_id) if ref_id else None
    name = ref.name if ref else ""
    if ref is not None and ref.is_actor:
        return name or "somebody"
    thing = name or "a wall or a thing without a name"
    return f"{thing}, low: may be jumped over" if low_only else thing


def touching(reach: float = _REACH) -> Touch | None:
    """What the player stands on and what is within `reach` ahead, behind and at the sides.

    Tells why a step leads nowhere. All in one frame, the names cost a little more.
    """
    me = get_player()
    if me is None:
        return None
    at = me.pos
    sides = {"ahead": 0.0, "right": math.pi / 2, "behind": math.pi, "left": -math.pi / 2}
    rays = [(Vec3(at.x, at.y, at.z + 50.0), Vec3(at.x, at.y, at.z - 400.0))]
    for turn in sides.values():
        rays += _body(at, _towards(at, me.angle.z + turn, reach))
    hits = cast_rays(rays, "body")
    if hits is None:
        return None
    ground, against = hits[0], []
    size = (len(hits) - 1) // len(sides)
    for i, side in enumerate(sides):
        way = hits[1 + i * size : 1 + (i + 1) * size]
        met = [hit for hit in way if hit]
        if met:
            nearest = min(met, key=lambda hit: hit.distance)
            low = all(hit.pos.z - at.z < (_KNEE + _HEAD) / 2 for hit in met)
            against.append((side, nearest.ref_id, _what(nearest.ref_id, low)))
    under = get_ref_details(ground.ref_id) if ground and ground.ref_id else None
    name = under.name if under else ""
    height = ground.distance - 50.0 if ground else 400.0
    return Touch(ground.ref_id, name or "the ground", max(height, 0.0), tuple(against))
