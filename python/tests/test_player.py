"""spf.player on a small imitation of the game: held keys move the player where it looks."""

from __future__ import annotations

import json
import math
from types import SimpleNamespace

import pytest

import spf
from spf import player
from spf.timers import scheduler
from spf.types import Vec3

NPC, DOOR, FAR_DOOR, CHEST = 0x501, 0x601, 0x602, 0x701
CLOCK = [0.0]


class Game:
    def __init__(self, mock) -> None:
        self.mock = mock
        self.held: set[int] = set()
        self.taps: list[int] = []
        self.yaw = 0.0
        self.read = 0
        self.wall = False
        mock.player = {
            "form_id": 0x14,
            "name": "P",
            "health": 10.0,
            "max_health": 10.0,
            "pos": {"x": 0.0, "y": 0.0, "z": 0.0},
        }
        self.place(0x14, 0.0, 0.0)
        mock.player_look = self.look

    def place(self, ref: int, x: float, y: float, world: int = 1, leads_to: int = 0) -> None:
        self.mock.ref_details[ref] = {
            "valid": True,
            "form_id": ref,
            "pos": {"x": x, "y": y, "z": 0.0},
            "worldspace_form_id": world,
            "leads_to_form_id": leads_to,
        }

    def look(self, yaw: float, pitch: float) -> bool:
        self.yaw = yaw
        return True

    def step(self, seconds: float) -> None:
        for call in self.mock.papyrus_calls[self.read :]:
            if call[:2] == ("static", "Input"):
                key = json.loads(call[3])[0]
                if call[2] == "HoldKey":
                    self.held.add(key)
                elif call[2] == "ReleaseKey":
                    self.held.discard(key)
                else:
                    self.taps.append(key)
        self.read = len(self.mock.papyrus_calls)
        if player.key_of("forward") in self.held and not self.wall:
            far = (700.0 if player.key_of("sprint") in self.held else 350.0) * seconds
            at = self.mock.player["pos"]
            at["x"] += math.sin(self.yaw) * far
            at["y"] += math.cos(self.yaw) * far
            self.mock.ref_details[0x14]["pos"] = at

    def run(self, coro, seconds: float, each=None):
        result: list = []

        async def wrapped() -> None:
            result.append(await coro)

        task = spf.spawn_task(wrapped())
        for _ in range(round(seconds / 0.05)):
            CLOCK[0] += 0.05
            self.step(0.05)
            if each:
                each()
            scheduler.tick(CLOCK[0])
            if task.done:
                break
        assert task.done and task.error is None, task.error
        self.step(0.0)
        return result[0]


@pytest.fixture
def game(isolated_spf_runtime, monkeypatch):
    CLOCK[0] = 0.0
    monkeypatch.setattr("time.monotonic", lambda: CLOCK[0])
    monkeypatch.setattr(scheduler, "_clock", lambda: CLOCK[0])
    return Game(isolated_spf_runtime)


def test_walks_after_a_moving_target(game) -> None:
    game.place(NPC, 1500.0, 0.0)

    def flee() -> None:
        game.mock.ref_details[NPC]["pos"]["y"] += 8.0

    came = game.run(player.go(NPC), 30.0, flee)
    assert came and came.reason == "arrived" and came.distance <= 120.0
    assert game.mock.player["pos"]["y"] > 100.0 and not game.held


def test_a_point_run_past_is_behind() -> None:
    path = [Vec3(0.0, 0.0, 0.0), Vec3(300.0, 0.0, 0.0)]
    assert player._is_behind(Vec3(100.0, 20.0, 0.0), path, 0)
    assert not player._is_behind(Vec3(-100.0, 0.0, 0.0), path, 0)
    assert not player._is_behind(Vec3(200.0, 0.0, 0.0), path, 1)


def test_walk_ends_for_a_reason(game) -> None:
    assert game.run(player.go(0x999), 1.0).reason == "gone"
    game.wall = True
    came = game.run(player.go((900.0, 0.0, 0.0)), 60.0)
    assert not came and came.reason == "stuck" and not game.held
    game.wall = False
    game.mock.ui_state["menus"] = ["HUD Menu", "MessageBoxMenu"]
    assert game.run(player.go((900.0, 0.0, 0.0)), 5.0).reason == "menu" and not game.held
    game.mock.ui_state["menus"] = []
    assert game.run(player.go((99000.0, 0.0, 0.0), timeout=3.0), 5.0).reason == "timeout"
    assert not game.held
    game.place(NPC, 0.0, 0.0, world=2)
    assert game.run(player.go(NPC), 5.0).reason == "no door"


def test_goes_through_the_door_to_another_place(game) -> None:
    game.place(DOOR, 600.0, 0.0, leads_to=FAR_DOOR)
    game.place(FAR_DOOR, 0.0, 0.0, world=2)
    game.place(NPC, 0.0, 500.0, world=2)
    game.mock.nearby_refs = [{"form_id": DOOR, "distance": 600.0, "base_form_type": 29}]

    def door() -> None:
        opened = ("activate_ref", (DOOR, 0x14, False)) in game.mock.mutations
        if opened and game.mock.ref_details[0x14]["worldspace_form_id"] == 1:
            game.place(0x14, 0.0, 0.0, world=2)
            game.mock.player["pos"] = game.mock.ref_details[0x14]["pos"]

    assert game.run(player.go(NPC), 30.0, door)
    assert game.mock.ref_details[0x14]["worldspace_form_id"] == 2


def test_message_box(game) -> None:
    assert not player.answer()
    game.mock.ui_state |= {"message": "Sure?", "buttons": ["Yes", "No, never"]}
    assert player.answer("never") and not player.answer("maybe") and not player.answer(2)
    assert (
        "player_menu_call",
        ("MessageBoxMenu", "buttonPress", [0.0, 1.0]),
    ) in game.mock.mutations


def test_other_mods_windows(game) -> None:
    ui = game.mock.ui_state
    ui.update(paused=True, menus=["HUD Menu", "SomeModMenu", "Cursor Menu"])
    assert game.run(player.go((900.0, 0.0, 0.0)), 5.0).reason == "menu"

    def close() -> None:
        if ("player_show_menu", ("SomeModMenu", False)) in game.mock.mutations:
            ui.update(paused=False, menus=["HUD Menu"])

    assert game.run(player.close_menus(), 5.0, close)


def test_keys_and_aim(game) -> None:
    assert player.key_of("jump") == 57 and player.key_of(30) == 30
    assert game.run(player.jump(), 1.0) and game.taps == [57]
    game.mock.player["is_weapon_drawn"] = True
    game.place(NPC, 500.0, 0.0)
    assert game.run(player.shoot(NPC), 5.0) and not game.held
    assert game.yaw == pytest.approx(math.pi / 2)
    assert player.look(0.5) and game.yaw == 0.5
    assert game.run(player.look_at(Vec3(0.0, -100.0, 0.0)), 2.0)
    assert abs(game.yaw) == pytest.approx(math.pi)


def test_talk(game) -> None:
    ui = game.mock.ui_state
    game.place(NPC, 50.0, 0.0)
    topics = [
        {"text": t, "topic_id": 1, "info_id": 2, "never_said": True} for t in ("Rooms?", "Bye")
    ]

    def npc() -> None:
        done = game.mock.mutations
        if ("activate_ref", (NPC, 0x14, False)) in done and "talked" not in ui:
            ui.update(talked=1, menus=["Dialogue Menu"], topics=topics, talking_to=NPC)
        ui["subtitles"] = (
            [(NPC, "Ten gold.")]
            if ("player_menu_call", ("Dialogue Menu", "TopicClicked", [0.0, 0.0])) in done
            else []
        )
        if CLOCK[0] > 8.0:
            ui["subtitles"] = []
        if any(op == "player_menu_invoke" for op, _ in done):
            ui["menus"] = []

    async def scene() -> tuple:
        talk = await player.talk_to(NPC)
        assert talk is not None
        async with talk:
            names = [t.text for t in talk.topics]
            heard = await talk.say("room")
            assert await talk.say("dragons") is None
        return names, heard, talk.is_open

    assert game.run(scene(), 30.0, npc) == (["Rooms?", "Bye"], ["Ten gold."], False)


def test_take_and_sell(game) -> None:
    def line(index: int, form: int, name: str, owner: int) -> dict:
        return {
            "index": index,
            "form_id": form,
            "name": name,
            "count": 3,
            "is_equipped": False,
            "owner_id": owner,
        }

    items = [line(0, 0xF, "Gold", 0x14), line(1, 0xF, "Gold", CHEST), line(2, 7, "Ale", CHEST)]
    game.mock.menu_items = {"ContainerMenu": items, "BarterMenu": items}
    assert game.run(player.take("gold", 9), 3.0) and not game.run(player.take("sword"), 3.0)
    done = game.mock.mutations
    assert ("player_menu_select", ("ContainerMenu", 1)) in done
    assert ("player_menu_call", ("ContainerMenu", "ItemTransfer", [0.0, 3.0, True])) in done
    assert not game.run(player.sell(0xF), 3.0)  # no price in the window
    game.mock.menu_values["_root.Menu_mc.itemCard.itemInfo.value"] = 4.0
    assert game.run(player.sell(0xF, 2), 3.0)
    assert ("player_menu_call", ("BarterMenu", "ItemSelect", [0.0, 2.0, 4.0, False])) in done


def test_items_in_the_window_of_elerium(game) -> None:
    game.mock.ui_state.update(paused=True, menus=["HUD Menu", "EleriumInventoryMenu"])
    assert player.get_menu_items("ContainerMenu") is None  # a version without the bridge
    asked: list[tuple[str, dict]] = []
    state = {"mode": "container", "container_id": CHEST}

    def items(args: dict) -> dict:
        ale = {"form_id": 7, "sig": 5, "name": "Ale", "count": 3, "worn": False}
        first = args["offset"] == 0
        page = [ale] if args["side"] == "other" and not first else []
        return {"items": page, "next_offset": 1 if args["side"] == "other" and first else None}

    answers = {
        "state": lambda _: state,
        "items": items,
        "take": lambda args: {"moved": args["count"]},
        "buy": lambda _: {"moved": 0},
    }

    def command(name: str):
        def run(raw: str) -> tuple[bool, str]:
            args = json.loads(raw)
            asked.append((name, args))
            return True, json.dumps(answers[name](args))

        return run

    for name in answers:
        game.mock.native_command_handlers["EleriumUI", name] = command(name)
    assert [(i.name, i.owner_id) for i in player.get_menu_items("ContainerMenu")] == [
        ("Ale", CHEST)
    ]
    assert player.get_menu_items("BarterMenu") is None
    assert game.run(player.take("ale", 9), 3.0) and not game.run(player.take("mead"), 3.0)
    assert ("take", {"form_id": 7, "sig": 5, "count": 3}) in asked
    state["mode"] = "barter"
    assert not game.run(player.buy("ale"), 3.0)  # refused: nothing has moved


def test_look_around_tells_the_sides(game, monkeypatch) -> None:
    def ref(form_id: int, kind: int, x: float, y: float, name: str) -> SimpleNamespace:
        return SimpleNamespace(
            form_id=form_id,
            name=name,
            base_form_type=kind,
            pos=Vec3(x, y, 0.0),
            distance=math.hypot(x, y),
            is_actor=kind == 43,
            is_disabled=False,
            is_locked=kind == 29,
        )

    people = [ref(NPC, 43, 0.0, 300.0, "Hulda")]
    things = [
        ref(2, 29, 200.0, 0.0, "Door"),
        ref(3, 40, -90.0, 0.0, ""),
        ref(4, 30, 0.0, -80.0, "Ale"),
    ]
    monkeypatch.setattr(
        player,
        "get_references_in_range",
        lambda *_a, actors_only=False, **_k: people if actors_only else things,
    )
    here = SimpleNamespace(cell_name="Inn", location_name="", worldspace_name="", game_hour=2.5)
    me = SimpleNamespace(pos=Vec3(0.0, 0.0, 0.0), angle=Vec3(0.0, 0.0, 0.0))
    calm = SimpleNamespace(is_dead=False, is_in_combat=False, sit_sleep_state=0)
    monkeypatch.setattr(player, "get_world", lambda: here)
    monkeypatch.setattr(player, "get_actor", lambda i: me if i == 0x14 else calm)
    around = player.look_around()
    assert [(s.name, s.kind, s.side) for s in around.seen] == [
        ("Ale", "item", "behind"),
        ("Door", "door", "right"),
        ("Hulda", "person", "ahead"),
    ]
    assert around.of("door")[0].note == "locked" and "door Door 0x2: 200 right, locked" in str(
        around
    )


def test_fight_ends_with_the_foe(game, monkeypatch) -> None:
    blows = []

    async def attack(target, *, power=False, times=1) -> bool:
        blows.append(power)
        return True

    foe = SimpleNamespace(is_dead=False, pos=Vec3(50.0, 0.0, 0.0))
    real = player.get_actor
    monkeypatch.setattr(player, "attack", attack)
    monkeypatch.setattr(
        player,
        "get_actor",
        lambda i: (SimpleNamespace(is_dead=len(blows) >= 5, pos=foe.pos) if i == NPC else real(i)),
    )
    assert game.run(player.fight(NPC), 5.0) is True
    assert blows == [False, False, False, True, False]
