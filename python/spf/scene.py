"""A place now and a place later: what appeared, vanished, moved or changed there, in words.

before = spf.take_scene(0x14, 1200)
...                                   # strike the barrel
print(before.changes())               # "gone: Barrel ...", "new: 6 x Plank", "Hulda sat down"
"""

from __future__ import annotations

import math
from collections import defaultdict
from collections.abc import Callable
from dataclasses import dataclass

from spf.api import get_actor, get_form_details
from spf.batch import Batch, read_many
from spf.types import PLAYER_FORM_ID, ActorSnapshot, NearbyRefSnapshot, RefDetailsSnapshot, Vec3

__all__ = ["Change", "Changes", "Scene", "SceneThing", "take_scene"]

_LIMIT = 256  # the most the game gives at once, so each group is asked for on its own
_GROUPS: dict[str, tuple[int, ...]] = {
    "people": (),
    "items": (23, 26, 27, 30, 32, 41, 42, 45, 46, 52),
    "things": (24, 28, 29, 36, 38, 39, 40),  # activators, chests, doors, movable statics, plants
    "walls": (34,),
    "lights": (31,),
}
_EDGE = 60.0  # who stands at the edge may step over it: that is no news


@dataclass(frozen=True, slots=True)
class SceneThing:
    """One thing or person of a scene."""

    form_id: int
    base_form_id: int
    name: str
    pos: Vec3
    angle: Vec3
    is_actor: bool
    group: str = "things"  # "people", "items", "things", "walls" or "lights"
    is_locked: bool = False
    is_dead: bool = False
    in_combat: bool = False
    pose: int = 0  # sit_sleep_state
    health: float = 0.0
    has_weapon_out: bool = False


@dataclass(frozen=True, slots=True)
class Change:
    """One difference. `kind`: "new", "gone", "moved", "turned" or "state"."""

    kind: str
    name: str
    text: str
    form_ids: tuple[int, ...]


@dataclass(frozen=True, slots=True)
class Changes:
    """Differences between two scenes; false when there are none. `print` them to read them."""

    items: tuple[Change, ...]

    def __bool__(self) -> bool:
        return bool(self.items)

    def of(self, kind: str) -> list[Change]:
        return [c for c in self.items if c.kind == kind]

    def __str__(self) -> str:
        return "\n".join(c.text for c in self.items) or "nothing changed"


@dataclass(frozen=True, slots=True)
class Scene:
    """Everything around a point at one moment, from `take_scene`."""

    origin: int
    center: Vec3
    radius: float
    reach: dict[str, float]  # of each group: less than `radius` when there were too many of them
    things: dict[int, SceneThing]

    def changes(self, later: Scene | None = None, *, moved: float = 4.0) -> Changes:
        """What is different in `later`, by default now. `moved`: shorter ways do not count."""
        later = later or take_scene(self.origin, self.radius)
        if later is None:  # the thing in the middle is gone itself: look from the player
            later = take_scene(PLAYER_FORM_ID, self.radius)
        if later is None:
            raise RuntimeError("the game did not answer: is it loading?")
        out: list[Change] = []
        gone = [t for i, t in self.things.items() if i not in later.things and later._holds(t)]
        new = [
            t
            for i, t in later.things.items()
            if i not in self.things and i != PLAYER_FORM_ID and self._holds(t)
        ]
        where = read_many([("get_ref_details", t.form_id) for t in gone]) if gone else []
        fate = {t.form_id: _fate(t, ref) for t, ref in zip(gone, where, strict=True)}
        out += _grouped("gone", gone, lambda t: fate[t.form_id])
        out += _grouped("new", new, lambda t: "came" if t.is_actor else "")
        for form_id, was in self.things.items():
            if (now := later.things.get(form_id)) is not None:
                out += _compare(was, now, moved)
        return Changes(tuple(out))

    def _holds(self, thing: SceneThing) -> bool:
        return _apart(self.center, thing.pos) < self.reach[thing.group] - _EDGE


def _apart(a: Vec3, b: Vec3) -> float:
    return math.dist((a.x, a.y, a.z), (b.x, b.y, b.z))


def _at(pos: Vec3) -> str:
    return f"({pos.x:.0f}, {pos.y:.0f}, {pos.z:.0f})"


def _fate(was: SceneThing, now: RefDetailsSnapshot | None) -> str:
    if now is None or not now.valid:
        return "deleted"
    if now.is_disabled:
        return "disabled"
    away = _apart(was.pos, now.pos)
    return f"now {away:.0f} away" if away > _EDGE else "not found around, though it exists"


def _grouped(
    kind: str, things: list[SceneThing], note: Callable[[SceneThing], str]
) -> list[Change]:
    """Twenty splinters are one line."""
    groups: dict[tuple[str, str], list[SceneThing]] = defaultdict(list)
    for thing in things:
        groups[thing.name, note(thing)].append(thing)
    out = []
    for (name, why), those in groups.items():
        first = those[0]
        count = f"{len(those)} x " if len(those) > 1 else ""
        text = f"{kind}: {count}{name} 0x{first.form_id:X} at {_at(first.pos)}"
        ids = tuple(t.form_id for t in those)
        out.append(Change(kind, name, text + (f", {why}" if why else ""), ids))
    return out


def _compare(was: SceneThing, now: SceneThing, moved: float) -> list[Change]:
    out: list[Change] = []
    who = f"{now.name} 0x{now.form_id:X}"

    def add(kind: str, text: str) -> None:
        out.append(Change(kind, now.name, f"{who} {text}", (now.form_id,)))

    way = _apart(was.pos, now.pos)
    if way > moved:
        up = now.pos.z - was.pos.z
        height = f", {abs(up):.0f} {'up' if up > 0 else 'down'}" if abs(up) > moved else ""
        add("moved", f"moved {way:.0f}{height} to {_at(now.pos)}")
    elif not now.is_actor:
        turn = max(
            abs(math.remainder(b - a, math.tau))
            for a, b in zip(
                (was.angle.x, was.angle.y, was.angle.z),
                (now.angle.x, now.angle.y, now.angle.z),
                strict=True,
            )
        )
        if turn > 0.1:
            add("turned", f"turned by {math.degrees(turn):.0f} degrees")
    if was.is_locked != now.is_locked:
        add("state", "is locked now" if now.is_locked else "is unlocked now")
    if not now.is_actor:
        return out
    if now.is_dead and not was.is_dead:
        add("state", "died")
    elif not now.is_dead:
        if was.is_dead:
            add("state", "is alive again")
        if abs(now.health - was.health) >= 1.0:
            add("state", f"health {was.health:.0f} -> {now.health:.0f}")
        if was.in_combat != now.in_combat:
            add("state", "began to fight" if now.in_combat else "stopped fighting")
        if was.has_weapon_out != now.has_weapon_out:
            add("state", "drew a weapon" if now.has_weapon_out else "put the weapon away")
        if _pose(was.pose) != _pose(now.pose):
            add("state", f"{_pose(was.pose)} -> {_pose(now.pose)}")
    return out


def _pose(state: int) -> str:
    return "stands" if not state else "sits" if state < 5 else "lies"


def _file(model: str) -> str:
    return model.replace("/", "\\").rsplit("\\", 1)[-1]


def _middle(ref: RefDetailsSnapshot) -> SceneThing:
    form = None if ref.name else get_form_details(ref.base_form_id)
    model = _file(form.model) if form is not None else ""
    actor = get_actor(ref.form_id) if ref.is_actor else None
    return SceneThing(
        form_id=ref.form_id,
        base_form_id=ref.base_form_id,
        name=ref.name or model or f"base 0x{ref.base_form_id:X}",
        pos=ref.pos,
        angle=ref.angle,
        is_actor=ref.is_actor,
        group="people" if ref.is_actor else "things",
        is_locked=ref.is_locked,
        is_dead=ref.is_dead,
        in_combat=actor is not None and actor.is_in_combat,
        pose=actor.sit_sleep_state if actor is not None else 0,
        health=actor.health if actor is not None else 0.0,
        has_weapon_out=actor is not None and actor.is_weapon_drawn,
    )


def take_scene(around: int = PLAYER_FORM_ID, radius: float = 1500.0) -> Scene | None:
    """Remember what is around a person or a thing now, to compare with later.

    The game tells about 256 things of a group at most: `Scene.reach` of a group is smaller when
    there are more. Things without a name are called by the file of their model; invisible markers
    are left out. Costs about four frames.
    """
    with Batch() as batch:
        batch.get_ref_details(int(around))
        for types in _GROUPS.values():
            batch.get_references_in_range(
                int(around),
                float(radius),
                _LIMIT,
                actors_only=not types,
                base_form_types=list(types),
            )
    first = batch.run()
    here: RefDetailsSnapshot | None = first[0]
    if here is None or any(part is None for part in first[1:]):
        return None
    found: list[NearbyRefSnapshot] = []
    groups: list[str] = []
    reach: dict[str, float] = {}
    for group, part in zip(_GROUPS, first[1:], strict=True):
        full = len(part) >= _LIMIT
        reach[group] = max(ref.distance for ref in part) if full else float(radius)
        found += part
        groups += [group] * len(part)
    more = read_many([("get_ref_details", ref.form_id) for ref in found])
    actors: list[ActorSnapshot | None] = [None] * len(found)
    people = [n for n, ref in enumerate(found) if ref.is_actor]
    if people:
        states = read_many([("get_actor", found[n].form_id) for n in people])
        for n, state in zip(people, states, strict=True):
            actors[n] = state
    nameless = list(dict.fromkeys(ref.base_form_id for ref in found if not ref.name))
    forms = read_many([("get_form_details", base) for base in nameless]) if nameless else []
    models = {
        base: _file(form.model) if form is not None else ""
        for base, form in zip(nameless, forms, strict=True)
    }
    things = {}
    for ref, group, details, actor in zip(found, groups, more, actors, strict=True):
        name = ref.name or models.get(ref.base_form_id, "") or f"base 0x{ref.base_form_id:X}"
        if "marker" in name.lower() and not ref.is_actor:
            continue
        if ref.form_id == PLAYER_FORM_ID != int(around):
            continue  # the player comes to do something here: no news
        things[ref.form_id] = SceneThing(
            form_id=ref.form_id,
            base_form_id=ref.base_form_id,
            name=name,
            pos=ref.pos,
            angle=details.angle if details is not None else Vec3(0.0, 0.0, 0.0),
            is_actor=ref.is_actor,
            group=group,
            is_locked=ref.is_locked,
            is_dead=ref.is_dead,
            in_combat=actor is not None and actor.is_in_combat,
            pose=actor.sit_sleep_state if actor is not None else 0,
            health=actor.health if actor is not None else 0.0,
            has_weapon_out=actor is not None and actor.is_weapon_drawn,
        )
    if int(around) != PLAYER_FORM_ID and here.valid and not here.is_disabled:
        things[int(around)] = _middle(here)  # the game leaves out the one it counts from
    return Scene(int(around), here.pos, float(radius), reach, things)
