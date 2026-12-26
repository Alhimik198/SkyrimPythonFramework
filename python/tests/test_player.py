"""spf.player on a small imitation of the game: held keys move the player where it looks."""

from __future__ import annotations

import json
import math
from types import SimpleNamespace

import pytest

import spf
from spf import _player_body, _player_fight, _player_sight, _player_walk, player
from spf.events import bus
from spf.timers import scheduler
from spf.types import EventContext, Vec3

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
        mock.npc_travel = self.travel
        self.leads = False  # whether the AI takes the player anywhere
        self.led: tuple[float, float] | None = None

    def place(self, ref: int, x: float, y: float, world: int = 1, leads_to: int = 0) -> None:
        self.mock.ref_details[ref] = {
            "valid": True,
            "form_id": ref,
            "pos": {"x": x, "y": y, "z": 0.0},
            "worldspace_form_id": world,
            "leads_to_form_id": leads_to,
        }

    def look(self, yaw: float, pitch: float, glide: float) -> bool:
        self.yaw = yaw
        self.mock.player["angle"] = {"x": 0.0, "y": 0.0, "z": yaw}
        return True

    def travel(self, actor, ref, point, radius, speed, stay, combat, timeout, owner) -> bool:
        if not self.leads:
            return False
        at = self.mock.ref_details[ref]["pos"] if ref else dict(zip("xyz", point, strict=True))
        self.led = (at["x"], at["y"])
        return True

    def step(self, seconds: float) -> None:
        if self.led and not self.wall:
            at = self.mock.player["pos"]
            far = math.dist((at["x"], at["y"]), self.led)
            part = min(1.0, 400.0 * seconds / far) if far else 0.0
            at["x"] += (self.led[0] - at["x"]) * part
            at["y"] += (self.led[1] - at["y"]) * part
            self.mock.ref_details[0x14]["pos"] = at
        fresh: set[int] = set()
        for name, args in self.mock.mutations[self.read :]:
            if name != "player_hold_key":
                continue
            key, down = args
            if down:
                self.held.add(key)
                fresh.add(key)
            else:
                self.held.discard(key)
                if key in fresh:  # let go before the game looked: a tap
                    self.taps.append(key)
        self.read = len(self.mock.mutations)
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


def happen(name: str, **payload) -> None:
    bus.dispatch(EventContext(name, "test", 0, 1, payload))


def act(name: str) -> None:
    happen("actor_action", actor_id=0x14, action_name=name)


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


def test_the_ai_leads_and_the_keys_help_out(game) -> None:
    game.leads = True
    game.place(NPC, 1500.0, 0.0)

    def flee() -> None:
        game.mock.ref_details[NPC]["pos"]["y"] += 8.0

    assert game.run(player.go(NPC), 30.0, flee) and game.led
    assert not any(name == "player_hold_key" for name, _ in game.mock.mutations)
    assert game.mock.mutations[-1][0] == "npc_release"

    game.led = None
    assert game.run(player.go((0.0, 0.0, 0.0), keys=True), 30.0) and game.led is None

    # The AI stands at an obstacle: the keys walk the rest.
    game.travel = game.mock.npc_travel = lambda *_: True
    assert game.run(player.go((1500.0, 0.0, 0.0)), 30.0) and not game.held

    walk = player.go((9000.0, 0.0, 0.0))
    came = game.run(walk, 5.0, lambda: happen("npc_travel_end", actor_id=0x14, result="player"))
    assert came.reason == "player"


def test_knows_its_place_on_the_way() -> None:
    path = [Vec3(0.0, 0.0, 0.0), Vec3(300.0, 0.0, 0.0), Vec3(300.0, 900.0, 0.0)]
    step, place, off = _player_walk._on_way(Vec3(100.0, 20.0, 0.0), path, 0)
    assert (step, place.x, off) == (1, 100.0, 20.0)
    # The bend was cut by a wide margin: it is behind all the same.
    step, place, off = _player_walk._on_way(Vec3(120.0, 300.0, 0.0), path, 1)
    assert (step, place.y) == (1, 0.0) or (step, place.y, off) == (2, 300.0, 180.0)
    assert _player_walk._length(place, path, step) == 600.0


def test_runs_fast_through_bends_without_turning_back(game) -> None:
    way = [Vec3(i * 350.0, 260.0 * (i % 2), 0.0) for i in range(13)]
    walked = [0.0]
    last = dict(game.mock.player["pos"])

    def each() -> None:
        at = game.mock.player["pos"]
        walked[0] += math.hypot(at["x"] - last["x"], at["y"] - last["y"])
        last.update(at)

    original = _player_walk.find_path
    try:
        _player_walk.find_path = lambda _who, _to: SimpleNamespace(points=way, reachable=True)
        assert game.run(player.go((4200.0, 0.0, 0.0)), 30.0, each)
    finally:
        _player_walk.find_path = original
    assert walked[0] < 5400.0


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
    assert game.run(player.shoot(NPC), 5.0) is False and not game.held  # no arrow left the bow

    def loose() -> None:
        if game.mock.mutations[-1:] == [("player_hold_key", (256, False))]:
            act("bow_release")

    assert game.run(player.shoot(NPC), 5.0, loose) is True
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
        _player_sight,
        "get_references_in_range",
        lambda *_a, actors_only=False, **_k: people if actors_only else things,
    )
    here = SimpleNamespace(cell_name="Inn", location_name="", worldspace_name="", game_hour=2.5)
    me = SimpleNamespace(pos=Vec3(0.0, 0.0, 0.0), angle=Vec3(0.0, 0.0, 0.0))
    calm = SimpleNamespace(is_dead=False, is_in_combat=False, sit_sleep_state=0)
    monkeypatch.setattr(_player_sight, "get_world", lambda: here)
    monkeypatch.setattr(_player_sight, "get_actor", lambda i: me if i == 0x14 else calm)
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
    real = _player_fight.get_actor
    monkeypatch.setattr(_player_fight, "attack", attack)
    monkeypatch.setattr(
        _player_fight,
        "get_actor",
        lambda i: (SimpleNamespace(is_dead=len(blows) >= 5, pos=foe.pos) if i == NPC else real(i)),
    )
    assert game.run(player.fight(NPC), 5.0) is True
    assert blows == [False, False, False, True, False]


def test_attack_tells_whether_it_swung(game) -> None:
    game.mock.player["is_weapon_drawn"] = True
    assert game.run(player.attack(times=2), 5.0) is False
    seen = [len(game.mock.mutations)]

    def swing() -> None:
        new = game.mock.mutations[seen[0] :]
        seen[0] = len(game.mock.mutations)
        if ("player_hold_key", (256, True)) in new:
            act("weapon_swing")

    assert game.run(player.attack(times=2), 5.0, swing) is True
    assert bus.subscriber_count("actor_action") == 0


def test_goes_through_several_doors(game) -> None:
    game.place(1, 200.0, 0.0, world=1, leads_to=2)
    game.place(2, 0.0, 0.0, world=5, leads_to=1)
    game.place(3, 200.0, 0.0, world=5, leads_to=4)
    game.place(4, 0.0, 0.0, world=7, leads_to=3)
    game.place(NPC, 300.0, 0.0, world=7)
    assert _player_walk._route(NPC) == [1, 3]
    used = []

    def load() -> None:
        for name, args in game.mock.mutations:
            if name == "activate_ref" and args[0] in (1, 3) and args[0] not in used:
                used.append(args[0])
                game.mock.player["pos"] = {"x": 0.0, "y": 0.0, "z": 0.0}
                game.place(0x14, 0.0, 0.0, world={1: 5, 3: 7}[args[0]])

    came = game.run(player.go(NPC), 30.0, load)
    assert came and used == [1, 3]
    game.mock.ref_details[3]["is_locked"] = True
    game.place(0x14, 0.0, 0.0)
    assert game.run(player.go(NPC), 5.0).reason == "no door"


def test_finds_by_name(monkeypatch) -> None:
    def ref(form_id: int, name: str, distance: float) -> SimpleNamespace:
        return SimpleNamespace(form_id=form_id, name=name, distance=distance)

    people = [ref(0x14, "Hulda", 0.0), ref(1, "Hulda's guest", 10.0), ref(2, "Hulda", 90.0)]
    things = [ref(3, "Ale", 5.0)]
    monkeypatch.setattr(
        _player_sight,
        "get_references_in_range",
        lambda *_a, actors_only=False, **_k: people if actors_only else things,
    )
    assert [player.find(n) for n in ("hulda", "guest", "ale", "dragon")] == [2, 1, 3, 0]


def test_watch_remembers(game) -> None:
    game.mock.ref_details[NPC] = {"valid": True, "form_id": NPC, "name": "Hulda"}

    async def scene() -> list[str]:
        with player.watch() as news:
            await spf.sleep(0.5, pause_in_menus=False)
            game.mock.ui_state["subtitles"] = [(NPC, "Welcome.")]
            await spf.sleep(1.0, pause_in_menus=False)
            for _ in range(2):
                happen("actor_hit", cause_id=NPC, target_id=0x14)
            happen("actor_hit", cause_id=NPC, target_id=0x99)
            happen("combat_state", actor_id=NPC, target_id=0x14, state="combat")
            happen("actor_death", actor_id=NPC, killer_id=0x14, dead=True)
            found = [n.text for n in news.read()]
            assert news.read() == []
            return found

    assert game.run(scene(), 5.0) == [
        "Hulda: Welcome.",
        "Hulda hit you",
        "Hulda fights you",
        "Hulda died, by you",
    ]
    assert bus.subscriber_count("actor_hit") == 0


def test_about_me_reads_well(game, monkeypatch) -> None:
    here = SimpleNamespace(cell_name="Inn", location_name="", worldspace_name="", game_hour=2.5)
    more = SimpleNamespace(
        is_on_mount=False,
        is_over_encumbered=True,
        is_trespassing=False,
        equipped_right_form_id=0x12EB7,
        equipped_left_form_id=0,
    )
    monkeypatch.setattr(_player_sight, "get_world", lambda: here)
    monkeypatch.setattr(_player_sight, "get_actor_extended", lambda _i: more)
    monkeypatch.setattr(_player_sight, "_form_name", lambda i: "Iron Sword" if i else "")
    text = str(player.about_me())
    assert text.startswith("Inn, 02:30; health 100%") and text.endswith("overloaded")
    assert "right Iron Sword, left empty" in text


def test_does_not_shoot_through_people(game, monkeypatch) -> None:
    game.mock.player["is_weapon_drawn"] = True
    game.place(NPC, 500.0, 0.0)
    guard = SimpleNamespace(form_id=0x77, is_dead=False, pos=Vec3(250.0, 20.0, 0.0))
    monkeypatch.setattr(_player_fight, "get_references_in_range", lambda *_a, **_k: [guard])
    assert _player_fight._in_the_way(NPC) == 0x77
    game.taps.clear()
    assert game.run(player.shoot(NPC), 8.0) is False
    assert game.taps == [player.key_of("draw")] and not game.held
    guard.pos = Vec3(250.0, 200.0, 0.0)
    assert _player_fight._in_the_way(NPC) == 0


def test_looks_further_along_the_way() -> None:
    line = [Vec3(0.0, 0.0, 0.0), Vec3(100.0, 0.0, 0.0), Vec3(100.0, 200.0, 0.0)]
    assert _player_walk._further(line[0], line, 1, 150.0) == Vec3(100.0, 50.0, 0.0)
    assert _player_walk._further(line[0], line, 1, 999.0) == line[-1]


def test_shakes_off_those_who_chase(game) -> None:
    game.leads = True
    game.place(NPC, 3000.0, 0.0)
    mock = game.mock
    mock.nearby = [
        {"form_id": n, "is_actor": True, "is_dead": n == 0x73, "name": "W"}
        for n in (0x71, 0x72, 0x73)
    ]
    for n in (0x71, 0x72, 0x73):
        mock.actors[n] = {"form_id": n, "name": "W", "is_in_combat": n != 0x72}
    mock.get_references_in_range = lambda *_a, **_k: mock.nearby
    walk = game.run(player.go(NPC, shake_off=True), 30.0)
    assert walk
    calmed = {args[0] for name, args in mock.mutations if name == "npc_block_combat"}
    assert calmed == {0x71}
    mock.mutations.clear()
    game.place(NPC, 0.0, 0.0)
    assert game.run(player.go(NPC), 30.0)
    assert not any(name == "npc_block_combat" for name, _ in mock.mutations)


def test_gathers_what_the_guides_name() -> None:
    assert all(hasattr(player, name) for name in player.__all__)
    assert player.KEYS["jump"] == "Jump"


def _hit(ref: int, distance: float = 50.0) -> dict:
    return {"hit": True, "distance": distance, "ref_id": ref, "layer": 1}


def test_opens_a_shut_door_but_not_an_open_one(game, monkeypatch) -> None:
    state = [3]

    async def is_shut(_door: int) -> bool:
        return state[0] == 3

    monkeypatch.setattr(_player_body, "_is_shut", is_shut)
    monkeypatch.setattr(_player_body, "_is_door_to_open", lambda ref: ref == DOOR)
    game.mock.ray_hit = _hit(DOOR)
    assert game.run(_player_body._open_ahead(0.0), 5.0)
    assert ("activate_ref", (DOOR, 0x14, False)) in game.mock.mutations
    state[0] = 1
    assert not game.run(_player_body._open_ahead(0.0), 5.0)


def test_lets_people_pass(game) -> None:
    game.place(NPC, 50.0, 0.0)
    game.mock.actors[NPC] = {"form_id": NPC, "name": "N"}
    game.mock.ray_hit = _hit(NPC)

    def leaves() -> None:
        if CLOCK[0] > 0.6:
            game.mock.ray_hit = {}

    assert game.run(_player_body._get_past(0.0, 1), 5.0, leaves) == "waited"
    game.mock.ray_hit = _hit(0x900)
    assert game.run(_player_body._get_past(0.0, 2), 5.0) == "aside" and not game.held


def test_blocked_does_not_count_the_target(game) -> None:
    game.place(NPC, 500.0, 0.0)
    assert player.blocked(NPC) is None
    game.mock.ray_hit = _hit(NPC)
    assert player.blocked(NPC) is None
    game.mock.ray_hit = _hit(0x900)
    met = player.blocked(NPC)
    assert met is not None and met.ref_id == 0x900


def test_meets_stairs_from_their_foot() -> None:
    way = [Vec3(0.0, 0.0, 0.0), Vec3(300.0, 0.0, 0.0), Vec3(600.0, 0.0, 200.0)]
    beside = Vec3(420.0, 60.0, 5.0)
    assert _player_walk._foot(beside, Vec3(420.0, 0.0, 80.0), way, 2) == way[1]
    assert _player_walk._climbs(way[1], way[2]) and not _player_walk._climbs(way[0], way[1])
