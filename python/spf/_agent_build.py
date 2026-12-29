"""The AI assistant builds by words: finds things, puts them where they make sense, changes and
shows them, and keeps the work as a project or a mod. Krypton holds what is placed."""

from __future__ import annotations

import contextlib
import functools
import math
from collections.abc import Awaitable, Callable, Sequence
from dataclasses import replace
from typing import TYPE_CHECKING, Any

import spf
from spf import _agent_tools as tools
from spf import _build_clear as clearing
from spf import _build_extras as extras
from spf import _build_ring as rings
from spf import _build_spots as spots
from spf import _krypton as krypton
from spf import _player_body, catalog, player
from spf._agent_link import Reply
from spf._backend import get_backend
from spf._build_spots import NoRoom, Pose, Spot, Wish
from spf._build_work import Thing, Work, numbers
from spf.space import _Frame
from spf.tasks import sleep
from spf.types import PLAYER_FORM_ID, Vec3

if TYPE_CHECKING:
    from spf._agent_link import Link

Args = dict[str, Any]
Action = Callable[["Link", Args], Awaitable[Reply]]
_PLACES = ("on", "against", "near", "at", "look", "wall", "around")
_SLOPE = spots.SLOPE
_SIDES = ((30, 0), (-30, 0), (0, 30), (0, -30))
_TOGETHER = 260.0  # things farther from each other get pictures of their own
_PICTURES = 4  # pairs on one sheet
_MORE = "Another `project` in spf_build_place now begins new work; this name opens this one again."
_ASK = "Ask the player before spf_build_done keep or mod; change or undo what they do not like."


def _building(action: Action) -> Action:
    @functools.wraps(action)
    async def run(link: Link, args: Args) -> Reply:
        if (no := tools._in_game()) is not None:
            return no
        if why := krypton.missing():
            return Reply(why, False)
        spots.forget()
        try:
            return await action(link, args)
        except (krypton.KryptonError, ValueError) as exc:
            return tools._done(str(exc), False)

    return run


def _form(raw: Any) -> int:
    try:
        return int(raw) if isinstance(raw, int) else int(str(raw).strip(), 0)
    except ValueError:
        raise ValueError(f"{raw!r} is no FormID; spf_build_find gives them") from None


def _thing(raw: Any) -> catalog.PlaceableObject:
    form = _form(raw)
    found = catalog.get_object(form)
    if found is None and (ref := spf.get_ref_details(form)) is not None:
        found = catalog.get_object(ref.base_form_id)  # one that stands here was meant
    if found is None:
        raise ValueError(f"0x{form:X} is nothing that can be placed; look with spf_build_find")
    return found


# -- Finding -----------------------------------------------------------------------------------


async def find(link: Link, args: Args) -> Reply:
    if (no := tools._in_game()) is not None:
        return no
    kind = str(args.get("kind") or "")
    if kind and kind not in catalog.KINDS.values():
        kinds = ", ".join(sorted(set(catalog.KINDS.values())))
        return Reply(f"`kind` is one of: {kinds}", False)
    like = _thing(args["like"]).form_id if args.get("like") is not None else 0
    await sleep(0.02, pause_in_menus=False)  # several in a row are no single long step
    found = spf.find_objects(
        str(args.get("what") or ""),
        kind=kind,
        max_size=float(args.get("size") or 0) * 0.7,
        like=like,
        limit=min(max(int(args.get("limit", 10)), 1), 30),
    )
    if not found and args.get("size"):
        await sleep(0.02, pause_in_menus=False)
        larger = spf.find_objects(str(args.get("what") or ""), kind=kind, like=like, limit=30)
        if larger:
            least = min(larger, key=lambda one: max(one.size.x, one.size.y, one.size.z))
            return tools._done(f"None is so small. The smallest I see:\n{least}", False)
    if not found:
        return tools._done(
            "Nothing fits. Give other words with commas between them, English ones too "
            '("mug, tankard, cup"), and leave out `kind` or `size`.',
            False,
        )
    return tools._done("\n".join(["Width x depth x height:", *map(str, found)]))


# -- Where -------------------------------------------------------------------------------------


def _here() -> Vec3:
    me = spf.get_player()
    if me is None:
        raise ValueError("the game does not answer; try again")
    return me.pos


def _outdoors() -> bool:
    ref = spf.get_ref_details(PLAYER_FORM_ID)
    return ref is not None and bool(ref.worldspace_form_id)


def _seen() -> spf.RayHit:
    hit = player.ahead(1500.0, "item")
    if not hit:
        raise NoRoom("the player looks at nothing within reach")
    return hit


def _mine(raw: Any, work: Work) -> Any:
    """A thing of this work by its number, "w3", or by its name; anything else stays as it is."""
    text = str(raw).strip()
    number = text[1:] if text[:1] in "wW" and text[1:].isdigit() else ""
    if not number and text.isdigit() and int(text) not in tools._World.marks:
        number = text if text in work.things else ""
    if not number:
        named = [n for n, t in work.things.items() if t["name"].casefold() == text.casefold()]
        number = named[-1] if named else ""
    if not number:
        return raw
    ref = work.ref_of(number) if number in work.things else 0
    if not ref:
        raise ValueError(f"there is no thing {text} in this work now. There are: {_listed(work)}")
    return f"0x{ref:X}"


def _with_mine(item: Args, work: Work) -> Args:
    named = ("on", "against", "near", "by", "face", "wall", "around")
    return {
        key: _mine(value, work) if key in named and isinstance(value, (str, int)) else value
        for key, value in item.items()
    }


def _face(raw: Any, target: Vec3 | None, thing: catalog.PlaceableObject) -> Callable[[Vec3], float]:
    """The yaw at which the front of a thing looks to somewhere."""
    word = str(raw).strip().lower()
    if word == "target" and target is None:
        raise ValueError("`face` target needs a place that is a thing: near, on or against")
    if word in ("target", "away") and target is not None:
        goal = target
        if word == "away":
            return lambda at: spots.facing(thing, spots.heading(goal, at))
    else:
        there = _here() if word == "player" else tools._target(raw)
        found = there if isinstance(there, Vec3) else spots.pose_of(there)
        if found is None:
            raise ValueError(f"cannot face {raw!r}: it is not loaded")
        goal = found.foot if isinstance(found, Pose) else found
    return lambda at: spots.facing(thing, spots.heading(at, goal))


def _place_of(raw: Any) -> tuple[Vec3, Pose | None]:
    """A point on the floor, and the thing if it is one."""
    if str(raw).strip().lower() in ("player", "nearest", "here", "true"):
        return _here(), None
    found = tools._target(raw)
    if isinstance(found, Vec3):
        return found, None
    pose = spots.pose_of(found)
    if pose is not None:
        return pose.foot, pose
    ref = spf.get_ref_details(found)
    if ref is None:
        raise ValueError(f"{raw!r} is not here")
    return ref.pos, None


def _wishes(item: Args, target: Vec3 | None, usual_gap: float) -> list[Wish]:
    thing = _thing(item.get("form_id"))
    count = min(max(int(item.get("count", 1)), 1), 20)
    scale = min(max(float(item.get("scale", 1.0)), 0.1), 5.0)
    yaw = math.radians(float(item["yaw"])) if item.get("yaw") is not None else None
    face = _face(item["face"], target, thing) if item.get("face") is not None else None
    gap = float(item.get("gap", usual_gap))
    return [Wish(thing, 1, scale, gap, yaw, face) for _ in range(count)]


def _away(at: Vec3, pose: Pose) -> float:
    return 2 * spots.flat(pose.foot, at)


class _Plan:
    """Finds places for the lines of one call, each knowing those before it."""

    def __init__(self, work: Work) -> None:
        self.out: list[tuple[Args, Spot]] = []
        self.taken: list[Pose] = []
        self.around = spots.look_around()
        self.work = work
        self.lines: list[Pose] = []  # the first thing of each line of the call

    def _add(self, item: Args, found: Sequence[Spot]) -> None:
        front = found[0].pose.thing
        if item.get("face") is not None and front.front is None and front.kind != "light":
            words = "which side is its front is not known: look at the picture, else turn it"
            for spot in found:
                spot.notes.append(words)
        names = {word.casefold() for word in catalog._WORD.findall(front.editor_id)}
        if names & {"off", "unlit"} and not item.get("vfx"):
            found[0].notes.append("it does not burn: give it `vfx` fire, or take a burning one")
        self.out += [(item, spot) for spot in found]
        self.taken += [spot.pose for spot in found]

    def add(self, item: Args) -> None:
        item = _with_mine(item, self.work)
        given = [key for key in _PLACES if item.get(key) not in (None, False)]
        if len(given) != 1:
            raise ValueError(f"every item needs one place: {', '.join(_PLACES)}")
        where = given[0]
        before = len(self.out)
        self._put(item, where)
        self.lines.append(self.out[before][1].pose)

    def _planned(self, raw: Any) -> Pose | None:
        """'#2' is the second line of this call: a thing that is not in the world yet."""
        text = str(raw).strip()
        if not text.startswith("#"):
            return None
        number = int(text[1:]) if text[1:].isdigit() else 0
        if not 0 < number <= len(self.lines):
            raise ValueError(f"{text!r} is no earlier line of this call that has got a place")
        return self.lines[number - 1]

    def _place_of(self, raw: Any) -> tuple[Vec3, Pose | None]:
        pose = self._planned(raw)
        return (pose.foot, pose) if pose is not None else _place_of(raw)

    def _put(self, item: Args, where: str) -> None:
        if where == "on":
            self._on(item, item["on"], None)
        elif where == "against":
            self._against(item)
        elif where == "near":
            self._near(item)
        elif where == "wall":
            self._hang(item)
        elif where == "around":
            self._ring(item)
        elif where == "at":
            point = item["at"]
            words = ",".join(map(str, point)) if isinstance(point, list) else point
            at = tools._target(words)
            if not isinstance(at, Vec3):
                raise ValueError("`at` is a point: x, y, z")
            self._at(item, at)
        else:
            self._look(item)

    def _look(self, item: Args) -> None:
        hit = _seen()
        if abs(hit.normal.z) < 0.4:
            ground = spf.cast_ray(
                Vec3(hit.pos.x + hit.normal.x * 20, hit.pos.y + hit.normal.y * 20, hit.pos.z),
                Vec3(hit.pos.x + hit.normal.x * 20, hit.pos.y + hit.normal.y * 20, hit.pos.z - 400),
                "item",
            )
            if ground:
                return self._wall(item, ground.pos, 160.0)
        pose = spots.pose_of(hit.ref_id) if hit.ref_id else None
        if pose is not None and hit.pos.z - _here().z > 20:
            return self._on(item, f"0x{hit.ref_id:X}", hit.pos)
        return self._at(item, hit.pos)

    def _on(self, item: Args, raw: Any, near: Vec3 | None) -> None:
        planned = self._planned(raw)
        ref = 0
        if planned is not None:
            level, target = spots.top_of_plan(planned), planned
        else:
            ref = tools._ref(raw)
            level, target = spots.top_of(ref)
        wishes = _wishes(item, target.foot, 3.0)
        goals: list[Vec3] = []
        if near is None and str(item.get("by") or "").strip().lower() == "seats":
            chairs = [seat for _, seat in self.around.seats]
            chairs += [pose for pose in self.taken if pose.thing.seats]
            goals = spots.rim_of(target, len(wishes), spots.seats_at(target, chairs))
        elif near is None and item.get("by") is not None:
            near = self._place_of(item["by"])[0]
        if near is None:
            near = _here() if 2 * max(target.half) > 250 else target.foot
        taken = [pose for pose in self.taken if pose is not target]
        for number, wish in enumerate(wishes):
            goal = goals[number] if goals else near
            small = max(wish.thing.size.x, wish.thing.size.y) * wish.scale < 30
            usual = target.yaw + (0.7 * number if small else 0.0)
            row = wish.thing.size.x * wish.scale

            def rate(pose: Pose, side: float = row, goal: Vec3 = goal) -> float:
                edge = min(
                    abs(target.half[0] - abs(_Frame(target.foot, target.yaw).of(pose.foot)[0])),
                    abs(target.half[1] - abs(_Frame(target.foot, target.yaw).of(pose.foot)[1])),
                )
                return spots.flat(pose.foot, goal) + max(0.0, side / 2 + 5 - edge) * 4

            choose = functools.partial(
                spots.choose, rate=rate, taken=taken, around=None, ignore=[ref] if ref else []
            )
            ways = [usual, target.yaw, target.yaw + math.pi / 2]
            if wish.yaw is not None or wish.face is not None:
                ways = ways[:1]
            try:
                spot = _first(choose, wish, level, ways)
            except NoRoom as exc:
                top = f"the top is {spots.cm(*(2 * side for side in target.half))}"
                if not number:
                    raise NoRoom(f"{exc}; {top}") from exc
                raise NoRoom(
                    f"only {number} of {len(wishes)} have room on it beside what is there: {top}, "
                    f"{spots.room_words(level, wish, taken)}; give fewer or smaller ones, or a "
                    "larger table"
                ) from exc
            taken.append(spot.pose)
            self._add(item, [spot])

    def _against(self, item: Args) -> None:
        center, target = self._place_of(item["against"])
        if item.get("by") is not None:
            center, target = self._place_of(item["by"])
        reach = 700.0 if target is None else 400.0
        self._wall(item, Vec3(center.x, center.y, center.z + 2), reach, target)

    def _wall(self, item: Args, center: Vec3, reach: float, target: Pose | None = None) -> None:
        wishes = _wishes(item, center, 3.0)
        found = spots.along_wall(wishes, center, self.taken, self.around, reach)
        self._tell_distance(found, center, target)
        self._add(item, found)

    def _ring(self, item: Args) -> None:
        center, target = self._place_of(item["around"])
        here = _here()
        if abs(center.z - here.z) < 60:
            center = Vec3(center.x, center.y, here.z)
        radius = float(item["radius"]) if item.get("radius") is not None else None
        way = spots.heading(center, here) if spots.flat(here, center) > 40 else 0.0
        found = rings.ring(
            _wishes(item, center, 10.0), center, target, radius, self.taken, self.around, way,
            outdoors=_outdoors(),
        )  # fmt: skip
        self._add(item, found)

    def _hang(self, item: Args) -> None:
        center, target = self._place_of(True if item["wall"] is True else item["wall"])
        wishes = _wishes(item, center, 8.0)
        up = float(item["height"]) * 0.7 if item.get("height") is not None else None
        reach = 700.0 if target is None else 400.0
        named = item["wall"] if target is not None else None
        ref = tools._ref(named) if named is not None and self._planned(named) is None else 0
        found = spots.on_wall(wishes, center, self.taken, up, reach, target, ref or PLAYER_FORM_ID)
        self._tell_distance(found, center, target)
        self._add(item, found)

    def _tell_distance(self, found: Sequence[Spot], center: Vec3, target: Pose | None) -> None:
        pose = found[0].pose
        away = spots.gap_between(pose, target) if target else spots.flat(pose.foot, center)
        if away > 200:
            name = target.thing.title if target else "the place you gave"
            found[0].notes.append(f"this wall is {away / 70:.1f} m away from {name}")

    def _near(self, item: Args) -> None:
        center, target = self._place_of(item["near"])
        here = _here()
        if abs(center.z - here.z) < 60:
            center = Vec3(center.x, center.y, here.z)  # its bottom may be in the floor
        size = max(target.half) if target is not None else 25.0
        wishes = _wishes(item, target.foot if target else center, 6.0)
        if len(wishes) > 1 and _is_long(wishes[0]):
            return self._row_near(item, center, target)
        big = max(max(w.thing.size.x, w.thing.size.y) * w.scale for w in wishes)
        level = spots.floor_near(center, min(size + big + 130, 450), outdoors=_outdoors())
        seat = wishes[0].thing.kind == "furniture"
        table = target is not None and spots.is_table(target.thing)
        wanted = float(item.get("gap", 6.0 if table else 45.0) if seat else item.get("gap", 10.0))
        slots: list[tuple[Vec3, float]] = []
        if seat and target is not None and (table or len(wishes) > 1):
            side = wishes[0].thing.size.x * wishes[0].scale + 12
            deep = wishes[0].thing.size.y * wishes[0].scale / 2
            slots = spots.seats_around(target, len(wishes), side, wanted + deep)
            slots += spots.seats_beside(target, wanted + deep, here)
        for wish in wishes:
            wish.gap = min(wish.gap, 12.0)
            usual = spots.heading(here, center)

            def rate(pose: Pose) -> float:
                if target is not None:
                    gap = spots.gap_between(pose, target)
                else:
                    gap = spots.flat(pose.foot, center) - max(pose.half) - 25
                miss = abs(gap - wanted)
                return miss * (3 if gap < wanted else 1) + 0.25 * spots.flat(pose.foot, here)

            choose = functools.partial(spots.choose, taken=self.taken, around=self.around)
            choose = functools.partial(choose, reachable_from=here)

            spot = None
            for at, way in slots:
                straight = wish
                if str(item.get("face")).lower() == "target":
                    straight = replace(wish, yaw=spots.facing(wish.thing, way))
                with contextlib.suppress(NoRoom):
                    tried = choose(
                        straight, level.part(at, 30), usual, functools.partial(_away, at)
                    )
                    if not tried.notes:
                        spot = tried
                        break
            if spot is not None:
                slots = [s for s in slots if spots.flat(s[0], spot.pose.foot) > 30]
            self._add(item, [spot or choose(wish, level, usual, rate)])

    def _row_near(self, item: Args, center: Vec3, target: Pose | None) -> None:
        """Pieces of a fence belong end to end: before the thing, across the way to it."""
        here = _here()
        if spots.flat(here, center) > 40:
            way = spots.heading(center, here)
        else:
            player_now = spf.get_player()
            way = player_now.angle.z if player_now else 0.0
        gap = float(item.get("gap", 60.0)) + (max(target.half) if target is not None else 25.0)
        point = _Frame(center, way).at(gap, 0, 0)
        turn = item.get("row")
        self._at({**item, "row": math.degrees(way) + 90 if turn is None else turn}, point)

    def _at(self, item: Args, point: Vec3) -> None:
        here = _here()
        wishes = _wishes(item, point, 3.0)
        turn = math.radians(float(item["row"])) if item.get("row") is not None else None
        usual = spots.heading(here, point)
        line = _Frame(point, turn if turn is not None else usual + math.pi / 2)
        sides = [spots._sides(w) for w in wishes]
        total = sum(width + w.gap for (width, _, _), w in zip(sides, wishes, strict=True))
        along = -total / 2
        for wish, (width, _, turned) in zip(wishes, sides, strict=True):
            goal = line.at(along + (width + wish.gap) / 2, 0, 0)
            along += width + wish.gap
            size = max(wish.thing.size.x, wish.thing.size.y) * wish.scale
            level = spots.floor_near(goal, size / 2 + 30, outdoors=_outdoors())
            low = point.z - here.z < 20

            def rate(pose: Pose, there: Vec3 = goal) -> float:
                return spots.flat(pose.foot, there)

            row_yaw = line_yaw(turn) + turned if turn is not None else usual
            around = self.around if low else None
            spot = spots.choose(wish, level, row_yaw, rate, self.taken, around)
            aside = spots.flat(spot.pose.foot, goal)
            if aside > 20 and (turn is not None or len(wishes) > 1):
                words = rings.out_of_place(
                    spot, wish, goal, level, self.taken, around, "out of the row"
                )
                spot.notes.append(words)
            self._add(item, [spot])


def _first(choose: Callable[..., Spot], wish: Wish, level: spots.Level, ways: list[float]) -> Spot:
    """The place in the usual turn, or in another one when there is none."""
    for way in ways[:-1]:
        with contextlib.suppress(NoRoom):
            return choose(wish, level, way)
    return choose(wish, level, ways[-1])


def _is_long(wish: spots.Wish) -> bool:
    size = wish.thing.size
    short, long = sorted((size.x, size.y))
    return wish.thing.kind != "furniture" and long * wish.scale > 80 and long > 4 * short


def line_yaw(turn: float) -> float:
    """Things in a row stand side by side: their width goes along it."""
    return turn - math.pi / 2


# -- Placing -----------------------------------------------------------------------------------


def _light(raw: Any, pose: Pose) -> Args | None:
    if raw is None or raw is False:  # {} is a light as usual
        return None
    raw = raw if isinstance(raw, dict) else {}
    color = [min(max(float(c), 0.0), 1.0) for c in raw.get("color") or (1.0, 0.72, 0.42)]
    if len(color) != 3:
        raise ValueError("`light.color` is three numbers from 0 to 1")
    up = float(raw.get("up", pose.thing.high.z + 6))
    return {
        "offset": [0.0, 0.0, up],
        "color": color,
        "intensity": min(max(float(raw.get("strength", 1.5)), 0.0), 20.0),
        "radius": min(max(float(raw.get("radius", 200)), 10.0), 2000.0),
    }


def _extras(item: Args, pose: Pose) -> Args:
    """What a thing gets besides itself."""
    low, high = pose.thing.low.z, pose.thing.high.z
    return {
        "light": _light(item.get("light"), pose),
        "sound": extras.sounds(item.get("sound")),
        "vfx": extras.effects(item.get("vfx"), low, high),
    }


def _record(pose: Pose, more: Args, hung: bool = False) -> Thing:
    at = pose.pos
    return {
        "hung": hung,
        "form": pose.thing.form_id,
        "name": pose.thing.title,
        "pos": [round(v, 3) for v in (at.x, at.y, at.z)],
        "yaw": round(math.degrees(pose.yaw), 3),
        "scale": round(pose.scale, 3),
        **{kind: more.get(kind) for kind in extras.KINDS},
    }


def _pose(thing: Thing) -> Pose:
    return Pose(
        _thing(thing["form"]), Vec3(*thing["pos"]), math.radians(thing["yaw"]), thing["scale"]
    )


def _line(number: str, pose: Pose, notes: Sequence[str]) -> str:
    foot = pose.foot
    turned = f"yaw {math.degrees(pose.yaw) % 360:.0f}"
    sign = f"w{number}" if number.isdigit() else number
    text = f"{sign}. {pose.thing.title} at {foot.x:.0f}, {foot.y:.0f}, {foot.z:.0f}, {turned}"
    return text + (f". BUT {'; '.join(notes)}" if notes else "")


async def _look_after(work: Work, ids: Sequence[str]) -> dict[str, list[str]]:
    """What came of it in the world: things that fell, hang or are in others."""

    def there() -> dict[str, int]:
        rows = work.rows()
        refs = {n: int(rows.get(work.things[n]["id"], {}).get("form_id") or 0) for n in ids}
        return refs if all(refs.values()) else {}

    refs = await player.until(there, 5.0, every=0.25)
    if not refs:
        return {ids[0]: ["not all of them are in the world yet: look again"]} if ids else {}
    poses = {n: _pose(work.things[n]) for n in ids}
    await sleep(2.0 if any(p.thing.falls for p in poses.values()) else 0.6, pause_in_menus=False)
    out: dict[str, list[str]] = {}
    outdoors = _outdoors()
    for number, ref in refs.items():
        pose, notes = poses[number], []
        now = spf.get_ref_details(ref)
        if now is not None and pose.thing.falls:
            moved = math.dist((now.pos.x, now.pos.y, now.pos.z), work.things[number]["pos"])
            if moved > 8:
                notes.append(f"it has moved by {moved:.0f} units (it can fall): take a static one")
                out[number] = notes
                continue
        hung = work.things[number].get("hung")
        gap = 0.0 if hung else spots.hangs(pose)
        if gap is None or gap > (_SLOPE if outdoors else 3):
            notes.append("nothing is under it" if gap is None else f"it hangs {gap:.0f} units up")
        ground = spots.under(pose) if outdoors else set()
        met_all = spf.find_overlaps(ref, 5.0) or []
        for met in [m for m in met_all if m.two not in ground or m.depth > spots.sinks(pose) + 4][
            :2
        ]:
            notes.append(f"it is {met.depth:.0f} deep in {met.name or met.kind} 0x{met.two:X}")
        if notes:
            out[number] = notes
    return out


@_building
async def place(link: Link, args: Args) -> Reply:
    items = args.get("items")
    if not isinstance(items, list) or not items:
        raise ValueError("`items` is a list of things with their places")
    work = Work()
    plan = _Plan(work)
    failed = []
    for item in items:  # wrong words are told before anything is looked for
        if not isinstance(item, dict):
            raise ValueError("every item is an object with a `form_id` and a place")
        extras.sounds(item.get("sound"))
        extras.effects(item.get("vfx"), 0, 0)
    if any(isinstance(item, dict) and item.get("look") for item in items):
        await _settle()
    for line, item in enumerate(items, 1):
        await sleep(0.02, pause_in_menus=False)  # other scripts live too
        try:
            plan.add(item)
        except NoRoom as exc:
            failed.append(f"Item {line}, {item.get('form_id')}: {exc}")
    if failed and (len(failed) == len(items) or not args.get("dry")):
        rest = " The other items had room, but one call is one step." if plan.lines else ""
        rest += "" if args.get("dry") else work.leave(str(args.get("project") or ""))
        return tools._done(f"Nothing was placed.{rest} " + "\n".join(failed), False)
    if args.get("dry"):
        lines = [_line("-", spot.pose, spot.notes) for _, spot in plan.out]
        return tools._done("\n".join(["This is where they would stand:", *lines, *failed]))
    work.begin(str(args.get("project") or ""))
    feet = [_to_see(spot.pose) for _, spot in plan.out]
    await _before_all(work, feet)
    wanted: dict[str, Thing | None] = {
        work.number(): _record(spot.pose, _extras(item, spot.pose), bool(item.get("wall")))
        for item, spot in plan.out
    }
    step = await work.change(wanted, f"placed {len(wanted)}")
    notes = await _look_after(work, list(wanted))
    lines = [
        _line(n, spot.pose, notes.get(n) or spot.notes)
        for n, (_, spot) in zip(wanted, plan.out, strict=True)
    ]
    head = f"Step {step['step']} of the work {work.project!r} (w1 is a name for later calls):"
    return tools._done("\n".join([head, *lines, f"Look: spf_build_done show. {_ASK}"]))


# -- Changing ----------------------------------------------------------------------------------


def _chosen(work: Work, args: Args) -> list[str]:
    if args.get("ids"):
        return numbers(args["ids"], work)
    if args.get("step") is not None:
        found = next((s for s in work.data["steps"] if s["step"] == int(args["step"])), None)
        ids = [n for n in found["before"] if n in work.things] if found else []
        if ids:
            return ids
    raise ValueError(f"give `ids` or a `step`. There are: {_listed(work)}")


def _listed(work: Work) -> str:
    words = ", ".join(f"w{n} {thing['name']}" for n, thing in work.things.items()) or "none"
    return words + (f"; {len(work.hidden)} things of the game are cleared" if work.hidden else "")


def _keeping_foot(pose: Pose, thing: catalog.PlaceableObject, yaw: float, scale: float) -> Pose:
    return spots.stand(thing, pose.foot, yaw, scale)


def _moved(work: Work, ids: list[str], args: Args) -> list[Pose]:
    poses = [_pose(work.things[n]) for n in ids]
    if (by := args.get("by")) is not None:
        me = spf.get_player()
        if me is None or not isinstance(by, list) or len(by) != 3:
            raise ValueError("`by` is [right, ahead, up] in units, as the player looks")
        right, ahead, up = map(float, by)
        return [
            Pose(p.thing, _Frame(p.pos, me.angle.z).at(ahead, right, up), p.yaw, p.scale)
            for p in poses
        ]
    where = args.get("where")
    if not isinstance(where, dict):
        raise ValueError("move needs `where` (as in spf_build_place) or `by`")
    plan = _Plan(work)
    for pose in poses:
        plan.add({"form_id": pose.thing.form_id, "scale": pose.scale, **where})
    return [spot.pose for _, spot in plan.out]


async def _clear(work: Work, args: Args) -> Reply:
    """Hide things of the game, so that a table can be laid anew."""
    on, named = args.get("on"), args.get("refs") or []
    if on is None and not named:
        raise ValueError("clear needs `on` (a table, a shelf) or `refs` (the things themselves)")
    support = tools._ref(on) if on is not None else 0
    ours = {thing["id"]: number for number, thing in work.things.items()}
    placed = {
        int(row.get("form_id") or 0): f"it is w{ours[key]}: use remove"
        if key in ours
        else "placed by the player or another work: ask them"
        for key, row in work.rows().items()
    }
    refs = clearing.standing_on(support) if support else []
    other = "" if args.get("dry") else str(args.get("project") or "")
    if support and not refs and not named:
        return tools._done(f"Nothing stands on {_title(support)}.{work.leave(other)}", False)
    keep = [tools._ref(raw) for raw in args.get("except") or []]
    items, stay = clearing.choose([*refs, *map(tools._ref, named)], placed, keep)
    left = [f"These stay: {'; '.join(stay)}."] if stay else []
    if not items:
        return tools._done(" ".join([f"Nothing can be cleared.{work.leave(other)}", *left]), False)
    if len(items) > clearing.MOST:
        raise ValueError(f"these are {len(items)} things; clear at most {clearing.MOST} at once")
    if args.get("dry"):
        words = f"These would be hidden: {clearing.listed(items)}."
        return tools._done(
            " ".join([words, *left, "Leave some of them with `except`, or name others in `refs`."])
        )
    work.begin(str(args.get("project") or ""))
    poses = [pose for item in items if (pose := spots.pose_of(item.ref)) is not None]
    base = spots.pose_of(support) if support else None
    await _before_all(work, [_to_see(pose) for pose in ([base] if base and not named else poses)])
    step, refused = await work.hide(items)
    hidden = [item for item in items if f"0x{item.ref:X}" in step["hid"]]
    if not hidden:
        return tools._done("Nothing was cleared. " + "; ".join(refused), False)
    if refused:
        left.append(f"Krypton refused: {'; '.join(refused)}.")
    words = f"Step {step['step']} of the work {work.project!r}: hidden {clearing.listed(hidden)}."
    return tools._done(
        " ".join([words, *left, "Undo brings them back; keep and mod keep them hidden."])
    )


def _title(ref: int) -> str:
    pose = spots.pose_of(ref)
    return f"{pose.thing.title if pose else 'it'} 0x{ref:X}"


@_building
async def change(link: Link, args: Args) -> Reply:
    work = Work()
    gone = work.check()
    do = str(args.get("do") or "")
    if do == "undo":
        steps = [s["step"] for s in work.data["steps"] if not s.get("undone")]
        if not steps:
            raise ValueError("there is nothing to undo")
        last = int(args.get("step") or steps[-1])
        what = await work.undo(last)
        return tools._done(
            f"Step {last} is undone ({what}).{work.note} There are now: {_listed(work)}"
        )
    if do == "clear":
        return await _clear(work, args)
    if isinstance(args.get("where"), dict) and args["where"].get("look"):
        await _settle()
    where = args.get("where") if do == "move" else None
    ids = _chosen(work, args)
    old = [_pose(work.things[n]) for n in ids]
    if do == "remove":
        await work.change(dict.fromkeys(ids), f"removed {len(ids)}")
        return tools._done(f"Removed.{work.note} There are now: {_listed(work)}")
    if do == "move":
        new = _moved(work, ids, args)
        await _before_all(work, [_to_see(pose) for pose in new])
    elif do == "turn":
        if args.get("yaw") is None and args.get("face") is None:
            raise ValueError("turn needs `yaw` (degrees, 0 is north) or `face`")
        new = []
        for p in old:
            yaw = math.radians(float(args.get("yaw") or 0))
            if args.get("face") is not None:
                yaw = _face(_mine(args["face"], work), None, p.thing)(p.foot)
            new.append(_keeping_foot(p, p.thing, yaw, p.scale))
    elif do == "scale":
        scale = min(max(float(args.get("scale") or 0), 0.1), 5.0)
        new = [_keeping_foot(p, p.thing, p.yaw, scale) for p in old]
    elif do == "replace":
        thing = _thing(args.get("form_id"))
        new = [_keeping_foot(p, thing, p.yaw, p.scale) for p in old]
    else:
        raise ValueError("`do` is one of: move, turn, scale, replace, remove, clear, undo")
    wanted: dict[str, Thing | None] = {}
    for number, pose in zip(ids, new, strict=True):
        old_one = work.things[number]
        hung = bool(where.get("wall") if isinstance(where, dict) else old_one.get("hung"))
        wanted[number] = _record(pose, old_one, hung)
    step = await work.change(wanted, do)
    notes = await _look_after(work, ids)
    lines = [_line(n, pose, notes.get(n, ())) for n, pose in zip(ids, new, strict=True)]
    if gone:
        lines.append(f"No longer there, somebody removed them: {', '.join(gone)}")
    return tools._done("\n".join([f"Step {step['step']}, {do}:", *lines]))


# -- Showing and ending ------------------------------------------------------------------------


async def _shot(name: str) -> bool:
    await sleep(0.6, pause_in_menus=False)
    return await spf.take_screenshot(name, 960) is not None


async def _settle() -> None:
    """End the idle camera, which looks elsewhere than the player does."""
    player.set_first_person(await _own_eyes())
    await sleep(0.4, pause_in_menus=False)


async def _own_eyes() -> bool:
    """See with the eyes of the character; whether they did before. After two idle minutes the
    game's camera circles around them, and only a step ends that."""
    camera = spf.get_camera()
    if camera is None or camera.first_person:
        return True
    player.set_first_person(True)
    await sleep(0.5, pause_in_menus=False)
    camera, me = spf.get_camera(), spf.get_player()
    if camera is not None and not camera.first_person and me is not None:
        await _player_body._run(me.angle.z, 0.12)
        player.set_first_person(True)
        await sleep(0.4, pause_in_menus=False)
    return False


def _viewpoint(aim: Vec3, wide: float) -> Vec3 | None:
    """Where to stand to see a place, with nobody in between; None: it is good here."""
    here = _here()
    rays = []
    places = [here]
    for corners in spf.get_navmesh(aim, 450.0) or []:
        x, y, z = (sum(getattr(p, axis) for p in corners) / 3 for axis in "xyz")
        if 90 < math.hypot(x - aim.x, y - aim.y) < 360 and abs(z - aim.z) < 130:
            places.append(Vec3(x, y, z))
    for p in places:
        eye = Vec3(p.x, p.y, p.z + 118)
        side = _Frame(aim, spots.heading(p, aim))
        rays += [(eye, side.at(-6, right, 0)) for right in (0, -22, 22)]
        rays += [(eye, Vec3(p.x + dx, p.y + dy, p.z + 60)) for dx, dy in _SIDES]
    hits = spf.cast_rays(rays, "item") or []
    each = 3 + len(_SIDES)
    if len(hits) < len(rays):
        return None
    best, chosen = 1e9, here
    for n, p in enumerate(places):
        met = [bool(hit) for hit in hits[n * each : (n + 1) * each]]
        score = 300.0 * met[0] + 120.0 * sum(met[1:3]) + 150.0 * any(met[3:])
        score += abs(spots.flat(p, aim) - max(150.0, min(wide, 320.0)))
        score -= 60.0 if p is here else 0.0
        if score < best:
            best, chosen = score, p
    return None if chosen is here else chosen


def _to_see(pose: Pose) -> Vec3:
    """The point of a thing at which a picture is aimed."""
    foot = pose.foot
    return replace(foot, z=foot.z + max(min(pose.height / 2, 60.0) - 15, 0))


def _groups(points: Sequence[Vec3]) -> list[list[Vec3]]:
    """Things that fit on one picture together, as few pictures as may be."""
    groups = [[point] for point in points]
    while len(groups) > 1:
        wide, a, b = min(
            (max(math.dist((p.x, p.y, p.z), (q.x, q.y, q.z)) for p in one for q in two), a, b)
            for a, one in enumerate(groups)
            for b, two in enumerate(groups[:a])
        )
        if wide > _TOGETHER and len(groups) <= _PICTURES:
            break
        groups[b] += groups.pop(a)
    return groups


async def _before_all(work: Work, points: Sequence[Vec3]) -> None:
    """Pictures of before for every group of places; the last `show` has all of them."""
    names = []
    for group in _groups(points):
        middle = min(group, key=lambda at: max(spots.flat(at, other) for other in group))
        await _before(work, middle, max(spots.flat(middle, other) for other in group))
        if (view := work.view_of(middle)) is not None:
            names.append(view["name"])
    work.data["seen"] = names


async def _before(work: Work, at: Vec3, wide: float = 0.0) -> None:
    """A picture of the place as it was, from where the player can see it."""
    if work.view_of(at) is not None:
        return
    aim = Vec3(at.x, at.y, at.z + 15)
    eyes = await _own_eyes()
    if (spot := _viewpoint(aim, wide)) is not None:
        spf.set_position(PLAYER_FORM_ID, spot.x, spot.y, spot.z + 3)
        await sleep(0.4, pause_in_menus=False)
    await player.look_at(aim)
    name = work.next_view()
    made, me = await _shot(name), spf.get_player()
    player.set_first_person(eyes)
    if not made or me is None:
        return
    pos = [me.pos.x, me.pos.y, me.pos.z]
    place = [at.x, at.y, at.z]
    look = [me.angle.z, me.angle.x]
    work.data["views"].append(
        {"name": name, "cell": me.cell_name, "at": place, "pos": pos, "look": look}
    )
    work.save()


async def _show(work: Work) -> Reply:
    me = spf.get_player()
    views = [v for v in work.data["views"] if me is not None and v["cell"] == me.cell_name]
    if me is None or not views:
        return tools._done("There is no picture of before for this place: go there first.", False)
    names = []
    eyes = await _own_eyes()
    last = [view for view in views if view["name"] in work.data.get("seen", [])]
    others = [view for view in views if view not in last]
    for view in [*others[len(others) - max(3 - len(last), 0) :], *last]:
        spf.set_position(PLAYER_FORM_ID, *view["pos"])
        await sleep(0.5, pause_in_menus=False)
        at = view["at"]
        await player.look_at(Vec3(at[0], at[1], at[2] + 15))  # angles are lost between cells
        after = view["name"].replace("before", "after")
        if await _shot(after):
            names += [view["name"], after]
    spf.set_position(PLAYER_FORM_ID, me.pos.x, me.pos.y, me.pos.z)
    player.look(me.angle.z, me.angle.x)
    player.set_first_person(eyes)
    path = get_backend().join_pictures(names, "build_sheet", 1600 if len(names) < 4 else 1920)
    if not path:
        return tools._done("The game made no picture.", False)
    words = "Odd numbers are before, even ones after. Judge it: does anything hang, sink or stand "
    reply = tools._done(f"{words}wrong? There are: {_listed(work)}. {_ASK}")
    reply.image = path
    return reply


@_building
async def done(link: Link, args: Args) -> Reply:
    work = Work()
    what = str(args.get("what") or "")
    name = str(args.get("project") or "")
    if what == "drop" and name:
        if not work.knows(name):
            raise ValueError(f"there is no work {name!r}; nothing was dropped")
        work.begin(name)
    if not work.project and what != "open":
        raise ValueError("nothing is being built; begin with spf_build_place")
    work.check()
    if what == "open":
        work.begin(name)
        return tools._done(f"The work is {work.project!r}. There are: {_listed(work)}")
    if what == "show":
        return await _show(work)
    if what == "drop":
        if work.kept and not name:
            raise ValueError(
                f"the open work is {work.project!r} with {_listed(work)}, and it was kept already. "
                f"To take it away for good call drop with `project` {work.project!r}"
            )
        mod = work.data["mod"]
        hidden = len(work.hidden)
        count, gone = work.drop()
        note = f" The mod {mod!r} stays on the disk: the player can remove it." if mod else ""
        if not gone:
            note += (
                " The game has its plugin loaded: the empty project stays in Krypton until the "
                "player switches the mod off and restarts."
            )
        return tools._done(
            f"All {count} things are gone, with their lights, sounds and effects."
            f"{f' What was cleared is back ({hidden}).' if hidden else ''}{work.note}{note}"
        )
    if what not in ("keep", "mod"):
        raise ValueError("`what` is one of: show, keep, mod, drop, open")
    if not work.things and not work.hidden:
        raise ValueError("there is nothing to keep; `drop` ends the work")
    if what == "keep":
        warnings = work.keep()
        text = f"Saved as the Krypton project {work.project!r}."
        return tools._done(" ".join([text, *warnings, _MORE]))
    note = work.export(str(args.get("mod") or ""))
    more = any(thing.get(kind) for thing in work.things.values() for kind in extras.KINDS)
    text = f"The mod {work.data['mod']!r} is written: {note}"
    if more:
        text += (
            "\nLights, sounds and effects added to things work only where Krypton is installed too."
        )
    text += f"\n{_MORE}"
    return tools._done(text)
