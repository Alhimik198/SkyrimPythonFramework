"""What stands on a table or a shelf of the game, and which of it may be hidden to lay it anew."""

from __future__ import annotations

import math
from collections import Counter
from collections.abc import Sequence
from dataclasses import dataclass

from spf import _build_spots as spots
from spf.actor_ai import get_ref_details
from spf.api import get_inventory, get_references_in_range
from spf.catalog import PlaceableObject, get_object
from spf.space import _Frame
from spf.types import RefDetailsSnapshot, Vec3

MOST = 60  # things of one step
_BIG = 700.0  # longer than this it is a part of the building


@dataclass(frozen=True, slots=True)
class Item:
    ref: int
    name: str
    place: str = ""

    def __str__(self) -> str:
        return f"{self.name} 0x{self.ref:X}"


def _bottom(ref: RefDetailsSnapshot, thing: PlaceableObject) -> float:
    """The height of the lowest point, also of a bottle that lies on its side."""
    x, y, s = ref.angle.x, ref.angle.y, ref.scale or 1.0
    lean = abs(math.sin(y)), abs(math.cos(y) * math.sin(x)), math.cos(x) * math.cos(y)
    size, middle = thing.size, (thing.low.z + thing.high.z) / 2
    half = (lean[0] * size.x + lean[1] * size.y + abs(lean[2]) * size.z) / 2
    return ref.pos.z + (lean[2] * middle - half) * s


def _held_by(ref: RefDetailsSnapshot, thing: PlaceableObject, bottom: float) -> set[int]:
    """What is right under a thing; its own shape may be met first, so from two heights."""
    reach = max(min(thing.size.x, thing.size.y) * (ref.scale or 1.0) * 0.3, 1.0)
    frame = _Frame(ref.pos, ref.angle.z)
    rays = []
    for ahead, right in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
        at = frame.at(ahead * reach, right * reach, 0)
        for up in (3.0, -0.7):
            rays.append((Vec3(at.x, at.y, bottom + up), Vec3(at.x, at.y, bottom - 10)))
    return {hit.ref_id for hit in spots._cast(rays, "item") or [] if hit and hit.ref_id}


def standing_on(support: int) -> list[int]:
    """The references that stand on a thing, and those on top of them (bread on a plate)."""
    target = spots.pose_of(support)
    if target is None:
        raise ValueError(f"0x{support:X} is not loaded or has no known size")
    ahead, right = target.half
    low, top = target.foot.z, target.foot.z + target.height
    frame = _Frame(target.foot, target.yaw)
    reach = math.hypot(ahead, right) + target.height + 90
    held: dict[int, set[int]] = {}
    for near in get_references_in_range(support, reach, 256) or []:
        a, r, _ = frame.of(near.pos)
        inside = abs(a) < ahead + 8 and abs(r) < right + 8 and low + 5 < near.pos.z < top + 100
        if near.form_id == support or near.is_actor or not near.is_3d_loaded or not inside:
            continue
        ref, thing = get_ref_details(near.form_id), get_object(near.base_form_id)
        if ref is None or thing is None or thing.marker or max(_sides(thing)) < 1:
            continue
        bottom = _bottom(ref, thing)
        held[near.form_id] = _held_by(ref, thing, bottom)
        if abs(bottom - top) < 6:
            held[near.form_id].add(support)
    out: list[int] = []
    known = {support}
    while new := [ref for ref, by in held.items() if ref not in known and by & known]:
        out += new
        known |= set(new)
    return out


def _sides(thing: PlaceableObject) -> tuple[float, float, float]:
    return thing.size.x, thing.size.y, thing.size.z


def why_not(ref_id: int, placed: dict[int, str]) -> str:
    """Why a thing must stay where it is; "" when it may be hidden."""
    if ref_id in placed:
        return placed[ref_id]
    ref = get_ref_details(ref_id)
    if ref is None or not ref.is_3d_loaded:
        return "it is not here"
    if ref.is_actor:
        return "somebody, no thing"
    if ref_id >> 24 == 0xFF:
        return "it came into the game while playing: the player may have dropped it"
    if ref.has_quest_object:
        return "a quest needs it"
    thing = get_object(ref.base_form_id)
    if thing is None or thing.marker:
        return "no thing of furnishing"
    if thing.kind == "door":
        return "a door"
    if thing.scripted and thing.kind == "activator":
        return "it does something in the game"
    if max(_sides(thing)) * (ref.scale or 1.0) > _BIG:
        return "a part of the building"
    if thing.kind == "container" and get_inventory(ref_id, 1) != []:
        return "it has contents"
    return ""


def choose(
    refs: Sequence[int], placed: dict[int, str], keep: Sequence[int] = ()
) -> tuple[list[Item], list[str]]:
    """Which of these may be hidden, and in words which stay and why."""
    out, stay = [], []
    for ref_id in dict.fromkeys(refs):
        if ref_id in keep:
            continue
        ref = get_ref_details(ref_id)
        item = Item(ref_id, _name(ref), ref.location_name if ref is not None else "")
        if why := why_not(ref_id, placed):
            stay.append(f"{item}: {why}")
        else:
            out.append(item)
    return out, stay


def _name(ref: RefDetailsSnapshot | None) -> str:
    if ref is None:
        return "something"
    thing = get_object(ref.base_form_id)
    return ref.name or (thing.title if thing is not None else "") or ref.base_editor_id or "a thing"


def listed(items: Sequence[Item]) -> str:
    """Names with their ids, the same ones together."""
    names = Counter(item.name for item in items)
    words = []
    for name in names:
        ids = ", ".join(f"0x{item.ref:X}" for item in items if item.name == name)
        words.append(f"{name} ({ids})")
    return "; ".join(words)
