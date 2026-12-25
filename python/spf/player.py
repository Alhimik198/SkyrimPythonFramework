"""Playing for the player: walk, look, fight, talk, trade and answer the game's windows.

``from spf import player``, then ``await player.go(ref)`` in an async task. Walking and fighting
press the player's own keys, so everything looks and counts as if a person did it. Only the
functions that take time are ``async``.
"""

from __future__ import annotations

import math
import time
from collections import deque
from collections.abc import Iterator, Sequence
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend
from spf.actor_ai import TRAVEL_JOG, TRAVEL_RUN, activate_ref, get_ref_details, has_line_of_sight
from spf.api import (
    call_papyrus_method,
    equip_item,
    get_actor,
    get_actor_extended,
    get_camera,
    get_form_details,
    get_inventory,
    get_player,
    get_quest,
    get_references_in_range,
    get_world,
    papyrus_form,
)
from spf.events import bus
from spf.npc_control import release_npc, travel_to
from spf.observe import find_path, get_node_positions
from spf.plugins import invoke_plugin_command
from spf.tasks import sleep, spawn_task
from spf.types import (
    PLAYER_FORM_ID,
    SIT_SLEEP_SITTING,
    EventContext,
    RefDetailsSnapshot,
    Vec3,
)

__all__ = [
    "Around",
    "Happening",
    "Me",
    "MenuItem",
    "Seen",
    "Talk",
    "Topic",
    "UiState",
    "Walk",
    "Watch",
    "about_me",
    "answer",
    "attack",
    "block",
    "buy",
    "call_menu",
    "choose_topic",
    "close_menus",
    "drop",
    "fight",
    "find",
    "get_menu_items",
    "get_menu_value",
    "get_ui",
    "go",
    "go_through",
    "holding",
    "invoke_menu",
    "jump",
    "key_of",
    "look",
    "look_around",
    "look_at",
    "loot",
    "open_barter",
    "open_container",
    "press",
    "put",
    "select_menu_item",
    "sell",
    "set_first_person",
    "set_game_speed",
    "set_menu_value",
    "shoot",
    "shout",
    "show_menu",
    "sneak",
    "take",
    "talk_to",
    "use",
    "use_item",
    "watch",
]

KEYS = {
    "forward": "Forward",
    "back": "Back",
    "left": "Strafe Left",
    "right": "Strafe Right",
    "jump": "Jump",
    "sprint": "Sprint",
    "sneak": "Sneak",
    "activate": "Activate",
    "attack": "Right Attack/Block",
    "block": "Left Attack/Block",
    "shout": "Shout",
    "draw": "Ready Weapon",
}
"""Short names of controls. Any name the game itself uses works as well."""

_MOUSE = {"Right Attack/Block": 256, "Left Attack/Block": 257}
_STEP = 0.1
_IDLE = 2.5  # seconds the AI may stand before the keys take over
_WALL = 1.2  # seconds without progress before stepping aside
_SPRINT_FROM = 700.0
_MESSAGE_BOX, _DIALOGUE, _LOADING = "MessageBoxMenu", "Dialogue Menu", "Loading Menu"
_HIDE_TALK = "_root.DialogueMenu_mc.StartHideMenu"
_PRICES = (  # of the item under the cursor: SkyUI and its kin, then the game's own menu
    "_root.Menu_mc.itemCard.itemInfo.value",
    "_root.Menu_mc.ItemCard_mc.itemInfo.value",
)
_ELERIUM = "EleriumInventoryMenu"  # EleriumUI shows its own window instead of the game's
_ELERIUM_MODES = {
    "InventoryMenu": ("bag",),
    "ContainerMenu": ("container", "pickpocket", "follower"),
    "BarterMenu": ("barter",),
    "GiftMenu": ("gift_give", "gift_take"),
}
_BACKDROP = frozenset(("Cursor Menu", "HUD Menu", "Fader Menu"))  # never a window to close
_BUSY_MENUS = frozenset(
    (_MESSAGE_BOX, _DIALOGUE, _LOADING, "ContainerMenu", "BarterMenu", "InventoryMenu")
)

Place = int | str | Sequence[float] | Vec3
"""A FormID, a name to `find`, or a point."""


async def _wait(seconds: float) -> None:
    await sleep(seconds, pause_in_menus=False)


# -- What is on the screen -------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Topic:
    """A line the player may say. `index` is its place in the list."""

    index: int
    text: str
    topic_id: int
    info_id: int
    never_said: bool


@dataclass(frozen=True, slots=True)
class UiState:
    """Windows of the game now. `message` is None when no message box waits for an answer."""

    is_paused: bool
    menus: tuple[str, ...]
    message: str | None
    buttons: tuple[str, ...]
    talking_to: int
    is_npc_speaking: bool
    topics: tuple[Topic, ...]
    subtitles: tuple[tuple[int, str], ...]

    def is_open(self, menu: str) -> bool:
        return menu in self.menus


def get_ui() -> UiState | None:
    """Open menus, the message box, the talk and the subtitles, or None when the game is loading."""
    raw = get_backend().player_ui_state()
    if raw is None:
        return None
    return UiState(
        is_paused=bool(raw["paused"]),
        menus=tuple(raw["menus"]),
        message=raw["message"],
        buttons=tuple(raw["buttons"]),
        talking_to=int(raw["talking_to"]),
        is_npc_speaking=bool(raw["speaking"]),
        topics=tuple(Topic(i, **t) for i, t in enumerate(raw["topics"])),
        subtitles=tuple((int(who), str(text)) for who, text in raw["subtitles"]),
    )


def _pick(options: Sequence[str], wanted: int | str) -> int:
    """Index of an option by number or by a part of its text, or -1."""
    if isinstance(wanted, int):
        return wanted if 0 <= wanted < len(options) else -1
    low = wanted.casefold()
    texts = [o.casefold() for o in options]
    if low in texts:
        return texts.index(low)
    return next((i for i, text in enumerate(texts) if low in text), -1)


def answer(button: int | str = 0) -> bool:
    """Press a button of the open message box, by number from 0 or by a part of its text."""
    ui = get_ui()
    if ui is None or ui.message is None:
        return False
    index = _pick(ui.buttons, button)
    return index >= 0 and call_menu(_MESSAGE_BOX, "buttonPress", float(index))


def show_menu(name: str, show: bool = True) -> bool:
    """Open or close a menu by its name in the game: "InventoryMenu", "MapMenu", "Journal Menu"."""
    return bool(get_backend().player_show_menu(str(name), bool(show)))


async def close_menus(timeout: float = 5.0) -> bool:
    """Close whatever pauses the game or takes the keys. A message box gets its first button."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        ui = get_ui()
        if ui is not None:
            if ui.message is not None:
                answer(0)
            elif ui.is_open(_LOADING):
                pass
            elif ui.is_paused:  # the topmost first: a talk goes on under a trade window
                shown = [name for name in ui.menus if name not in _BACKDROP]
                if shown:
                    show_menu(shown[-1], False)
            elif ui.is_open(_DIALOGUE):
                invoke_menu(_DIALOGUE, _HIDE_TALK)
            else:
                return True
        await _wait(0.3)
    return False


def call_menu(menu: str, method: str, *args: float | str | bool) -> bool:
    """Call what a button of an open menu calls in the game, such as "CloseMenu"."""
    # 0.0: the number under which the menu's script would wait for an answer; nobody waits.
    return bool(get_backend().player_menu_call(str(menu), str(method), [0.0, *args]))


def invoke_menu(menu: str, path: str, *args: float | str | bool) -> Any:
    """Call a function of an open menu's own script and return its number, text or flag."""
    return get_backend().player_menu_invoke(str(menu), str(path), list(args))


def get_menu_value(menu: str, path: str) -> float | str | bool | None:
    """A variable of an open menu's own script, e.g. "_root.Menu_mc._visible"."""
    return get_backend().player_menu_value(str(menu), str(path))


def set_menu_value(menu: str, path: str, value: float | str | bool) -> bool:
    return bool(get_backend().player_menu_set(str(menu), str(path), value))


# -- Keys and the view -----------------------------------------------------------------------


def key_of(control: str | int) -> int:
    """Code of the key bound to a control now (`KEYS` or the game's own name), or 0."""
    if isinstance(control, int):
        return control
    name = KEYS.get(control.casefold(), control)
    code = int(get_backend().player_control_key(name))
    return code if code != 255 else _MOUSE.get(name, 0)  # 255: not on the keyboard


def _hold(key: int, down: bool) -> None:
    get_backend().player_hold_key(key, down)


@contextmanager
def holding(control: str | int) -> Iterator[None]:
    """Hold a key inside the block. It is released however the block ends."""
    key = key_of(control)
    if not key:
        raise ValueError(f"no key is bound to {control!r}")
    _hold(key, True)
    try:
        yield
    finally:
        _hold(key, False)


async def press(control: str | int, seconds: float = 0.0) -> bool:
    """Press a key, by control or by key code. False when no key is bound to the control."""
    key = key_of(control)
    if not key:
        return False
    if seconds <= 0.0:
        _hold(key, True)
        _hold(key, False)
        await _wait(0.1)
    else:
        with holding(key):
            await _wait(seconds)
    return True


def look(yaw: float, pitch: float = 0.0, *, glide: float = 0.0) -> bool:
    """Turn the player and the view; radians, `pitch` > 0 looks down.

    At once, or smoothly with `glide`: the view is there after about three times that many seconds.
    """
    return bool(get_backend().player_look(float(yaw), float(pitch), float(glide)))


def set_first_person(first: bool = True) -> bool:
    return bool(get_backend().player_view(bool(first)))


def set_game_speed(multiplier: float = 1.0) -> bool:
    """Speed of the whole game, 1 = normal. The player's keys and scripts do not speed up."""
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


@dataclass(frozen=True, slots=True)
class Happening:
    """One thing that happened near the player. `form_id` is who or what it is about.

    `kind`: "said", "came", "place", "hit", "fight", "death", "item", "quest",
    "talk" or "window".
    """

    seconds: float
    kind: str
    text: str
    form_id: int = 0

    def __str__(self) -> str:
        return f"{self.seconds:.0f}s {self.text}"


class Watch:
    """Remembers what happens around the player, from `watch`."""

    def __init__(self, near: float, limit: int) -> None:
        self._near = near
        self._news: deque[Happening] = deque(maxlen=max(1, limit))
        self._began = time.monotonic()
        self._names: dict[int, str] = {PLAYER_FORM_ID: "you"}
        self._handlers = [
            bus.subscribe("actor_hit", self._on_hit),
            bus.subscribe("combat_state", self._on_combat),
            bus.subscribe("actor_death", self._on_death),
            bus.subscribe("container_changed", self._on_item),
            bus.subscribe("quest_stage", self._on_quest),
        ]
        self._task = spawn_task(self._look(), name="player.watch")

    def read(self) -> list[Happening]:
        """What happened since the last `read`, oldest first."""
        news = list(self._news)
        self._news.clear()
        return news

    def stop(self) -> None:
        for handler in self._handlers:
            bus.unsubscribe(handler)
        self._handlers.clear()
        self._task.cancel()

    def __enter__(self) -> Watch:
        return self

    def __exit__(self, *_: object) -> None:
        self.stop()

    def _add(self, kind: str, text: str, form_id: int = 0) -> None:
        if not any(n.text == text for n in list(self._news)[-5:]):
            self._news.append(Happening(time.monotonic() - self._began, kind, text, form_id))

    def _name(self, actor: int) -> str:
        if actor not in self._names:
            ref = get_ref_details(actor) if actor else None
            self._names[actor] = (ref.name if ref else "") or (
                "somebody" if ref is None or ref.is_actor else "something"
            )
        return self._names[actor]

    def _on_hit(self, event: EventContext) -> None:
        by, whom = int(event.payload["cause_id"]), int(event.payload["target_id"])
        if PLAYER_FORM_ID in (by, whom):
            other = whom if by == PLAYER_FORM_ID else by
            self._add("hit", f"{self._name(by)} hit {self._name(whom)}", other)

    def _on_combat(self, event: EventContext) -> None:
        who, whom = int(event.payload["actor_id"]), int(event.payload["target_id"])
        if event.payload["state"] == "combat":
            self._add("fight", f"{self._name(who)} fights {self._name(whom)}", who)
        elif event.payload["state"] == "none":
            self._add("fight", f"{self._name(who)} stopped fighting", who)

    def _on_death(self, event: EventContext) -> None:
        if event.payload["dead"]:
            who, by = int(event.payload["actor_id"]), int(event.payload["killer_id"])
            self._add(
                "death", f"{self._name(who)} died" + (f", by {self._name(by)}" if by else ""), who
            )

    def _on_item(self, event: EventContext) -> None:
        at = event.payload
        got = int(at["new_container_id"]) == PLAYER_FORM_ID
        if got or int(at["old_container_id"]) == PLAYER_FORM_ID:
            item = int(at["item_id"])
            name = _form_name(item) or f"0x{item:X}"
            self._add("item", f"{'got' if got else 'lost'} {abs(int(at['count']))} {name}", item)

    def _on_quest(self, event: EventContext) -> None:
        quest = get_quest(int(event.payload["quest_id"]))
        if quest is not None and quest.name:  # the nameless ones are the game's own machinery
            self._add("quest", f"quest {quest.name}: {event.payload['stage']}", quest.form_id)

    async def _look(self) -> None:
        place, windows, near, said = "", frozenset[str](), set[int](), set[tuple[int, str]]()
        calm, talking = frozenset[str](), 0  # menus that are always there
        turn = 0
        while True:
            ui = get_ui()
            if ui is not None:
                lines = {(who, text) for who, text in ui.subtitles if text}
                for who, text in ui.subtitles:
                    if (who, text) in lines - said:
                        self._add("said", f"{self._name(who)}: {text}", who)
                said = lines
                if ui.talking_to and ui.talking_to != talking:
                    name = self._name(ui.talking_to)
                    self._add("talk", f"a talk with {name} began", ui.talking_to)
                talking = ui.talking_to
                if not ui.is_paused:
                    calm = frozenset(ui.menus)
                elif not ui.is_open(_LOADING):
                    for menu in ui.menus:
                        if menu not in calm | windows | _BACKDROP:
                            self._add("window", f"window {menu}")
                windows = frozenset(ui.menus) if ui.is_paused else frozenset()
            world = get_world() if turn % 3 == 0 else None
            if world is not None:
                here = world.cell_name or world.location_name or world.worldspace_name
                if place and here and here != place:
                    self._add("place", f"you are in {here}")
                place = here or place
                people = (
                    get_references_in_range(PLAYER_FORM_ID, self._near, 32, actors_only=True) or []
                )
                now = {r.form_id for r in people if r.form_id != PLAYER_FORM_ID and not r.is_dead}
                if turn:  # those who were here from the start did not come
                    for ref in people:
                        if ref.form_id in now - near:
                            self._names[ref.form_id] = ref.name or "somebody"
                            self._add("came", f"{self._names[ref.form_id]} is near", ref.form_id)
                near = now
            turn += 1
            await _wait(0.4)


def watch(near: float = 350.0, *, limit: int = 200) -> Watch:
    """Start remembering what happens around the player: who spoke, came near, struck or died, what
    was taken or given, where the player got to. `read()` it now and then, `stop()` it at the end.
    """
    return Watch(near, limit)


# -- Walking ---------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Walk:
    """How a walk ended. True when the player arrived.

    `reason`: "arrived", "timeout", "stuck", "no way", "gone" (the target or the player), "seated",
    "no door", "player" (the person at the keyboard took over), or "menu" when a window opened: see
    `get_ui`.
    """

    reason: str
    distance: float = -1.0

    def __bool__(self) -> bool:
        return self.reason == "arrived"


def _place_of(ref: RefDetailsSnapshot) -> int:
    """The interior cell, or the worldspace outdoors."""
    return ref.worldspace_form_id or ref.cell_form_id


async def _step_aside(yaw: float, side: float, seconds: float) -> None:
    look(yaw + side, glide=0.06)
    with holding("forward"):
        await _wait(seconds)
        await press("jump")
        await _wait(0.3)


def _on_way(at: Vec3, points: Sequence[Vec3], step: int) -> tuple[int, Vec3, float]:
    """Where on the way somebody is: the next point, the nearest place on the line, how far off.

    Looks ahead from `step` only, and not far: a way may pass the same place twice.
    """
    best = (step, points[step], math.inf)
    ahead = 0.0
    for i in range(step, len(points)):
        a, b = points[max(i - 1, 0)], points[i]
        dx, dy = b.x - a.x, b.y - a.y
        long = dx * dx + dy * dy
        part = ((at.x - a.x) * dx + (at.y - a.y) * dy) / long if long > 1.0 else 1.0
        part = min(max(part, 0.0), 1.0)
        near = Vec3(a.x + dx * part, a.y + dy * part, a.z + (b.z - a.z) * part)
        off = math.hypot(at.x - near.x, at.y - near.y, 0.5 * (at.z - near.z))
        if off < best[2] - 1.0:
            best = (i, near, off)
        ahead += math.sqrt(long) * (1.0 - part)
        if ahead > max(400.0, 2.0 * best[2]):
            break
    return best


def _length(at: Vec3, points: Sequence[Vec3], step: int) -> float:
    whole = 0.0
    for point in points[step:]:
        whole += _flat(at, point)
        at = point
    return whole


def _xyz(point: Vec3) -> tuple[float, float, float]:
    return point.x, point.y, point.z


def _further(at: Vec3, points: Sequence[Vec3], step: int, reach: float) -> Vec3:
    """The point `reach` ahead along the way: people look there, not at their feet."""
    here = at
    for point in points[step:]:
        far = _flat(here, point)
        if far >= reach:
            part = reach / far
            return Vec3(*(p + (q - p) * part for p, q in zip(_xyz(here), _xyz(point), strict=True)))
        reach -= far
        here = point
    return points[-1]


async def _led(target: Place, reach: float, sprint: bool, end: float) -> Walk | None:
    """Let the game's own AI walk the player, as it walks an NPC; None when it does not get on.

    It keeps to the roads, turns like a person and opens doors on its way.
    """
    heading: Vec3 | None = None  # where the order leads
    stop: Vec3 | None = None  # a stop on the way when the goal is not loaded yet
    rested, since = None, time.monotonic()
    ended: list[str] = []

    def over(ev: EventContext) -> None:
        if ev.payload.get("actor_id") == PLAYER_FORM_ID:
            ended.append(str(ev.payload.get("result", "")))

    listener = bus.subscribe("npc_travel_end", over)
    try:
        while True:
            me, goal, ui = get_player(), _spot(target), get_ui()
            if me is None or ui is None:
                if time.monotonic() > end:
                    return Walk("timeout")
                await _wait(0.2)
                continue
            if goal is None:
                return Walk("gone")
            left = _flat(me.pos, goal)
            if left <= reach and abs(me.pos.z - goal.z) < 250.0:
                return Walk("arrived", left)
            if time.monotonic() > end:
                return Walk("timeout", left)
            if ui.is_paused or _BUSY_MENUS.intersection(ui.menus):
                return Walk("menu", left)
            if "player" in ended:
                return Walk("player", left)
            now = time.monotonic()
            if rested is None or _flat(rested, me.pos) > 60.0:
                rested, since = me.pos, now
            elif now - since > _IDLE:
                return None
            there = stop is not None and _flat(me.pos, stop) < 300.0
            if heading is None or there or _flat(heading, goal) > max(100.0, left * 0.2):
                heading, stop = goal, None
                if not isinstance(target, int):
                    path = find_path(PLAYER_FORM_ID, goal)
                    if path is not None and path.points and not path.reachable:
                        stop = path.points[-1]
                        if _flat(me.pos, stop) < 300.0:
                            return None
                place = target if isinstance(target, int) else stop or goal
                speed = TRAVEL_RUN if sprint else TRAVEL_JOG
                near = max(reach * 0.7, 40.0)
                ended.clear()
                if not travel_to(
                    PLAYER_FORM_ID, place, near, speed, stay=True, stop_on_combat=False
                ):
                    return None
            await _wait(_STEP)
            # "cancelled" is the order before this one.
            if not {"player", "arrived", "cancelled"}.issuperset(ended):
                return None
    finally:
        bus.unsubscribe(listener)
        release_npc(PLAYER_FORM_ID, "package")


async def _walk(target: Place, reach: float, sprint: bool, end: float) -> Walk:
    """Walk to a target in the same place, following it when it moves."""
    points: list[Vec3] = []
    planned: Vec3 | None = None
    caught: Vec3 | None = None
    was: Vec3 | None = None
    began = drawn = looked = 0.0
    step = stuck = 0
    best, since = math.inf, time.monotonic()
    while True:
        me, goal, ui = get_player(), _spot(target), get_ui()
        if me is None or ui is None:
            if time.monotonic() > end:
                return Walk("timeout")
            await _wait(0.2)
            continue
        if goal is None:
            return Walk("gone")
        left = _flat(me.pos, goal)
        if left <= reach and abs(me.pos.z - goal.z) < 250.0:
            return Walk("arrived", left)
        if time.monotonic() > end:
            return Walk("timeout", left)
        if ui.is_paused or _BUSY_MENUS.intersection(ui.menus):
            return Walk("menu", left)
        if planned is None or _flat(planned, goal) > max(100.0, left * 0.2):
            path = find_path(PLAYER_FORM_ID, goal)
            if path is None or not path.points:
                return Walk("no way", left)
            points, planned, step = [*path.points, *([goal] if path.reachable else [])], goal, 0
            best, since, began = math.inf, time.monotonic(), left
            drawn = since
        step, place, off = _on_way(me.pos, points, step)
        rest = _length(place, points, step)
        if rest < 45.0 and off < 90.0:
            if left > began - 300.0:
                return Walk("no way", left)
            planned = None  # more of the world is loaded now: look for the next part of the way
            continue
        now = time.monotonic()
        if off > 500.0 and now - drawn > 1.0:  # thrown off the way
            planned = None
            continue
        # Fast legs look further ahead, or they run past every bend and turn back.
        pace = _flat(me.pos, was) / max(now - looked, 0.01) if was is not None else 0.0
        was, looked = me.pos, now
        aim = _further(place, points, step, 60.0 if stuck else min(max(150.0, pace * 0.35), 600.0))
        yaw = math.atan2(aim.x - me.pos.x, aim.y - me.pos.y)
        if rest + off < best - 5.0:
            best, since = rest + off, now
        elif now - since > _WALL:
            if caught is None or _flat(me.pos, caught) > 400.0:
                caught, stuck = me.pos, 0  # another obstacle, not the same one again
            stuck += 1
            if stuck > 8:
                return Walk("stuck", left)
            _hands.release()
            side = (2.3, -2.3, 1.4, -1.4)[(stuck - 1) % 4]  # back and aside, then along the wall
            await _step_aside(yaw, side, 0.4 + 0.15 * stuck)
            planned = None
            continue
        if stuck and caught is not None and _flat(me.pos, caught) > 400.0:
            stuck = 0
        look(yaw, glide=0.2)
        _hands.hold("forward")
        if sprint and left > _SPRINT_FROM:
            _hands.hold("sprint")
        else:
            _hands.release("sprint")
        await _wait(_STEP)


class _Hands:
    """Keys a walk holds, so that each is pressed and released once."""

    def __init__(self) -> None:
        self._held: dict[str, int] = {}

    def hold(self, control: str) -> None:
        if control not in self._held and (key := key_of(control)):
            self._held[control] = key
            _hold(key, True)

    def release(self, *controls: str) -> None:
        for control in controls or tuple(self._held):
            if (key := self._held.pop(control, 0)) != 0:
                _hold(key, False)


_hands = _Hands()


def _route(target: int) -> list[int] | None:
    """Doors between the player and a reference; empty in one place, None when there is no way."""
    find_route = getattr(get_backend(), "find_door_route", None)
    route = find_route(PLAYER_FORM_ID, target) if find_route else None
    return None if route is None else [int(door) for door in route]


async def go(
    target: Place,
    *,
    reach: float = 120.0,
    sprint: bool = True,
    timeout: float = 90.0,
    keys: bool = False,
) -> Walk:
    """Walk to a reference or a point over the navmesh, following a target that moves.

    The game's AI leads the player as it leads NPCs. Where it does not get on, and always with
    `keys=True`, the walk holds the movement keys itself; only then does `sprint` really sprint.

    A reference in another place is reached through as many doors as it takes, except locked ones.
    The keys are released however it ends. Not for a player on a horse.
    """
    if isinstance(target, str):
        target = find(target)
    end = time.monotonic() + timeout
    me = get_actor(PLAYER_FORM_ID)
    if me is not None and me.sit_sleep_state >= SIT_SLEEP_SITTING:
        await press("forward", 0.3)
        await _wait(2.0)
        me = get_actor(PLAYER_FORM_ID)
        if me is not None and me.sit_sleep_state >= SIT_SLEEP_SITTING:
            return Walk("seated")
    if isinstance(target, int):
        if get_ref_details(target) is None:
            return Walk("gone")
        route = _route(target)
        if route is None:
            return Walk("no door")
        for door in route:
            left = end - time.monotonic()
            passed = await go_through(door, sprint=sprint, timeout=left, keys=keys)
            if not passed:
                return passed
    if not keys and (led := await _led(target, reach, sprint, end)) is not None:
        return led
    try:
        return await _walk(target, reach, sprint, end)
    finally:
        _hands.release()


async def go_through(
    door: int | str, *, sprint: bool = True, timeout: float = 60.0, keys: bool = False
) -> Walk:
    """Walk to a door, open it and wait until the player stands on the other side."""
    if isinstance(door, str):
        door = find(door)
    end = time.monotonic() + timeout
    came = await go(door, reach=130.0, sprint=sprint, timeout=timeout, keys=keys)
    here = get_ref_details(PLAYER_FORM_ID)
    ref = get_ref_details(door)
    if not came or here is None or ref is None:
        return came if not came else Walk("gone")
    activate_ref(door)
    if not ref.leads_to_form_id:  # a door inside one place
        await _wait(1.0)
        return came
    while time.monotonic() < end:
        await _wait(0.3)
        ui, now = get_ui(), get_ref_details(PLAYER_FORM_ID)
        if ui is None or now is None or ui.is_open(_LOADING):
            continue
        if ui.message is not None:
            return Walk("menu")
        if _place_of(now) != _place_of(here):
            await _wait(0.5)
            return Walk("arrived", 0.0)
    return Walk("timeout")


async def use(ref: int | str, *, timeout: float = 60.0) -> Walk:
    """Walk to a thing and activate it: a lever, a chair, a book, an item lying around."""
    if isinstance(ref, str):
        ref = find(ref)
    came = await go(ref, timeout=timeout)
    if came:
        await look_at(ref)
        activate_ref(ref)
        await _wait(0.4)
    return came


# -- Fighting --------------------------------------------------------------------------------


async def _draw() -> bool:
    for i in range(30):
        me = get_actor(PLAYER_FORM_ID)
        if me is None:
            return False
        if me.is_weapon_drawn:
            return True
        if i % 15 == 0:
            await press("draw")
        await _wait(0.1)
    return False


_SWINGS = ("weapon_swing", "spell_cast", "spell_fire")


class _Deeds:
    """Counts what the player's character really does, as the game reports it."""

    def __init__(self, *names: str) -> None:
        self.count = 0
        self._names = names
        self._id = 0

    def __enter__(self) -> _Deeds:
        self._id = bus.subscribe("actor_action", self._note)
        return self

    def __exit__(self, *_: object) -> None:
        bus.unsubscribe(self._id)

    def _note(self, event: EventContext) -> None:
        at = event.payload
        if at.get("actor_id") == PLAYER_FORM_ID and at.get("action_name") in self._names:
            self.count += 1

    async def reach(self, count: int, seconds: float) -> bool:
        """Wait until there were this many."""
        end = time.monotonic() + seconds
        while self.count < count and time.monotonic() < end:
            await _wait(0.05)
        return self.count >= count


async def attack(target: Place | None = None, *, times: int = 1, power: bool = False) -> bool:
    """Swing the weapon in the right hand, at a target if given. Draws it first.

    True when the character swung every time, whether it hit or not.
    """
    if not await _draw():
        return False
    if isinstance(target, str):
        target = find(target)
    with _Deeds(*_SWINGS) as deeds:
        for _ in range(max(1, times)):
            before = deeds.count
            for _ in range(3):  # a press while the last swing still ends is lost
                if target is not None and not await look_at(target):
                    return False
                await press("attack", 0.7 if power else 0.1)  # a tap of one frame does nothing
                if await deeds.reach(before + 1, 0.9):
                    break
            else:
                return False
            await _wait(0.8 if power else 0.4)
    return True


async def fight(target: int | str, *, ranged: bool = False, timeout: float = 60.0) -> bool:
    """Fight an actor until it is dead (then True): keep close to it, or shoot when `ranged`."""
    if isinstance(target, str):
        target = find(target)
    end = time.monotonic() + timeout
    blows = missed = 0
    while time.monotonic() < end:
        foe, me, ui = get_actor(target), get_player(), get_ui()
        if foe is not None and foe.is_dead:
            return True
        if foe is None or me is None or me.health <= 0.0 or (ui is not None and ui.is_paused):
            return False
        if missed > 4:  # nothing to strike with, or held by an animation
            return False
        if ranged:
            missed = 0 if await shoot(target) else missed + 1
            continue
        if _flat(me.pos, foe.pos) > 140.0:
            left = max(0.5, min(4.0, end - time.monotonic()))
            walk = await go(target, reach=110.0, timeout=left)
            if not walk and walk.reason not in ("timeout", "stuck", "no way"):
                return False
        blows += 1
        missed = 0 if await attack(target, power=blows % 4 == 0) else missed + 1
    return False


def _in_the_way(target: Place) -> int:
    """Somebody alive who stands on the line between the player and a target, or 0."""
    me, goal = get_player(), _spot(target)
    if me is None or goal is None:
        return 0
    dx, dy, far = goal.x - me.pos.x, goal.y - me.pos.y, _flat(me.pos, goal)
    if far < 1.0:
        return 0
    for ref in get_references_in_range(PLAYER_FORM_ID, far, 64, actors_only=True) or []:
        if ref.form_id in (PLAYER_FORM_ID, target) or ref.is_dead:
            continue
        x, y = ref.pos.x - me.pos.x, ref.pos.y - me.pos.y
        along, aside = (x * dx + y * dy) / far, abs(x * dy - y * dx) / far
        level = me.pos.z + (goal.z - me.pos.z) * along / far  # height of the line there
        if 0.0 < along < far - 60.0 and aside < 60.0 and abs(ref.pos.z - level) < 150.0:
            return ref.form_id
    return 0


async def shoot(target: Place | None = None, *, draw_time: float = 1.6) -> bool:
    """Draw the bow in hand (or load a crossbow), aim and let go. Aims straight at the target.

    True when the arrow left the bow. With somebody else on the line to the target it waits up to
    3 s for a clear shot, then puts the arrow away.
    """
    if isinstance(target, str):
        target = find(target)
    if not await _draw() or not (key := key_of("attack")):
        return False
    with _Deeds("bow_release") as deeds:
        with holding(key):
            await _wait(max(0.3, draw_time - 0.4))
            if target is not None:
                patience = time.monotonic() + 3.0
                while _in_the_way(target):
                    if time.monotonic() > patience:
                        await press("draw")
                        await _wait(0.5)
                        return False
                    await _wait(0.2)
                await look_at(target)
        shot = await deeds.reach(1, 1.0)
    await _wait(0.6)
    return shot


async def block(seconds: float = 1.0) -> bool:
    """Hold the block. True when the character did raise it."""
    if not await _draw() or not (key := key_of("block")):
        return False
    raised = False
    end = time.monotonic() + seconds
    with holding(key):
        while time.monotonic() < end:
            await _wait(0.1)
            me = None if raised else get_actor_extended(PLAYER_FORM_ID)
            raised = raised or (me is not None and me.is_blocking)
    return raised


async def shout(seconds: float = 1.2) -> bool:
    """Use the equipped shout or power. Held longer, the shout has more words.

    True when the voice was used: not while it recovers, nor with nothing equipped.
    """
    with _Deeds("voice_cast", "voice_fire") as deeds:
        return await press("shout", seconds) and await deeds.reach(1, 1.5)


async def jump() -> bool:
    return await press("jump")


async def sneak(on: bool = True) -> bool:
    """Start or stop sneaking. True when the player is as asked."""
    for _ in range(3):
        me = get_actor(PLAYER_FORM_ID)
        if me is not None and me.is_sneaking == on:
            return True
        await press("sneak")
        await _wait(0.7)
    me = get_actor(PLAYER_FORM_ID)
    return me is not None and me.is_sneaking == on


# -- Things ----------------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class MenuItem:
    """A line of an item menu. `owner_id` tells whose it is: the player's or the other side's."""

    index: int
    form_id: int
    name: str
    count: int
    is_equipped: bool
    owner_id: int


def get_menu_items(menu: str = "InventoryMenu") -> list[MenuItem] | None:
    """Items of the open "InventoryMenu", "ContainerMenu", "BarterMenu" or "GiftMenu".

    The names stay the same when EleriumUI shows its own window instead.
    """
    if _is_elerium():
        lines = _elerium_items(menu)
        return None if lines is None else [line for line, _ in lines]
    raw = get_backend().player_menu_items(str(menu))
    return None if raw is None else [MenuItem(**item) for item in raw]


def select_menu_item(menu: str, index: int) -> bool:
    """Put the cursor of an item menu on a line, by its `index`."""
    return bool(get_backend().player_menu_select(str(menu), int(index)))


def _is_elerium() -> bool:
    ui = get_ui()
    return ui is not None and ui.is_open(_ELERIUM)


def _elerium(command: str, **args: Any) -> dict[str, Any] | None:
    """A command of EleriumUI, or None when it refused. The reason goes to the log."""
    try:
        return invoke_plugin_command("EleriumUI", command, args)
    except RuntimeError as error:
        get_backend().log_info(f"[player] {error}")
        return None


def _elerium_items(menu: str) -> list[tuple[MenuItem, int]] | None:
    """Items of EleriumUI's window, each with the number that tells copies apart."""
    state = _elerium("state")
    if state is None or state.get("mode") not in _ELERIUM_MODES.get(menu, ()):
        return None
    other = int(state.get("container_id") or state.get("merchant_id") or 0)
    sides = [("bag", PLAYER_FORM_ID)]
    if menu != "InventoryMenu":
        sides.insert(0, ("other", other))
    found: list[tuple[MenuItem, int]] = []
    seen: set[tuple[int, int, int]] = set()  # the list may shift between two pages
    for side, owner in sides:
        offset: int | None = 0
        while offset is not None:
            page = _elerium("items", side=side, offset=offset, limit=100)
            if page is None:
                return None
            for raw in page["items"]:
                key = (owner, int(raw["form_id"]), int(raw["sig"]))
                if key in seen:
                    continue
                seen.add(key)
                line = MenuItem(
                    index=len(found),
                    form_id=int(raw["form_id"]),
                    name=raw["name"],
                    count=int(raw["count"]),
                    is_equipped=bool(raw["worn"]),
                    owner_id=owner,
                )
                found.append((line, int(raw["sig"])))
            offset = page.get("next_offset")
    return found


def _elerium_move(menu: str, command: str, item: int | str, count: int, mine: bool) -> bool:
    lines = _elerium_items(menu) or []
    line = _find_in([line for line, _ in lines], item, mine)
    if line is None:
        return False
    amount = min(count, line.count)
    done = _elerium(command, form_id=line.form_id, sig=lines[line.index][1], count=amount)
    return done is not None and done.get("moved") != 0


async def _opened(menu: str, timeout: float = 5.0) -> bool:
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if get_menu_items(menu) is not None:
            await _wait(0.4)  # the list is laid out, and another mod's window has taken over
            if get_menu_items(menu) is not None:
                return True
        await _wait(0.15)
    return False


def open_container(ref: int) -> bool:
    """Show what a container, a body or an NPC carries, from any distance. Nothing is stolen."""
    return bool(get_backend().player_open_container(int(ref)))


def open_barter(merchant: int) -> bool:
    """Show the trade window of an NPC that is a merchant."""
    return bool(get_backend().player_open_barter(int(merchant)))


def _find_in(items: Sequence[MenuItem], item: int | str, mine: bool) -> MenuItem | None:
    lines = [i for i in items if (i.owner_id == PLAYER_FORM_ID) == mine and i.count > 0]
    if isinstance(item, int):
        return next((line for line in lines if line.form_id == item), None)
    index = _pick([line.name for line in lines], item)
    return lines[index] if index >= 0 else None


def use_item(item_id: int) -> bool:
    """Eat, drink, read or put on an item the player carries."""
    return equip_item(PLAYER_FORM_ID, item_id)


def drop(item_id: int, count: int = 1) -> bool:
    """Drop an item from the player's inventory to the ground."""
    held = sum(i.count for i in get_inventory(PLAYER_FORM_ID) or () if i.form_id == item_id)
    if held < count:
        return False
    call_papyrus_method(
        PLAYER_FORM_ID, "ObjectReference", "DropObject", papyrus_form(item_id), count
    )
    return True


async def loot(ref: int | str, *, timeout: float = 60.0) -> bool:
    """Walk to a container or a body and open it as the player does. Then `take`."""
    return bool(await use(ref, timeout=timeout)) and await _opened("ContainerMenu")


async def _choose(menu: str, item: int | str, mine: bool) -> MenuItem | None:
    """Put the cursor on an item of one side, switching to the tab of that side."""
    lists = "_root.Menu_mc.inventoryLists."
    tab = 1.0 if mine else 0.0
    if get_menu_value(menu, lists + "categoryList.activeSegment") not in (None, tab):
        set_menu_value(menu, lists + "tabBar.activeTab", tab)
        set_menu_value(menu, lists + "categoryList.activeSegment", tab)
        invoke_menu(menu, lists + "showItemsList")
        await _wait(0.4)
    line = _find_in(get_menu_items(menu) or (), item, mine)
    if line is None or not select_menu_item(menu, line.index):
        return None
    return line


async def _transfer(item: int | str, count: int, taking: bool) -> bool:
    if _is_elerium():
        return _elerium_move(
            "ContainerMenu", "take" if taking else "store", item, count, not taking
        )
    line = await _choose("ContainerMenu", item, mine=not taking)
    if line is None:
        return False
    await _wait(0.15)
    done = call_menu("ContainerMenu", "ItemTransfer", float(min(count, line.count)), taking)
    await _wait(0.3)
    return done


async def take(item: int | str, count: int = 1) -> bool:
    """Take an item out of the open container, by FormID or by a part of its name."""
    return await _transfer(item, count, True)


async def put(item: int | str, count: int = 1) -> bool:
    """Put an item of the player into the open container."""
    return await _transfer(item, count, False)


async def _trade(item: int | str, count: int, buying: bool) -> bool:
    if _is_elerium():
        return _elerium_move("BarterMenu", "buy" if buying else "sell", item, count, not buying)
    line = await _choose("BarterMenu", item, mine=not buying)
    if line is None:
        return False
    await _wait(0.4)  # the menu asks for the price itself
    values = (get_menu_value("BarterMenu", path) for path in _PRICES)
    price = next((v for v in values if isinstance(v, int | float)), None)
    if price is None:
        return False
    amount = float(min(count, line.count))
    done = call_menu("BarterMenu", "ItemSelect", amount, float(price), buying)
    await _wait(0.4)
    return done


async def buy(item: int | str, count: int = 1) -> bool:
    """Buy an item in the open trade window, by FormID or by a part of its name."""
    return await _trade(item, count, True)


async def sell(item: int | str, count: int = 1) -> bool:
    """Sell an item in the open trade window, by FormID or by a part of its name."""
    return await _trade(item, count, False)


# -- Talking ---------------------------------------------------------------------------------


def choose_topic(topic: int | str) -> bool:
    """Say a line of the open talk, by number from 0 or by a part of its text."""
    ui = get_ui()
    index = _pick([t.text for t in ui.topics], topic) if ui else -1
    return index >= 0 and call_menu(_DIALOGUE, "TopicClicked", float(index))


class Talk:
    """A talk with an NPC, from `talk_to`. `heard` keeps what the NPC has said."""

    def __init__(self, npc: int) -> None:
        self.npc = npc
        self.heard: list[str] = []

    @property
    def is_open(self) -> bool:
        ui = get_ui()
        return ui is not None and ui.is_open(_DIALOGUE)

    @property
    def topics(self) -> list[Topic]:
        ui = get_ui()
        return list(ui.topics) if ui else []

    async def listen(self, *, skip: bool = False, timeout: float = 60.0) -> list[str]:
        """Wait until the NPC has finished, and return what it said. `skip` cuts it short."""
        said: list[str] = []
        end = time.monotonic() + timeout
        quiet = 0
        while time.monotonic() < end and quiet < 4:
            ui = get_ui()
            if ui is None or ui.message is not None or not ui.is_open(_DIALOGUE):
                break
            lines = [text for who, text in ui.subtitles if who == self.npc and text]
            for text in lines:
                if text not in said[-2:]:
                    said.append(text)
            if ui.is_npc_speaking or lines:
                quiet = 0
                if skip:
                    call_menu(_DIALOGUE, "SkipText")
            else:
                quiet += 1
            await _wait(0.15)
        self.heard += said
        return said

    async def say(self, topic: int | str, *, skip: bool = False) -> list[str] | None:
        """Say a line and return the answer, or None when there is no such line."""
        if not choose_topic(topic):
            return None
        await _wait(0.4)
        return await self.listen(skip=skip)

    async def leave(self) -> None:
        for i in range(20):
            if not self.is_open:
                return
            if i == 0:
                invoke_menu(_DIALOGUE, _HIDE_TALK)  # fades out, then tells the game
            elif i % 8 == 0:
                call_menu(_DIALOGUE, "CloseMenu")
            await _wait(0.3)

    async def __aenter__(self) -> Talk:
        return self

    async def __aexit__(self, *_: object) -> None:
        await self.leave()


async def talk_to(npc: int | str, *, skip: bool = False, timeout: float = 60.0) -> Talk | None:
    """Walk to an NPC and start a talk. None when it did not begin: an NPC may only greet.

    ``async with`` ends the talk when the block is left.
    """
    if isinstance(npc, str):
        npc = find(npc)
    if not await go(npc, reach=130.0, timeout=timeout):
        return None
    talk = Talk(npc)
    for _ in range(3):
        await look_at(npc)
        activate_ref(npc)
        for _ in range(10):
            await _wait(0.2)
            if talk.is_open:
                await talk.listen(skip=skip)
                return talk if talk.is_open else None
    return None
