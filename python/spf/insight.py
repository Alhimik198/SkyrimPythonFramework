"""What stands behind a thing or a place: whose it is, what it is tied to, what shines and sounds.

For looking into faults of mods. Everything here only reads; `print` an answer to read it.
The ways to get at swaps, lights and sounds are adapted from Krypton.
"""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass, field
from typing import Any

from spf._backend import get_backend
from spf.actor_ai import has_line_of_sight
from spf.api import get_actor, get_detection_level, get_references_in_range
from spf.facts import get_game_setting
from spf.observe import _point, cast_ray, find_path, get_gaze, get_node_positions
from spf.types import PLAYER_FORM_ID, ActorSnapshot, Vec3

__all__ = [
    "Lamp",
    "Links",
    "NavmeshFacts",
    "Origin",
    "SoundSource",
    "Thing",
    "Tie",
    "View",
    "describe_navmesh",
    "describe_way",
    "find_watchers",
    "get_lights",
    "get_links",
    "get_origin",
    "get_sound_sources",
    "get_view",
]

_COMPASS = (
    "north",
    "north-east",
    "east",
    "south-east",
    "south",
    "south-west",
    "west",
    "north-west",
)

_OWN_CLASSES = frozenset(
    [
        "form",
        "objectreference",
        "actor",
        "actorbase",
        "activator",
        "talkingactivator",
        "ammo",
        "armor",
        "book",
        "cell",
        "container",
        "door",
        "flora",
        "furniture",
        "idlemarker",
        "ingredient",
        "key",
        "leveledactor",
        "leveleditem",
        "light",
        "miscobject",
        "potion",
        "projectile",
        "hazard",
        "explosion",
        "scroll",
        "soulgem",
        "static",
        "tree",
        "weapon",
        "apparatus",
    ]
)

Place = int | Sequence[float] | Vec3


def _apart(a: Vec3, b: Vec3) -> float:
    return math.hypot(a.x - b.x, a.y - b.y, a.z - b.z)


def _where(a: Vec3, b: Vec3) -> str:
    """How far and on which side `b` is from `a`."""
    side = _COMPASS[round(math.atan2(b.x - a.x, b.y - a.y) / (math.pi / 4)) % 8]
    up = b.z - a.z
    height = f", {abs(up):.0f} {'up' if up > 0 else 'down'}" if abs(up) > 60.0 else ""
    return f"{_apart(a, b):.0f} {side}{height}"


def _file(path: str) -> str:
    return path.replace("/", "\\").rsplit("\\", 1)[-1]


@dataclass(frozen=True, slots=True)
class Thing:
    """A form or a reference, with the plugin it comes from.

    What only references have is empty for forms: `pos`, `cell`, `base_form_id`.
    """

    form_id: int
    plugin: str
    name: str = ""
    editor_id: str = ""
    model: str = ""
    form_type: int = 0
    base_form_id: int = 0
    pos: Vec3 | None = None
    cell_form_id: int = 0
    cell: str = ""
    is_disabled: bool = False
    is_loaded: bool = False

    def __str__(self) -> str:
        name = self.name or self.editor_id or _file(self.model) or "without a name"
        off = ", disabled" if self.is_disabled else ""
        return f"{name} 0x{self.form_id:X} [{self.plugin}]{off}"


def _thing(raw: dict[str, Any] | None) -> Thing | None:
    if not raw:
        return None
    pos = raw.get("pos")
    return Thing(
        form_id=int(raw.get("form_id", 0)),
        plugin=str(raw.get("plugin", "")),
        name=str(raw.get("name", "")),
        editor_id=str(raw.get("editor_id", "") or raw.get("base_editor_id", "")),
        model=str(raw.get("model", "")),
        form_type=int(raw.get("form_type", 0)),
        base_form_id=int(raw.get("base_form_id", 0)),
        pos=Vec3.from_dict(pos) if pos else None,
        cell_form_id=int(raw.get("cell_form_id", 0)),
        cell=str(raw.get("cell", "")),
        is_disabled=bool(raw.get("is_disabled", False)),
        is_loaded=bool(raw.get("is_loaded", False)),
    )


# -- Whose it is ------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Origin:
    """Which plugins make a thing what it is: the first one places it, the last one wins.

    `swapped_from` is the base form that the plugins name, when Base Object Swapper has put another
    in its place. `knows_swaps` is False when it is not installed.
    """

    thing: Thing
    plugins: tuple[str, ...]
    base: Thing | None
    base_plugins: tuple[str, ...]
    swapped_from: Thing | None = None
    is_moved_by_swapper: bool = False
    plugin_pos: Vec3 | None = None  # where the plugin puts it, when the swapper has moved it
    knows_swaps: bool = False

    @property
    def placed_by(self) -> str:
        """The plugin that brought the thing into the game, "" for one made while playing."""
        return self.plugins[0] if self.plugins else ""

    @property
    def winner(self) -> str:
        """The plugin whose version of it the game uses."""
        return self.plugins[-1] if self.plugins else ""

    def __str__(self) -> str:
        lines = [str(self.thing), _chain(self.plugins)]
        if self.base is not None:
            model = f", {self.base.model}" if self.base.model else ""
            lines.append(f"base: {self.base}{model}; {_chain(self.base_plugins)}")
        if self.swapped_from is not None:
            lines.append(f"swapped by Base Object Swapper, was {self.swapped_from}")
        if self.is_moved_by_swapper:
            lines.append("not where the plugin puts it: moved, turned or scaled since")
        return "\n".join(lines)


def _chain(plugins: Sequence[str]) -> str:
    if not plugins:
        return "made while playing, in no plugin"
    if len(plugins) == 1:
        return f"from {plugins[0]}, nobody changes it"
    between = f", then {', '.join(plugins[1:-1])}" if len(plugins) > 2 else ""
    return f"from {plugins[0]}{between}, {plugins[-1]} wins"


def get_origin(form_id: int) -> Origin | None:
    """Which plugin a reference or a form comes from, which ones change it and which one wins.

    None when there is no such form.
    """
    raw = get_backend().get_origin(int(form_id))
    thing = _thing(raw.get("form")) if raw else None
    if raw is None or thing is None:
        return None
    pos = raw.get("plugin_pos")
    plugins = tuple(raw.get("plugins", ()))
    if plugins and thing.plugin and thing.plugin not in plugins:
        plugins = (thing.plugin, *plugins)  # the game forgets the first one of many references
    return Origin(
        thing=thing,
        plugins=plugins,
        base=_thing(raw.get("base")),
        base_plugins=tuple(raw.get("base_plugins", ())),
        swapped_from=_thing(raw.get("swapped_from")),
        is_moved_by_swapper=bool(raw.get("is_moved_by_swapper", False)),
        plugin_pos=Vec3.from_dict(pos) if pos else None,
        knows_swaps=bool(raw.get("knows_swaps", False)),
    )


# -- What it is tied to -----------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Tie:
    """The other end of a link. `keyword` of a linked reference, `delay` of an activation."""

    thing: Thing
    keyword: str = ""
    delay: float = 0.0

    def __str__(self) -> str:
        how = f" ({self.keyword})" if self.keyword else ""
        return f"{self.thing}{how}" + (f" after {self.delay:g} s" if self.delay else "")


@dataclass(frozen=True, slots=True)
class Links:
    """Everything a reference is tied to, 64 of a sort at most.

    With an `enable_parent` the thing is there only while the parent is enabled, or, `is_opposite`,
    only while it is not. `aliases` are (quest, alias, whether the quest runs).
    """

    thing: Thing
    enable_parent: Thing | None = None
    is_opposite: bool = False
    enable_children: tuple[Thing, ...] = ()
    linked: tuple[Tie, ...] = ()
    linked_from: tuple[Tie, ...] = ()
    activate_parents: tuple[Tie, ...] = ()
    activate_children: tuple[Tie, ...] = ()
    leads_to: Thing | None = None
    scripts: tuple[str, ...] = ()
    base_scripts: tuple[str, ...] = ()
    aliases: tuple[tuple[Thing, str, bool], ...] = ()

    def __str__(self) -> str:
        lines = []
        if self.enable_parent is not None:
            how = "while it is disabled" if self.is_opposite else "while it is enabled"
            lines.append(f"there only {how}: {self.enable_parent}")
        if self.leads_to is not None:
            lines.append(f"leads to: {self.leads_to} in {self.leads_to.cell or 'the open world'}")
        for title, ends in (
            ("switches on and off", self.enable_children),
            ("linked to", self.linked),
            ("linked from", self.linked_from),
            ("activated by", self.activate_parents),
            ("activates", self.activate_children),
        ):
            if ends:
                more = f"; {len(ends) - 8} more" if len(ends) > 8 else ""
                lines.append(f"{title}: {'; '.join(map(str, ends[:8]))}{more}")
        if self.scripts or self.base_scripts:
            lines.append(f"scripts: {', '.join(dict.fromkeys(self.scripts + self.base_scripts))}")
        lines += [
            f"alias {alias or 'without a name'} of {quest}{'' if runs else ', which does not run'}"
            for quest, alias, runs in self.aliases
        ]
        return "\n".join([str(self.thing), *(lines or ["tied to nothing"])])


def _ties(raw: dict[str, Any], kind: str) -> tuple[Tie, ...]:
    out = []
    for item in raw.get(kind, ()):
        thing, keyword = _thing(item.get("ref")), _thing(item.get("keyword"))
        if thing is not None:
            word = (keyword.editor_id or f"0x{keyword.form_id:X}") if keyword else ""
            out.append(Tie(thing, word, float(item.get("delay", 0.0))))
    return tuple(out)


def _scripts(names: Sequence[str]) -> tuple[str, ...]:
    """Without the classes of the game itself, which are there when a script has touched a thing."""
    return tuple(name for name in names if name.lower() not in _OWN_CLASSES)


def get_links(ref_id: int) -> Links | None:
    """What a reference depends on and what depends on it: enable parent, linked references,
    activate parents, the other side of a door, scripts, aliases of quests. None: no such reference.
    """
    raw = get_backend().get_links(int(ref_id))
    thing = _thing(raw.get("ref")) if raw else None
    if raw is None or thing is None:
        return None
    parent = raw.get("enable_parent") or {}
    children = (_thing(one) for one in raw.get("enable_children", ()))
    aliases = (
        (_thing(a.get("quest")), str(a.get("alias", "")), bool(a.get("is_running")))
        for a in raw.get("aliases", ())
    )
    return Links(
        thing=thing,
        enable_parent=_thing(parent.get("ref")),
        is_opposite=bool(parent.get("is_opposite", False)),
        enable_children=tuple(one for one in children if one is not None),
        linked=_ties(raw, "linked"),
        linked_from=_ties(raw, "linked_from"),
        activate_parents=_ties(raw, "activate_parents"),
        activate_children=_ties(raw, "activate_children"),
        leads_to=_thing(raw.get("leads_to")),
        scripts=_scripts(raw.get("scripts", ())),
        base_scripts=_scripts(raw.get("base_scripts", ())),
        aliases=tuple((quest, name, runs) for quest, name, runs in aliases if quest is not None),
    )


# -- Light and sound --------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Lamp:
    """A placed light. `is_on`: it shines now. `shadow`: "omni", "hemisphere", "spot" or ""."""

    thing: Thing
    pos: Vec3
    radius: float
    color: tuple[int, int, int]
    fade: float
    shadow: str
    flickers: bool
    is_negative: bool
    is_on: bool

    def __str__(self) -> str:
        words = [f"radius {self.radius:.0f}", "#{:02X}{:02X}{:02X}".format(*self.color)]
        words += [f"strength {self.fade:g}"]
        words += [f"{self.shadow} shadow"] if self.shadow else []
        words += ["flickers"] if self.flickers else []
        words += ["takes light away"] if self.is_negative else []
        words += [] if self.is_on or self.thing.is_disabled else ["off"]
        return f"{self.thing}: {', '.join(words)}"


@dataclass(frozen=True, slots=True)
class SoundSource:
    """A thing with a sound of its own: a fire, a waterfall, a sound marker."""

    thing: Thing
    sound: Thing

    def __str__(self) -> str:
        return f"{self.thing}: {self.sound}"


def _sources(center: Place, radius: float) -> tuple[Vec3, dict[str, Any]] | None:
    at = _point(center)
    raw = get_backend().get_sources(at, float(radius)) if at else None
    return None if at is None or raw is None else (Vec3(*at), raw)


def get_lights(center: Place = PLAYER_FORM_ID, radius: float = 1500.0) -> list[Lamp] | None:
    """Placed lights of the loaded area around a reference or a point, nearest first.

    Light of spells, torches in hands, the sun, and lights that a mod adds without a reference
    (Light Placer) are not among them.
    """
    found = _sources(center, radius)
    if found is None:
        return None
    lamps = []
    for item in found[1].get("lights", ()):
        thing = _thing(item.get("ref"))
        if thing is None:
            continue
        red, green, blue = (int(part) for part in item["color"])
        lamps.append(
            Lamp(
                thing=thing,
                pos=Vec3.from_dict(item["pos"]),
                radius=float(item["radius"]),
                color=(red, green, blue),
                fade=float(item["fade"]),
                shadow=str(item["shadow"]),
                flickers=bool(item["flickers"]),
                is_negative=bool(item["is_negative"]),
                is_on=bool(item["is_on"]),
            )
        )
    return sorted(lamps, key=lambda lamp: _apart(found[0], lamp.pos))


def get_sound_sources(
    center: Place = PLAYER_FORM_ID, radius: float = 1500.0
) -> list[SoundSource] | None:
    """Things of the loaded area that have a sound of their own, nearest first.

    Tells what may sound; what does sound now is in `get_recent_sounds`.
    """
    found = _sources(center, radius)
    if found is None:
        return None
    out = []
    for item in found[1].get("sounds", ()):
        thing, sound = _thing(item.get("ref")), _thing(item.get("sound"))
        if thing is not None and sound is not None:
            out.append(SoundSource(thing, sound))
    return sorted(out, key=lambda one: _apart(found[0], one.thing.pos or found[0]))


# -- Where one can walk -----------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class NavmeshFacts:
    """The navmesh around a point. `doors`, `waters` and `ledges` are middles of triangles, `covers`
    edges to hide behind. `unlinked_edges` lead to meshes that are not loaded, usually at the rim of
    the loaded area; in the middle of it they are a fault.
    """

    center: Vec3
    radius: float
    meshes: int
    mesh_ids: tuple[int, ...]
    triangles: int
    water_triangles: int
    preferred_triangles: int
    small_only_triangles: int  # large creatures do not fit
    unlinked_edges: int
    doors: tuple[Vec3, ...] = field(default=(), repr=False)
    covers: tuple[tuple[Vec3, Vec3], ...] = field(default=(), repr=False)
    waters: tuple[Vec3, ...] = field(default=(), repr=False)
    ledges: tuple[Vec3, ...] = field(default=(), repr=False)

    def __str__(self) -> str:
        if not self.triangles:
            return f"no navmesh within {self.radius:.0f}: nobody can walk here"
        lines = [f"{self.triangles} triangles in {self.meshes} meshes within {self.radius:.0f}"]
        for title, points in (
            ("doors", self.doors),
            ("cover", tuple(_middle(a, b) for a, b in self.covers)),
            ("water", self.waters),
            ("ledges", self.ledges),
        ):
            if points:
                near = min(points, key=lambda p: _apart(self.center, p))
                count = self.water_triangles if title == "water" else len(points)
                lines.append(f"{title}: {count}, the nearest {_where(self.center, near)}")
        if self.small_only_triangles:
            lines.append(f"too narrow for large creatures: {self.small_only_triangles}")
        if self.unlinked_edges:
            lines.append(f"edges to meshes that are not loaded: {self.unlinked_edges}")
        return "\n".join(lines)


def _middle(a: Vec3, b: Vec3) -> Vec3:
    return Vec3((a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2)


def describe_navmesh(center: Place = PLAYER_FORM_ID, radius: float = 1000.0) -> NavmeshFacts | None:
    """What is special in the navmesh around a reference or a point: doors, cover, water, ledges.

    The triangles themselves are in `get_navmesh`.
    """
    at = _point(center)
    raw = get_backend().get_navmesh_facts(at, float(radius)) if at else None
    if at is None or raw is None:
        return None

    def points(key: str) -> tuple[Vec3, ...]:
        return tuple(Vec3.from_dict(p) for p in raw.get(key, ()))

    return NavmeshFacts(
        center=Vec3(*at),
        radius=float(radius),
        meshes=int(raw.get("meshes", 0)),
        mesh_ids=tuple(int(i) for i in raw.get("mesh_ids", ())),
        triangles=int(raw.get("triangles", 0)),
        water_triangles=int(raw.get("water_triangles", 0)),
        preferred_triangles=int(raw.get("preferred_triangles", 0)),
        small_only_triangles=int(raw.get("small_only_triangles", 0)),
        unlinked_edges=int(raw.get("unlinked_edges", 0)),
        doors=points("doors"),
        covers=tuple((Vec3.from_dict(a), Vec3.from_dict(b)) for a, b in raw.get("covers", ())),
        waters=points("waters"),
        ledges=points("ledges"),
    )


def describe_way(start: Place, goal: Place) -> str:
    """In words: whether one can walk from one place to another, and if not, where the way ends.

    A rough answer, as that of `find_path`: locked doors and moved things are not seen.
    """
    way, end = find_path(start, goal), _point(goal)
    if way is None or end is None:
        return "no answer: one of the two is unknown"
    if way.reachable:
        return f"one can walk there, {way.length:.0f} units"
    if not way.points:
        return f"no way: {way.note}"
    last, target = way.points[-1], Vec3(*end)
    text = f"no way: {way.note}. It gets as far as ({last.x:.0f}, {last.y:.0f}, {last.z:.0f})"
    text += f", from there the goal is {_where(last, target)}"
    chest = [Vec3(p.x, p.y, p.z + 60.0) for p in (last, target)]
    wall = cast_ray(chest[0], chest[1], "body")
    if not wall:
        return f"{text}; nothing stands between: the navmesh itself has a gap"
    thing = get_origin(wall.ref_id) if wall.ref_id else None
    return f"{text}; {thing.thing if thing else 'the ground or a wall'} is in between"


# -- What somebody notices --------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class View:
    """What an actor has of another one: see `get_view`.

    `angle` is how far the other is from where the face points, in degrees. `detection` is the
    game's own number: above 0 the target is noticed, by sight or by hearing.
    """

    observer: str
    observer_id: int
    target_id: int
    distance: float
    angle: float
    cone: float  # the whole width of it, in degrees
    is_in_cone: bool
    has_line_of_sight: bool
    detection: int
    blocked_by: Thing | None = None
    blocked_at: Vec3 | None = None
    state: str = ""  # "asleep", "dead", "in a fight" or ""

    @property
    def notices(self) -> bool:
        return self.detection > 0

    def __str__(self) -> str:
        sees = self.is_in_cone and self.has_line_of_sight
        how = "sees" if sees else "hears or feels"
        out = [how if self.notices else "does not notice", f"detection {self.detection}"]
        out.append(f"{self.distance:.0f} away")
        side = "in the view" if self.is_in_cone else "outside of the view"
        out.append(f"{self.angle:.0f} degrees off the face, {side}")
        if self.has_line_of_sight:
            out.append("nothing in between")
        elif self.blocked_at is not None:
            out.append(f"behind {self.blocked_by or 'the ground or a wall'}")
        else:
            out.append("no line of sight")
        state = f", {self.state}" if self.state else ""
        return f"{self.observer} 0x{self.observer_id:X}{state}: {', '.join(out)}"


def _head(actor: ActorSnapshot) -> Vec3:
    found = get_node_positions(actor.form_id, ("head",)) or {}
    high = 78.0 if actor.is_sneaking else 115.0
    return found.get("head") or Vec3(actor.pos.x, actor.pos.y, actor.pos.z + high)


def _cone() -> float:
    raw = get_game_setting("fDetectionViewCone")
    return float(raw) if isinstance(raw, int | float) and raw > 0 else 190.0


def get_view(observer_id: int, target_id: int = PLAYER_FORM_ID) -> View | None:
    """What an actor sees and notices of another one, and what is in the way.

    The game thinks about sight only now and then: ask again after a second before you trust a "no".
    None when one of the two is not there.
    """
    who, whom = get_actor(int(observer_id)), get_actor(int(target_id))
    if who is None or whom is None:
        return None
    eyes, goal = _head(who), _head(whom)
    gaze = get_gaze(who.form_id)
    yaw = math.atan2(gaze.x, gaze.y) if gaze is not None else who.angle.z
    turn = math.atan2(goal.x - eyes.x, goal.y - eyes.y) - yaw
    angle = abs(math.degrees(math.atan2(math.sin(turn), math.cos(turn))))
    cone, clear = _cone(), bool(has_line_of_sight(who.form_id, whom.form_id))
    wall = None if clear else cast_ray(eyes, goal, "sight")
    thing = get_origin(wall.ref_id) if wall and wall.ref_id else None
    asleep = who.sit_sleep_state in (6, 7)
    state = "dead" if who.is_dead else "asleep" if asleep else ""
    return View(
        observer=who.name or "somebody",
        observer_id=who.form_id,
        target_id=whom.form_id,
        distance=_apart(eyes, goal),
        angle=angle,
        cone=cone,
        is_in_cone=angle <= cone / 2,
        has_line_of_sight=clear,
        detection=get_detection_level(who.form_id, whom.form_id) or 0,
        blocked_by=thing.thing if thing else None,
        blocked_at=wall.pos if wall else None,
        state=state or ("in a fight" if who.is_in_combat else ""),
    )


def find_watchers(
    target_id: int = PLAYER_FORM_ID, radius: float = 2500.0, *, limit: int = 12
) -> list[View] | None:
    """`get_view` of everybody alive around an actor, those who notice it first."""
    near = get_references_in_range(int(target_id), radius, 64, actors_only=True)
    if near is None:
        return None
    people = [one for one in near if not one.is_dead and one.form_id != target_id][: max(1, limit)]
    views = [view for one in people if (view := get_view(one.form_id, target_id)) is not None]
    return sorted(views, key=lambda view: (not view.notices, view.distance))
