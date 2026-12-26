"""Part of spf.player. Where the player looks, what is around and what state the player is in."""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass

from spf import _undo
from spf._backend import get_backend
from spf._player_ui import _wait
from spf.actor_ai import get_ref_details, has_line_of_sight
from spf.api import (
    get_actor,
    get_actor_extended,
    get_camera,
    get_form_details,
    get_player,
    get_references_in_range,
    get_world,
)
from spf.observe import get_node_positions
from spf.types import PLAYER_FORM_ID, SIT_SLEEP_SITTING, Vec3

Place = int | str | Sequence[float] | Vec3
"""A FormID, a name to `find`, or a point."""


def look(yaw: float, pitch: float = 0.0, *, glide: float = 0.0) -> bool:
    """Turn the player and the view; radians, `pitch` > 0 looks down.

    At once, or smoothly with `glide`: the view is there after about three times that many seconds.
    """
    return bool(get_backend().player_look(float(yaw), float(pitch), float(glide)))


def set_first_person(first: bool = True) -> bool:
    return bool(get_backend().player_view(bool(first)))


def set_game_speed(multiplier: float = 1.0) -> bool:
    """Speed of the whole game, 1 = normal. The player's keys and scripts do not speed up. It is
    normal again when your module is unloaded or a save is loaded."""
    if multiplier == 1.0:
        _undo.forget(("game speed",))
    else:
        _undo.remember(("game speed",), lambda: get_backend().player_game_speed(1.0))
    return bool(get_backend().player_game_speed(float(multiplier)))


def find(name: str, radius: float = 8000.0) -> int:
    """FormID of the nearest thing with this name or a part of it, or 0. People come first."""
    wanted = name.casefold()
    for people in (True, False):
        kinds = None if people else list(_KINDS)
        found = (
            get_references_in_range(
                PLAYER_FORM_ID, radius, 256, actors_only=people, base_form_types=kinds
            )
            or []
        )
        fits = [ref for ref in found if wanted in ref.name.casefold()]
        fits = [ref for ref in fits if ref.form_id != PLAYER_FORM_ID]
        if fits:
            return min(fits, key=lambda ref: (ref.name.casefold() != wanted, ref.distance)).form_id
    return 0


def _spot(target: Place, *, face: bool = False) -> Vec3 | None:
    if isinstance(target, str):
        target = find(target)
    if isinstance(target, Vec3):
        return target
    if not isinstance(target, int):
        x, y, z = target
        return Vec3(float(x), float(y), float(z))
    if face:
        head = (get_node_positions(target, ("head",)) or {}).get("head")
        if head is not None:
            return head
    ref = get_ref_details(target)
    return ref.pos if ref else None


def _flat(a: Vec3, b: Vec3) -> float:
    return math.hypot(a.x - b.x, a.y - b.y)


def _apart(a: Vec3, b: Vec3) -> float:
    return math.dist((a.x, a.y, a.z), (b.x, b.y, b.z))


async def look_at(target: Place) -> bool:
    """Turn the view to a reference (its face, if it has one) or a point."""
    if isinstance(target, str):
        target = find(target)
    for glide in (0.1, 0.1, 0.1, 0.0):  # the camera moves as it turns
        goal, camera = _spot(target, face=True), get_camera()
        if goal is None or camera is None:
            return False
        dx, dy = goal.x - camera.pos.x, goal.y - camera.pos.y
        pitch = -math.atan2(goal.z - camera.pos.z, math.hypot(dx, dy))
        if not look(math.atan2(dx, dy), pitch, glide=glide):
            return False
        await _wait(0.12 if glide else 0.03)
    return True


# -- Looking around --------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Seen:
    """Something near the player. `side` counts from where the player faces, "ahead" to "behind"."""

    form_id: int
    name: str
    kind: str
    distance: float
    side: str
    in_sight: bool
    note: str = ""


@dataclass(frozen=True, slots=True)
class Around:
    """What `look_around` found, nearest first. `print` it to read it."""

    place: str
    hour: float
    seen: tuple[Seen, ...]

    def of(self, kind: str) -> list[Seen]:
        """Only one kind: "person", "door", "container", "seat", "plant", "item", "other"."""
        return [thing for thing in self.seen if thing.kind == kind]

    def __str__(self) -> str:
        lines = [f"{self.place}, {int(self.hour):02}:{int(self.hour % 1 * 60):02}"]
        for s in self.seen:
            note = "".join(
                (f", {s.note}" if s.note else "", "" if s.in_sight else ", out of sight")
            )
            lines.append(f"  {s.kind} {s.name} 0x{s.form_id:X}: {s.distance:.0f} {s.side}{note}")
        return "\n".join(lines)


_KINDS = {29: "door", 28: "container", 40: "seat", 38: "plant", 39: "plant", 24: "other"}
_KINDS |= dict.fromkeys((23, 26, 27, 30, 32, 41, 42, 45, 46, 52), "item")
_SIDES = ("ahead", "ahead right", "right", "behind right", "behind")
_SIDES += ("behind left", "left", "ahead left")


def look_around(radius: float = 1500.0, *, limit: int = 12) -> Around | None:
    """What a person would notice: people, doors, containers, seats, plants and things nearby.

    At most `limit` of each kind, and only those with a name. `in_sight` is for what lies ahead:
    turn with `look_at` to see the rest.
    """
    me, world = get_actor(PLAYER_FORM_ID), get_world()
    if me is None or world is None:
        return None
    people = get_references_in_range(PLAYER_FORM_ID, radius, 64, actors_only=True) or []
    things = (
        get_references_in_range(PLAYER_FORM_ID, radius, 256, base_form_types=list(_KINDS)) or []
    )
    seen: list[Seen] = []
    counts: dict[str, int] = {}
    for ref in sorted((*people, *things), key=lambda r: r.distance):
        kind = "person" if ref.is_actor else _KINDS.get(ref.base_form_type, "other")
        if ref.form_id == PLAYER_FORM_ID or not ref.name or ref.is_disabled:
            continue
        if counts.get(kind, 0) >= limit:
            continue
        counts[kind] = counts.get(kind, 0) + 1
        yaw = math.atan2(ref.pos.x - me.pos.x, ref.pos.y - me.pos.y) - me.angle.z
        side = _SIDES[round(yaw / (math.pi / 4)) % 8]
        note = "locked" if ref.is_locked else ""
        if ref.is_actor and (actor := get_actor(ref.form_id)) is not None:
            note = "dead" if actor.is_dead else "fighting" if actor.is_in_combat else ""
            note = note or ("sitting" if actor.sit_sleep_state == SIT_SLEEP_SITTING else "")
        # The game sees nothing behind the player, and each question to it takes a frame.
        visible = side.startswith("ahead") and bool(has_line_of_sight(PLAYER_FORM_ID, ref.form_id))
        seen.append(Seen(ref.form_id, ref.name, kind, ref.distance, side, visible, note))
    place = world.cell_name or world.location_name or world.worldspace_name
    return Around(place, world.game_hour, tuple(seen))


@dataclass(frozen=True, slots=True)
class Me:
    """The player's own state, from `about_me`. `print` it to read it."""

    place: str
    hour: float
    health: float
    magicka: float
    stamina: float  # these three from 0 to 1
    gold: int
    right_hand: str
    left_hand: str
    states: tuple[str, ...]

    def __str__(self) -> str:
        hands = f"right {self.right_hand or 'empty'}, left {self.left_hand or 'empty'}"
        return (
            f"{self.place}, {int(self.hour):02}:{int(self.hour % 1 * 60):02}; "
            f"health {self.health:.0%}, magicka {self.magicka:.0%}, stamina {self.stamina:.0%}; "
            f"{self.gold} gold; {hands}; {', '.join(self.states) or 'calm'}"
        )


def _form_name(form_id: int) -> str:
    form = get_form_details(form_id) if form_id else None
    return form.name if form else ""


def about_me() -> Me | None:
    """Where the player is, how it feels and what it holds."""
    me, more, world = get_player(), get_actor_extended(PLAYER_FORM_ID), get_world()
    if me is None or more is None or world is None:
        return None
    states = {
        "dead": me.is_dead,
        "fighting": me.is_in_combat,
        "sneaking": me.is_sneaking,
        "sitting": me.sit_sleep_state == SIT_SLEEP_SITTING,
        "swimming": me.is_swimming,
        "weapon drawn": me.is_weapon_drawn,
        "riding": more.is_on_mount,
        "overloaded": more.is_over_encumbered,
        "trespassing": more.is_trespassing,
    }
    return Me(
        place=world.cell_name or world.location_name or world.worldspace_name,
        hour=world.game_hour,
        health=me.health_pct,
        magicka=me.magicka_pct,
        stamina=me.stamina_pct,
        gold=me.gold_count,
        right_hand=_form_name(more.equipped_right_form_id),
        left_hand=_form_name(more.equipped_left_form_id),
        states=tuple(name for name, on in states.items() if on),
    )
