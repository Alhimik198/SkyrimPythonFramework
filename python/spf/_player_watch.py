"""Part of spf.player. What has happened around the player since the last look."""

from __future__ import annotations

import time
from collections import deque
from dataclasses import dataclass

from spf._player_sight import _form_name
from spf._player_ui import _BACKDROP, _LOADING, _wait, get_ui
from spf.actor_ai import get_ref_details
from spf.api import get_quest, get_references_in_range, get_world
from spf.events import bus
from spf.tasks import spawn_task
from spf.types import PLAYER_FORM_ID, EventContext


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
            bus.subscribe("game_pre_load", self._on_load),
        ]
        self._items: dict[int, str] = {}
        self._task = spawn_task(self._look(), name="player.watch", session_bound=False)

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

    def _on_load(self, _event: EventContext) -> None:
        """Another save gives the same ids to others."""
        self._names = {PLAYER_FORM_ID: "you"}
        self._items.clear()

    def _name(self, actor: int) -> str:
        if len(self._names) > 512:
            self._names = {PLAYER_FORM_ID: "you"}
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
            if item not in self._items:  # each question to the game costs a frame
                self._items[item] = _form_name(item) or f"0x{item:X}"
            name = self._items[item]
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
            still = ui is None or ui.is_paused  # nobody comes or goes in a menu
            world = get_world() if turn % 3 == 0 and not still else None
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
