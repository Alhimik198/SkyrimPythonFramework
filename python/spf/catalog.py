"""What a place can be furnished with: every thing of the game and its mods, with its size."""

from __future__ import annotations

import itertools
import math
import re
from collections import Counter
from collections.abc import Iterable
from dataclasses import dataclass, replace

from spf._backend import get_backend
from spf._build_words import ALSO, english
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
_NOT_FOR_BUILDING = re.compile(r"marker|collision|trap|trigger|^fx|^qa|test|dummy|dontuse|delete")
_ODD = {
    "low",
    "upper",
    "broken",
    "ruined",
    "destroyed",
    "burnt",
    "half",
    "piece",
    "hanging",
    "off",
    "unlit",
    "inv",
}
_OF_QUEST = re.compile(r"(MQ|TG|DB|MG|CW|MS|DA|C)\d{2}")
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
    front: float | None = None
    """Where its front looks, radians from its own north (+Y) to the east; None: not known."""
    seats: tuple[tuple[Vec3, float], ...] = ()
    """Where people sit on it, from its origin, and where they look."""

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
        shape = get_backend().measure_model(one.form_id)
        if shape is not None:
            box, upper, places = shape
            one = replace(one, low=Vec3(*box[:3]), high=Vec3(*box[3:]))
            seats = tuple((Vec3(*p[:3]), float(p[3])) for p in places if int(p[4]) == 1)
            one = replace(one, front=_front_of(one, upper, seats), seats=seats)
            _Index.objects[one.form_id] = one
    return _Index.objects[one.form_id]


def _front_of(
    one: PlaceableObject, upper: tuple[float, float], seats: tuple[tuple[Vec3, float], ...]
) -> float | None:
    """The front of a seat is where the sitter looks, that of a workbench where its user stands."""
    middle = (one.low.x + one.high.x) / 2, (one.low.y + one.high.y) / 2
    half = max(one.size.x / 2, 1.0), max(one.size.y / 2, 1.0)
    if seats:
        at, look = seats[0]
        x, y = at.x - middle[0], at.y - middle[1]
        ahead = x * math.sin(look) + y * math.cos(look)
        reach = half[0] * abs(math.sin(look)) + half[1] * abs(math.cos(look))
        if one.kind == "furniture" and ahead < -0.9 * reach:
            look += math.pi  # they stand before it and look at it
        return math.remainder(look, 2 * math.pi)
    if one.kind == "container":
        return math.pi  # chests and cupboards of the game stand so at their walls
    # A backrest or a headboard: the upper part is at one side
    x, y = (upper[0] - middle[0]) / half[0], (upper[1] - middle[1]) / half[1]
    if max(abs(x), abs(y)) > 0.5 and abs(abs(x) - abs(y)) > 0.25:
        return (
            math.pi * (-0.5 if x > 0 else 0.5) if abs(x) > abs(y) else (math.pi if y > 0 else 0.0)
        )
    return None


def get_object(form_id: int) -> PlaceableObject | None:
    """One of them by the FormID of its base form, or None. Its model is loaded to measure it."""
    one = _index().get(int(form_id))
    return _measured(one) if one is not None else None


_HUGE = 700.0  # units: 10 m
_LARGE = {
    *("arch", "barn", "boat", "bridge", "building", "castle", "cave", "cliff", "fort", "gate"),
    *("hall", "house", "mill", "mountain", "palace", "pine", "platform", "rock", "roof", "ruin"),
    *("ruins", "ship", "stable", "temple", "tent", "tower", "tree", "wall", "walls", "wreck"),
}
"""Who asks for one of these wants something large."""


def _longest(one: PlaceableObject) -> float:
    return max(one.size.x, one.size.y, one.size.z)


def _is_good(one: PlaceableObject) -> bool:
    if one.marker or (one.scripted and one.kind in ("activator", "door", "item")):
        return False
    return not _NOT_FOR_BUILDING.search(f"{one.editor_id.casefold()}")


def _is_form(word: str, other: str) -> bool:
    """`mugs` for `mug`, but no `mugo`; other languages have more endings."""
    if word.isascii():
        return other in (f"{word}s", f"{word}es") or word in (f"{other}s", f"{other}es")
    return other.startswith(word[: max(len(word) - 1, 3)]) and abs(len(other) - len(word)) < 3


def _wishes(words: str) -> list[list[str]]:
    """The alternatives, and for Russian ones the English too."""
    out = [part.casefold().split() for part in words.split(",") if part.strip()]
    for wish in list(out):
        if len(wish) == 1:
            out += [[word] for word in ALSO.get(wish[0], ())]
        if not any(word.isascii() for word in wish):
            known = [english(word) for word in wish]
            out += [list(each) for each in itertools.product(*known)][:6] if all(known) else []
    return out


def _score(wishes: Iterable[list[str]], text: str, words: frozenset[str]) -> float:
    """How well the best of the wishes is met; every word of it must be there."""
    best = 0.0
    for wish in wishes:
        points = 0.0
        for word in wish:
            if word in words:
                points += 3.0
            elif any(_is_form(word, other) for other in words):
                points += 2.5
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
    add English words (common Russian ones are translated). `kind` is one of `spf.catalog.KINDS`,
    `max_size` the longest side in units,
    `like` the FormID of a thing to find similar ones of the same size. Markers, levers and other
    things that work by a script are left out. The first call reads all forms and takes a moment.
    """
    objects = _index()
    wishes = _wishes(words)
    any_size = bool(kind or max_size or like)
    asked = {word for wish in wishes for word in wish}
    any_size = any_size or bool(asked & _LARGE)
    pattern = objects.get(int(like)) if like else None
    if not wishes and pattern is None:
        return []
    here = Counter(
        ref.base_form_id for ref in get_references_in_range(near, 3000.0, 256) or [] if ref
    )
    found: dict[tuple[str, str], tuple[float, PlaceableObject]] = {}
    fits: dict[int, float] = {}
    for form, one in objects.items():
        if (not kind or one.kind == kind) and form != like and _is_good(one):
            score = _score(wishes, *_Index.words[form]) if wishes else 1.0
            if score:
                fits[form] = score
    if wishes and max(fits.values(), default=0.0) >= 2.5:
        # A part of a word counts only when there is nothing better: the pine "Mugo" is no mug
        fits = {form: score for form, score in fits.items() if score >= 2.0}
    for form, score in fits.items():
        one = objects[form]
        if score and pattern is not None:
            alike = _likeness(pattern, one)
            score = score + alike if alike > 0.8 else 0.0
        if not score:
            continue
        count = here.get(form, 0)
        score += 1.0 + 0.2 * min(count, 5) if count else 0.0
        score += 0.0 if one.falls else 0.2
        score += 0.6 if one.kind in asked else 0.0  # books for "book", not what looks like one
        score -= 0.6 if one.kind == "activator" else 0.0
        score -= 0.4 if _Index.words[form][1] & (_ODD - asked) else 0.0
        score += 0.6 if "burning" in _Index.words[form][1] else 0.0
        score -= 0.3 if one.scripted else 0.0
        score -= 1.5 if _OF_QUEST.match(one.editor_id) else 0.0
        score -= 0.01 * len(one.editor_id or one.name)
        score -= 1.5 if not any_size and _longest(one) > _HUGE else 0.0
        key = (one.model.casefold(), one.kind)
        if key not in found or found[key][0] < score:
            found[key] = (score, one)
    best: list[PlaceableObject] = []
    huge: list[PlaceableObject] = []  # "mead" is a bottle and not the hall of Sovngarde
    pool = max(4 * int(limit), 60 if max_size else 12)
    for _, one in sorted(found.values(), key=lambda pair: -pair[0])[:pool]:
        one = _measured(one)
        longest = _longest(one)
        if longest >= 2 and not (max_size and longest > max_size):
            row = huge if longest > _HUGE and not any_size else best
            row.append(replace(one, nearby=here.get(one.form_id, 0)))
        if len(best) >= limit:
            break
    return [*best, *huge][: int(limit)]
