"""Who is around, whom they belong to and what they see: for crime, gossip and the like."""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass

from spf.api import get_references_in_range
from spf.batch import Batch
from spf.observe import cast_rays
from spf.types import PLAYER_FORM_ID, SIT_SLEEP_SITTING, Vec3

_EYES = 110.0  # above the feet of somebody who stands
_SITS = 80.0
_SHORT = 25.0  # a ray may end on the shelf the thing stands on
_NOTICES = 900.0  # the plain line of sight counts only this near


@dataclass(frozen=True, slots=True)
class Onlooker:
    """An adult who is awake and minds their own life. `law` is the crime faction of their hold."""

    form_id: int
    base_form_id: int
    name: str
    pos: Vec3
    distance: float
    facing: float  # radians, as `angle.z`
    is_sitting: bool
    is_guard: bool
    factions: frozenset[int]
    law: int
    sees_player: bool

    def owns(self, owner_form_id: int) -> bool:
        """Whether a thing of this owner, an NPC or a faction, is theirs."""
        return bool(owner_form_id) and (
            owner_form_id == self.base_form_id or owner_form_id in self.factions
        )

    def looks_towards(self, pos: Vec3 | Sequence[float], angle: float = 100.0) -> bool:
        """Whether the place is before them, within `angle` degrees to either side."""
        x, y, _z = _xyz(pos)
        turn = math.atan2(x - self.pos.x, y - self.pos.y) - self.facing
        return abs(math.remainder(turn, math.tau)) <= math.radians(angle)


def _xyz(pos: Vec3 | Sequence[float]) -> tuple[float, float, float]:
    return (pos.x, pos.y, pos.z) if isinstance(pos, Vec3) else (pos[0], pos[1], pos[2])


def onlookers(radius: float = 2000.0, *, center: int = PLAYER_FORM_ID) -> list[Onlooker] | None:
    """People around `center` who could notice something, the nearest first.

    Left out: children, animals, the dead and the sleeping, those who fight, the player's followers
    and those who play a part in a scene. One batch for all, so a crowd costs as much as one person.
    `None` when the game did not answer.
    """
    refs = get_references_in_range(center, radius, 64, actors_only=True)
    if refs is None:
        return None
    refs = [r for r in refs if r.form_id != PLAYER_FORM_ID and not (r.is_dead or r.is_disabled)]
    with Batch() as b:
        asked = [
            (
                r,
                b.get_actor(r.form_id),
                b.get_actor_extended(r.form_id),
                b.get_npc_ai_state(r.form_id),
                b.has_line_of_sight(r.form_id, PLAYER_FORM_ID),
                b.get_detection_level(r.form_id, PLAYER_FORM_ID),
                b.get_distance(r.form_id, PLAYER_FORM_ID),
            )
            for r in refs
        ]
    found = []
    for ref, actor_, more_, state_, sees_, level_, away_ in asked:
        actor, more, state = actor_.value, more_.value, state_.value
        if actor is None or more is None or state is None or state.scene_id:
            continue
        if "ActorTypeNPC" not in more.keywords or more.is_child:
            continue
        if (
            actor.is_in_combat
            or actor.is_player_teammate
            or actor.sit_sleep_state > SIT_SLEEP_SITTING
        ):
            continue
        near = away_.value is not None and away_.value < _NOTICES
        found.append(
            Onlooker(
                ref.form_id,
                actor.base_form_id,
                actor.name or ref.name,
                actor.pos,
                ref.distance,
                actor.angle.z,
                actor.sit_sleep_state != 0,
                actor.is_guard,
                frozenset(f.form_id for f in more.factions if f.rank >= 0),
                more.crime_faction_form_id,
                (level_.value or 0) > 0 or (sees_.value is True and near),
            )
        )
    return found


def who_sees_place(
    people: Sequence[Onlooker], pos: Vec3 | Sequence[float], *, within: float = 600.0
) -> list[Onlooker]:
    """Those of `people` who have the place before their eyes, even when nothing stands there."""
    x, y, z = _xyz(pos)
    near = [
        p
        for p in people
        if math.dist((p.pos.x, p.pos.y, p.pos.z), (x, y, z)) <= within and p.looks_towards(pos)
    ]
    if not near:
        return []
    rays = []
    for p in near:
        eyes = p.pos.z + (_SITS if p.is_sitting else _EYES)
        rays.append(((p.pos.x, p.pos.y, eyes), (x, y, z + 8.0)))
    hits = cast_rays(rays)
    if hits is None:
        return []
    return [
        p
        for p, ray, hit in zip(near, rays, hits, strict=True)
        if not hit.hit or hit.distance >= math.dist(*ray) - _SHORT
    ]


def guards_near(law: int, radius: float = 2500.0) -> list[Onlooker]:
    """Guards of this hold (`law` is its crime faction) around the player, the nearest first."""
    return [p for p in onlookers(radius) or [] if p.is_guard and p.law == law]
