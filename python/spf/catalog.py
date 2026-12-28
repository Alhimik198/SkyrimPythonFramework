"""What a place can be furnished with: every thing of the game and its mods, with its size."""

from __future__ import annotations

import re
from collections import Counter
from collections.abc import Iterable
from dataclasses import dataclass, replace

from spf._backend import get_backend
from spf.api import get_references_in_range
from spf.types import PLAYER_FORM_ID, Vec3

__all__ = ["PlaceableObject", "find_objects", "get_object"]

KINDS = {
    23: "scroll", 24: "activator", 26: "armor", 27: "book", 28: "container", 29: "door",
    30: "ingredient", 31: "light", 32: "item", 34: "static", 36: "movable", 38: "plant",
    39: "plant", 40: "furniture", 41: "weapon", 46: "food", 52: "soul gem",
}  # fmt: skip
_FALLING = {"scroll", "armor", "book", "ingredient", "item", "movable", "weapon", "food"}
_FALLING |= {"soul gem"}
_NOT_FOR_BUILDING = re.compile(r"marker|collision|trap|trigger|^fx|test|dummy|dontuse|delete")
_WORD = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[^\W\d_]+")


@dataclass(frozen=True, slots=True)
class PlaceableObject:
    """A form that can stand in the world. `low` and `high` are its corners around the origin."""

    form_id: int
    kind: str  # one of `spf.catalog.KINDS`
    name: str  # in the language of the game; "" for most statics
    editor_id: str  # "" for some kinds without a mod that keeps them (po3 Tweaks)
    plugin: str
    model: str
    scripted: bool
    marker: bool
    falls: bool  # it has weight and can be pushed; else it stays where it was put
    low: Vec3
    high: Vec3
    nearby: int = 0  # how many of them stand near; only from `find_objects`

    @property
    def size(self) -> Vec3:
        """Width, depth and height, 70 units are 1 m."""
        a, b = self.low, self.high
        return Vec3(b.x - a.x, b.y - a.y, b.z - a.z)

    @property
    def title(self) -> str:
        return self.name or self.editor_id or self.model.rsplit("\\", 1)[-1]

    def __str__(self) -> str:
        size = "x".join(f"{side / 0.7:.0f}" for side in (self.size.x, self.size.y, self.size.z))
        note = ", shines" if self.kind == "light" else ""
        note += ", can fall" if self.falls else ""
        note += ", has a script" if self.scripted else ""
        note += f", {self.nearby} near here" if self.nearby else ""
        names = " ".join(filter(None, (self.name, self.editor_id))) or self.title
        return f"0x{self.form_id:X} {names} [{self.plugin}], {self.kind}, {size} cm{note}"


class _Index:
    """The forms of a game do not change while it runs, so they are read once."""

    objects: dict[int, PlaceableObject] = {}
    words: dict[int, tuple[str, frozenset[str]]] = {}
    measured: set[int] = set()


def _words_of(one: PlaceableObject) -> tuple[str, frozenset[str]]:
    stem = one.model.replace("/", "\\").rsplit("\\", 1)[-1].rsplit(".", 1)[0]
    text = f"{one.name} {one.editor_id} {stem}"
    return text.casefold(), frozenset(word.casefold() for word in _WORD.findall(text))


def _index() -> dict[int, PlaceableObject]:
    if not _Index.objects:
        for row in get_backend().list_placeable() or ():
            form, kind, name, editor_id, plugin, model, scripted, marker, carried, box = row
            word = KINDS.get(kind, "item")
            falls = word in _FALLING or carried
            corners = Vec3(*box[:3]), Vec3(*box[3:])
            one = PlaceableObject(
                form, word, name, editor_id, plugin, model, scripted, marker, falls, *corners
            )
            _Index.objects[form] = one
            _Index.words[form] = _words_of(one)
    return _Index.objects


def _measured(one: PlaceableObject) -> PlaceableObject:
    """With the box of what is seen; the one in the plugin holds more, or is not there."""
    if one.form_id not in _Index.measured:
        _Index.measured.add(one.form_id)
        box = get_backend().measure_model(one.form_id)
        if box is not None:
            one = replace(one, low=Vec3(*box[:3]), high=Vec3(*box[3:]))
            _Index.objects[one.form_id] = one
    return _Index.objects[one.form_id]


def get_object(form_id: int) -> PlaceableObject | None:
    """One of them by the FormID of its base form, or None. Its model is loaded to measure it."""
    one = _index().get(int(form_id))
    return _measured(one) if one is not None else None


def _is_good(one: PlaceableObject) -> bool:
    if one.marker or (one.scripted and one.kind in ("activator", "door", "item")):
        return False
    return not _NOT_FOR_BUILDING.search(f"{one.editor_id.casefold()}")


def _score(wishes: Iterable[list[str]], text: str, words: frozenset[str]) -> float:
    """How well the best of the wishes is met; every word of it must be there."""
    best = 0.0
    for wish in wishes:
        points = 0.0
        for word in wish:
            if word in words:
                points += 3.0
            elif any(other.startswith(word) and len(other) < len(word) + 3 for other in words):
                points += 2.5  # "mugs"
            elif word in text:
                points += 1.0  # a cupboard is no cup
            else:
                break
        else:
            best = max(best, points / len(wish))
    return best


def _likeness(one: PlaceableObject, other: PlaceableObject) -> float:
    a, b = _Index.words[one.form_id][1], _Index.words[other.form_id][1]
    p, q = one.size, other.size
    if any(max(s, t) > 1.6 * min(s, t) + 6 for s, t in ((p.x, q.x), (p.y, q.y), (p.z, q.z))):
        return 0.0
    return 4.0 * len(a & b) / max(len(a | b), 1)


def find_objects(
    words: str = "",
    *,
    kind: str = "",
    max_size: float = 0.0,
    like: int = 0,
    near: int = PLAYER_FORM_ID,
    limit: int = 10,
) -> list[PlaceableObject]:
    """Things to build with, the best first; what already stands around `near` goes before.

    `words` are alternatives with commas between them ("candle, свеча, wall torch"); all words of
    one must be in the name, the editor id or the file of the model. Editor ids are English, so
    add English words. `kind` is one of `spf.catalog.KINDS`, `max_size` the longest side in units,
    `like` the FormID of a thing to find similar ones of the same size. Markers, levers and other
    things that work by a script are left out. The first call reads all forms and takes a moment.
    """
    objects = _index()
    wishes = [part.casefold().split() for part in words.split(",") if part.strip()]
    pattern = objects.get(int(like)) if like else None
    if not wishes and pattern is None:
        return []
    here = Counter(
        ref.base_form_id for ref in get_references_in_range(near, 3000.0, 256) or [] if ref
    )
    found: dict[tuple[str, str], tuple[float, PlaceableObject]] = {}
    for form, one in objects.items():
        if (kind and one.kind != kind) or form == like:
            continue
        score = _score(wishes, *_Index.words[form]) if wishes else 1.0
        if score and pattern is not None:
            alike = _likeness(pattern, one)
            score = score + alike if alike > 0.8 else 0.0
        if not score or not _is_good(one):
            continue
        count = here.get(form, 0)
        score += 1.0 + 0.2 * min(count, 5) if count else 0.0
        score += 0.0 if one.falls else 0.4
        score -= 0.3 if one.scripted else 0.0
        score -= 0.01 * len(one.editor_id or one.name)
        key = (one.model.casefold(), one.kind)
        if key not in found or found[key][0] < score:
            found[key] = (score, one)
    best: list[PlaceableObject] = []
    for _, one in sorted(found.values(), key=lambda pair: -pair[0])[: 4 * int(limit)]:
        one = _measured(one)
        longest = max(one.size.x, one.size.y, one.size.z)
        if longest >= 2 and not (max_size and longest > max_size):
            best.append(replace(one, nearby=here.get(one.form_id, 0)))
        if len(best) >= limit:
            break
    return best
