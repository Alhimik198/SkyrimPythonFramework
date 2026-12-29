"""`spf.catalog` and the building actions, in a small room made of boxes."""

from __future__ import annotations

import asyncio
import json
import math
from dataclasses import replace

import pytest

import spf
from spf import _agent_tools, _build_spots, _build_work, catalog
from spf._build_spots import Pose, gap_between, stand
from spf.observe import RayHit
from spf.types import Vec3

_agent_build = _agent_tools._build
MUG, BARREL, TABLE, STOOL, CANDLE = 0xA1, 0xA2, 0xA3, 0xA4, 0xA5
TABLE_REF, CHAIR, PICTURE, LOG = 0x900, 0xA9, 0xAC, 0xAD


def row(form, kind, name, editor_id, box, model="", **more) -> tuple:
    flags = more.get("scripted", False), more.get("marker", False), more.get("carried", False)
    return (form, kind, name, editor_id, "Skyrim.esm", model or f"{editor_id}.nif", *flags, box)


ROWS = [
    row(MUG, 34, "", "MugStatic01", (-4, -4, 0, 4, 4, 10)),
    row(BARREL, 28, "Barrel", "BarrelEmpty01", (-20, -20, 0, 20, 20, 60)),
    row(TABLE, 34, "", "CommonTable01", (-60, -30, 0, 60, 30, 50)),
    row(STOOL, 40, "Stool", "CommonStool01", (-14, -14, 0, 14, 14, 30)),
    row(CANDLE, 31, "Candle", "CandleHorn01", (-3, -3, 0, 3, 3, 12), carried=True),
    row(0xA6, 32, "Mug", "MugItem01", (-4, -4, 0, 4, 4, 10), "MugItem.nif"),
    row(0xA7, 34, "", "MugMarker", (-4, -4, 0, 4, 4, 10)),
    row(CHAIR, 40, "Chair", "CommonChair02F", (-15, -15, 0, 15, 15, 60)),
    row(PICTURE, 34, "", "Painting01", (-30, -2, -20, 30, 0, 20)),
    row(LOG, 34, "", "LogPlain01", (-8, -35, 0, 8, 35, 14)),
    row(0xAA, 34, "", "RP_MugoPine01", (-15, -15, 0, 15, 15, 60)),
    row(0xAB, 34, "", "CandleStatic02", (-3, -3, 0, 3, 3, 12)),
    row(0xA8, 24, "Mug", "MugOfDoom", (-4, -4, 0, 4, 4, 10), scripted=True),
]


class Room:
    """Boxes and rays; the floor is at 0, the walls at 300 on all sides."""

    def __init__(self) -> None:
        self.boxes = [
            (0, (-400, -400, -10), (400, 400, 0)),
            (0, (-400, 300, 0), (400, 320, 200)),
            (0, (-400, -320, 0), (400, -300, 200)),
            (0, (300, -400, 0), (320, 400, 200)),
            (0, (-320, -400, 0), (-300, 400, 200)),
            (TABLE_REF, (-60, 70, 0), (60, 130, 50)),
        ]

    def cast(self, rays, what="sight"):
        return [self._one(a, b) for a, b in rays]

    def _one(self, a: Vec3, b: Vec3) -> RayHit:
        start, way = (a.x, a.y, a.z), (b.x - a.x, b.y - a.y, b.z - a.z)
        length = math.hypot(*way)
        best = (1.0, None, 0)
        for ref, low, high in self.boxes:
            enter, leave, side = 0.0, 1.0, None
            for i in range(3):
                if abs(way[i]) < 1e-9:
                    if not low[i] < start[i] < high[i]:
                        break
                    continue
                t = sorted(((low[i] - start[i]) / way[i], (high[i] - start[i]) / way[i]))
                if t[0] > enter:
                    enter, side = t[0], i
                leave = min(leave, t[1])
            else:
                if side is not None and enter < leave and enter < best[0]:
                    best = (enter, side, ref)
        t, side, ref = best
        normal = [0.0, 0.0, 0.0]
        if side is not None:
            normal[side] = -math.copysign(1.0, way[side])
        at = Vec3(*(s + w * t for s, w in zip(start, way, strict=True)))
        return RayHit(side is not None, at, Vec3(*normal), t * length, ref, 1)


class FakeKrypton:
    """The commands that are used, and what the player already has."""

    def __init__(self) -> None:
        self.objects: dict[str, dict] = {"p1": {"id": "p1", "form_id": 5, "set": "Mine"}}
        self.projects = ["Mine"]
        self.rules: dict[str, dict] = {}
        self.target = ""
        self.said: list[tuple[str, dict]] = []
        self.panel, self.selected, self.next = False, 0, 0
        self.version = "1.16.3"
        self.details: dict[int, dict] = {}  # of the backend
        self.loaded = False  # the plugin of an exported mod
        self.hidden: list[int] = []
        self.players: set[int] = set()  # what the player has changed
        self.edits_saved = False
        self.in_use = "Mine"

    def __call__(self, plugin, command, args_json):
        args = json.loads(args_json)
        self.said.append((command, args))
        try:
            return True, json.dumps(getattr(self, command)(args))
        except ValueError as exc:
            return False, json.dumps({"code": str(exc).split(":")[0], "error": str(exc)})

    def state(self, args):
        return {"panel": self.panel, "version": self.version}

    def panel_(self, args):
        self.panel = args["open"]
        return {}

    def __getattribute__(self, name):
        if name == "panel" and object.__getattribute__(self, "said"):
            said = object.__getattribute__(self, "said")[-1][0]
            if said == "panel":
                return object.__getattribute__(self, "panel_")
        return object.__getattribute__(self, name)

    def build(self, args):
        do = args["do"]
        if do == "place":
            self.next += 1
            made = {"id": f"b{self.next}", "form_id": 0x1000 + self.next, "set": None, **args}
            self.objects[made["id"]] = made
            self.details[made["form_id"]] = {
                **self.details[TABLE_REF], "form_id": made["form_id"], "is_3d_loaded": True,
                "pos": {k: args[k] for k in "xyz"},
            }  # fmt: skip
            return made
        if do == "list":
            return {"next_offset": None, "objects": list(self.objects.values())}
        if do == "remove":
            if self.objects[args["id"]]["set"] == "Mine":
                raise ValueError("not_ours: no")
            del self.objects[args["id"]]
        if do == "sets":
            return {"sets": [{"name": name} for name in self.projects]}
        if do in ("new_set", "use_set"):
            self.target = args["name"]
        if do == "save":
            self.edits_saved = bool(args.get("world_edits"))
            self.projects = list(dict.fromkeys([*self.projects, self.target]))
            return {"ok": True, "problem": None, "warnings": []}
        return {}

    def edit(self, args):
        form = args["form_id"]
        if form in self.players:
            raise ValueError("players: the player has moved it")
        if args["do"] == "delete":
            assert self.panel
            self.hidden.append(form)
        else:
            self.hidden.remove(form)
        return {}

    def project(self, args):
        if args.get("do") == "delete":
            if self.loaded:
                raise ValueError("not_saved: The game has the plugin of this set loaded.")
            self.projects.remove(args["name"])
        return {"projects": [{"name": n, "in_use": n == self.in_use} for n in self.projects]}

    def export(self, args):
        target = "taken" if args["mod"] == "Taken" else "new"
        return {"problem": None, "target": target, "plugin": "X.esp", "note": "Refresh MO2."}

    def rule(self, args):
        key = args.get("key") or next(
            f"placed:{o['id']}" for o in self.objects.values() if o["form_id"] == args["form_id"]
        )
        if args["kind"] != "light":
            key = f"{args['kind']} {key}"
        if args["do"] == "preview":
            self.shown = args["params"]["items"]
        if args["do"] == "save":
            self.rules[key] = self.shown
        if args["do"] == "remove" and self.rules.pop(key, None) is None:
            raise ValueError("not_ours: none")
        return {}


@pytest.fixture
def game(isolated_spf_runtime, monkeypatch):
    mock = isolated_spf_runtime
    mock.session["in_game"] = True
    zero = {"x": 0.0, "y": 0.0, "z": 0.0}
    mock.player = {"form_id": 0x14, "name": "P", "health": 1.0, "max_health": 1.0, "pos": zero}
    mock.player |= {"angle": zero, "cell_name": "Inn"}
    mock.placeable = ROWS
    mock.ref_details[TABLE_REF] = {
        "form_id": TABLE_REF, "base_form_id": TABLE, "pos": {"x": 0.0, "y": 100.0, "z": 0.0},
        "angle": zero, "scale": 1.0,
    }  # fmt: skip
    catalog._Index.objects, catalog._Index.measured = {}, set()
    room = Room()
    monkeypatch.setattr(_build_spots, "_cast", room.cast)
    monkeypatch.setattr(_agent_build.spf, "cast_ray", lambda a, b, w="": room.cast([(a, b)])[0])
    krypton = FakeKrypton()
    krypton.details = mock.ref_details
    mock.invoke_native_plugin_command = krypton
    commands = [{"name": name} for name in ("build", "project", "export")]
    mock.list_native_plugins = lambda: [{"id": "Krypton", "commands": commands}]

    async def nothing(*_, **__):
        return True

    monkeypatch.setattr(_agent_build, "sleep", nothing)
    monkeypatch.setattr(_build_work, "sleep", nothing)
    monkeypatch.setattr(_agent_build, "_before", nothing)
    mock.room, mock.krypton = room, krypton
    yield mock
    catalog._Index.objects, catalog._Index.measured = {}, set()


def ask(tool: str, **args):
    return asyncio.run(_agent_tools.ACTIONS[f"spf_build_{tool}"](None, args))  # type: ignore[arg-type]


def placed(work: _build_work.Work | None = None) -> list[Pose]:
    return [_agent_build._pose(t) for t in (work or _build_work.Work()).things.values()]


def test_find_objects(game) -> None:
    found = [one.form_id for one in spf.find_objects("mug, кружка")]
    assert found == [MUG, 0xA6]  # what stays in place first; no marker, nothing with a script
    assert 0xAB in [one.form_id for one in spf.find_objects("свечи")]  # nameless, in English
    assert spf.find_objects("barrel", max_size=30) == []
    assert spf.find_objects("") == []
    candle = spf.get_object(CANDLE)
    assert candle is not None and candle.falls and "shines" in str(candle)
    assert "9x9x17 cm" in ask("find", what="candle").text
    assert not ask("find", what="mug", kind="nonsense").ok


def test_stand_puts_the_bottom_where_it_is_asked(game) -> None:
    odd = catalog.PlaceableObject(
        1, "static", "", "", "", "", False, False, False, Vec3(0, 0, -5), Vec3(20, 10, 5)
    )
    pose = stand(odd, Vec3(100, 50, 7), 1.0, 2.0)
    foot = pose.foot
    assert [round(v, 3) for v in (foot.x, foot.y, foot.z)] == [100, 50, 7]
    assert pose.pos.z == 17
    barrel = spf.get_object(BARREL)
    assert barrel is not None
    one, two = stand(barrel, Vec3(0, 0, 0), 0.0), stand(barrel, Vec3(50, 0, 0), 0.0)
    assert gap_between(one, two) == pytest.approx(10)


def test_on_a_table(game) -> None:
    reply = ask("place", items=[{"form_id": hex(MUG), "count": 3, "on": hex(TABLE_REF)}])
    assert reply.ok and "Step 1" in reply.text, reply.text
    cups = placed()
    assert len(cups) == 3
    for n, cup in enumerate(cups):
        assert abs(cup.foot.z - 50) < 0.01
        assert abs(cup.foot.x) < 57 and abs(cup.foot.y - 100) < 27
        assert all(gap_between(cup, other) >= 2.9 for other in cups[n + 1 :])


def test_on_a_table_that_is_full(game) -> None:
    game.room.boxes.append((0x901, (-60, 70, 50), (60, 130, 60)))
    reply = ask("place", items=[{"form_id": MUG, "on": hex(TABLE_REF)}])
    assert not reply.ok and "Nothing was placed" in reply.text
    assert not placed() and not any(a.get("do") == "place" for _, a in game.krypton.said)


def test_where_the_player_looks(game, monkeypatch) -> None:
    top = RayHit(True, Vec3(20.0, 90.0, 50.0), Vec3(0.0, 0.0, 1.0), 100.0, TABLE_REF, 1)
    monkeypatch.setattr(_agent_build, "_seen", lambda: top)
    reply = ask("place", items=[{"form_id": MUG, "look": True}])
    assert reply.ok, reply.text
    (cup,) = placed()
    assert abs(cup.foot.z - 50) < 0.01 and abs(cup.foot.x - 20) < 12


def test_a_row_at_the_wall(game) -> None:
    reply = ask("place", items=[{"form_id": BARREL, "count": 3, "against": "-200, 0, 0"}])
    assert reply.ok, reply.text
    barrels = placed()
    assert [round(b.foot.x, 1) for b in barrels] == [-278.5] * 3  # 1.5 off the wall
    assert all(b.foot.z == 0 for b in barrels)
    ys = sorted(b.foot.y for b in barrels)
    assert [round(b - a) for a, b in zip(ys, ys[1:], strict=False)] == [43, 43]
    assert math.degrees(barrels[0].yaw) % 360 == pytest.approx(270)  # its back to the wall


def test_a_stool_near_a_table_looks_at_it(game) -> None:
    reply = ask("place", items=[{"form_id": STOOL, "near": hex(TABLE_REF), "face": "target"}])
    assert reply.ok, reply.text
    (stool,) = placed()
    table = _build_spots.pose_of(TABLE_REF)
    assert table is not None and 0 < gap_between(stool, table) < 20
    front = _build_spots._Frame(stool.foot, stool.yaw).at(-50, 0, 0)
    assert _build_spots.flat(front, table.foot) < _build_spots.flat(stool.foot, table.foot)


def test_the_front_of_things(game) -> None:
    box = (-15.0, -15.0, 0.0, 15.0, 15.0, 60.0)
    front = catalog._front_of
    chair = catalog.PlaceableObject(1, "furniture", "", "", "", "", False, False, False,
                                    Vec3(*box[:3]), Vec3(*box[3:]))  # fmt: skip
    assert front(chair, (0.0, 0.0), ((Vec3(0, 0, 30), 0.0),)) == 0.0  # as the sitter looks
    assert abs(front(chair, (0.0, 0.0), ((Vec3(0, -40, 0), 0.0),)) or 0) == pytest.approx(math.pi)
    assert front(chair, (0.0, -13.0), ()) == 0.0  # the backrest is behind
    assert front(chair, (0.0, 0.0), ()) is None
    game.measured[CHAIR] = box
    game.shapes[CHAIR] = ((0.0, -13.0), [[0.0, 0.0, 30.0, 0.0, 1.0]])
    items = [{"form_id": CHAIR, "near": hex(TABLE_REF), "face": "target"}]
    assert ask("place", items=items).ok
    (chair_now,) = placed()
    ahead = _build_spots._Frame(chair_now.foot, chair_now.yaw).at(50, 0, 0)
    table = Vec3(0, 100, 0)
    assert _build_spots.flat(ahead, table) < _build_spots.flat(chair_now.foot, table)


def test_a_table_and_what_is_on_it_in_one_call(game) -> None:
    items = [
        {"form_id": TABLE, "against": "-200, -100, 0"},
        {"form_id": CHAIR, "count": 2, "near": "#1", "face": "target"},
        {"form_id": MUG, "count": 4, "on": "#1", "by": "seats"},
    ]
    reply = ask("place", items=items)
    assert reply.ok, reply.text
    table, *_, a, b, c, d = placed()
    assert all(cup.foot.z == 50 for cup in (a, b, c, d))
    assert min(_build_spots.flat(a.foot, x.foot) for x in (b, c, d)) > 20
    assert gap_between(a, table) < 0
    assert "earlier line" in ask("place", items=[{"form_id": MUG, "on": "#1"}]).text


def test_things_of_earlier_calls_by_number_and_name(game) -> None:
    assert ask("place", items=[{"form_id": TABLE, "against": "-200, -100, 0"}]).ok
    (table,) = placed()
    made = next(o for o in game.krypton.objects.values() if o["id"] == "b1")
    game.ref_details[made["form_id"]] = {
        **game.ref_details[TABLE_REF], "form_id": made["form_id"],
        "pos": {"x": table.pos.x, "y": table.pos.y, "z": table.pos.z},
        "angle": {"x": 0.0, "y": 0.0, "z": table.yaw},
    }  # fmt: skip
    a, r = table.half if abs(math.sin(table.yaw)) < 0.5 else table.half[::-1]
    at = table.foot
    low, high = (at.x - r, at.y - a, 0), (at.x + r, at.y + a, 50)
    game.room.boxes.append((made["form_id"], low, high))
    for name in ("w1", "CommonTable01", 1):
        reply = ask("place", items=[{"form_id": MUG, "on": name}])
        assert reply.ok, reply.text
        assert gap_between(placed()[-1], table) < 0 and placed()[-1].foot.z == 50
    assert "no thing w9" in ask("place", items=[{"form_id": MUG, "on": "w9"}]).text


def test_things_far_away_are_not_forgotten(game) -> None:
    assert ask("place", items=[{"form_id": MUG, "on": hex(TABLE_REF)}]).ok
    (made,) = (o for o in game.krypton.objects.values() if o["id"] == "b1")
    game.ref_details[made["form_id"]] = {
        **game.ref_details[TABLE_REF], "form_id": made["form_id"], "is_3d_loaded": False,
    }  # fmt: skip
    reply = ask("change", do="move", ids=["1"], where={"at": "-100, -100, 0"})
    assert not reply.ok and "Go there first" in reply.text, reply.text
    game.krypton.version = "1.16.2"  # it would leave them there
    for tool, args in (("done", {"what": "drop"}), ("change", {"do": "undo"})):
        reply = ask(tool, **args)
        assert not reply.ok and "Go there first" in reply.text, reply.text
        assert len(_build_work.Work().things) == 1 and "b1" in game.krypton.objects
    game.krypton.version = "1.16.3"
    reply = ask("done", what="drop")
    assert reply.ok and "w1 will vanish when" in reply.text and "b1" not in game.krypton.objects


def test_a_picture_hangs_on_the_wall(game) -> None:
    items = [{"form_id": PICTURE, "count": 2, "wall": "-200, 0, 0", "height": 200}]
    reply = ask("place", items=items)
    assert reply.ok and "BUT" not in reply.text, reply.text
    one, two = placed()
    assert one.foot.z == two.foot.z == pytest.approx(140 - 20)
    assert one.foot.x == pytest.approx(-300 + 0.3 + 1) and gap_between(one, two) >= 7.9
    front = _build_spots._Frame(one.foot, one.yaw + _build_spots._back_of(one.thing)[0])
    assert front.at(50, 0, 0).x > -260  # into the room


def test_a_seat_stays_at_the_long_side_when_the_other_is_at_a_wall(game) -> None:
    table = _build_spots.pose_of(TABLE_REF)
    assert table is not None
    slots = _build_spots.seats_beside(table, 20, Vec3(200, 100, 0))  # the player is at the end
    ends = [abs(at.y - table.foot.y) < 40 for at, _ in slots]
    assert not ends[0] and ends == sorted(ends)
    assert slots[0][0].x == pytest.approx(table.foot.x)


def test_the_back_of_a_torch_is_at_its_origin(game) -> None:
    picture = spf.get_object(PICTURE)
    assert picture is not None
    torch = replace(picture, front=None, low=Vec3(-9, -9, -22), high=Vec3(9, 28, 40))
    assert _build_spots._back_of(torch) == (0.0, True)


def test_on_a_slope_outdoors(game) -> None:
    level = _build_spots._feel(_build_spots._Frame(Vec3(-150, 0, 0), 0.0), 60, 60, 5, 100, -50,
                               lambda hit: True)  # fmt: skip
    assert level is not None
    level.cells = {key: key[0] * 1.0 for key in level.cells}  # 1 up for 5 ahead
    barrel = spf.get_object(BARREL)
    assert barrel is not None
    pose = stand(barrel, Vec3(-150, 0, 0), 0.0)
    level.rough = True
    z = level.under(pose)
    assert z is not None and -4 < z < 0  # rather sunk than hanging


def test_a_finished_work_makes_room_for_another(game) -> None:
    items = [{"form_id": MUG, "on": hex(TABLE_REF)}]
    assert ask("place", items=items, project="Nook").ok and ask("done", what="keep").ok
    assert ask("place", items=items, project="Other").ok
    assert len(placed()) == 1 and _build_work.Work().project == "Other"
    assert ask("done", what="keep").ok
    assert "'Nook'" in ask("done", what="open", project="nook").text
    assert ask("done", what="drop", project="Nook").ok
    assert game.krypton.projects == ["Mine", "Other"]


def test_doors_and_passages_stay_free(game) -> None:
    barrel = spf.get_object(BARREL)
    assert barrel is not None
    around = _build_spots.Around(people=[Vec3(100, 0, 0)])
    assert _build_spots.troubles(stand(barrel, Vec3(110, 0, 0), 0), around)[0][0] == 100
    around = _build_spots.Around(doors=[("Door", stand(barrel, Vec3(0, -290, 0), 0))])
    words = [text for _, text in _build_spots.troubles(stand(barrel, Vec3(0, -200, 0), 0), around)]
    assert words == ["it blocks the door (Door)"]
    game.room.boxes += [(0, (-55, -300, 0), (-50, -20, 90)), (0, (50, -300, 0), (55, -20, 90))]
    corridor = _build_spots.troubles(stand(barrel, Vec3(0, -160, 0), 0), _build_spots.Around())
    assert corridor and "to pass by" in corridor[0][1]


def test_change_and_undo(game) -> None:
    ask("place", items=[{"form_id": MUG, "count": 2, "on": hex(TABLE_REF)}])
    start = {n: dict(t) for n, t in _build_work.Work().things.items()}
    assert "Step 2" in ask("change", do="move", ids=[1], by=[5, 0, 0]).text
    assert _build_work.Work().things["1"]["pos"][0] == pytest.approx(start["1"]["pos"][0] + 5)
    assert not ask("change", do="undo", step=1).ok  # step 2 has touched the same thing
    assert ask("change", do="replace", ids=["2"], form_id=hex(CANDLE)).ok
    assert _build_work.Work().things["2"]["name"] == "Candle"
    assert ask("change", do="undo").ok and ask("change", do="undo").ok
    now = _build_work.Work().things
    assert {n: t["pos"] for n, t in now.items()} == {n: t["pos"] for n, t in start.items()}
    assert ask("change", do="undo").ok and not _build_work.Work().things
    assert list(game.krypton.objects) == ["p1"]
    assert "nothing to undo" in ask("change", do="undo").text
    assert "no such things" in ask("change", do="remove", ids=[7]).text


def test_light_goes_with_its_thing(game) -> None:
    item = {"form_id": MUG, "on": hex(TABLE_REF), "light": {"color": [1, 0, 0]}}
    assert ask("place", items=[item]).ok
    assert list(game.krypton.rules) == ["placed:b1"] and not game.krypton.panel
    assert ask("change", do="turn", ids=[1], yaw=90).ok
    assert list(game.krypton.rules) == ["placed:b2"]
    assert ask("done", what="drop").ok
    assert not game.krypton.rules and list(game.krypton.objects) == ["p1"]


def test_sound_and_effects_go_with_their_thing(game) -> None:
    item = {"form_id": MUG, "on": hex(TABLE_REF), "light": {}, "sound": "campfire"}
    item["vfx"] = ["fire", {"vfx": "smoke", "scale": 2}]
    game.krypton.rules["sound 0x5~Mine.esp"] = []  # of the player
    assert ask("place", items=[item]).ok
    rules = game.krypton.rules
    assert rules["sound placed:b1"] == [{"soundSpec": "0x3F204~Skyrim.esm", "volume": 1.0}]
    fire, smoke = rules["vfx placed:b1"]
    assert fire["offset"][2] == 0 and smoke["offset"][2] == 10 and smoke["scale"] == 2
    assert "placed:b1" in rules and not game.krypton.panel
    assert ask("change", do="turn", ids=[1], yaw=90).ok
    assert {"placed:b2", "sound placed:b2", "vfx placed:b2"} < set(rules) and len(rules) == 4
    assert ask("change", do="remove", ids=[1]).ok and len(rules) == 1
    assert ask("change", do="undo").ok and len(rules) == 4  # they come back with it
    assert "effects added" in ask("done", what="mod").text
    assert ask("done", what="drop", project="SPF_Build").ok and list(rules) == [
        "sound 0x5~Mine.esp"
    ]
    for wrong in ({"sound": "nonsense"}, {"vfx": "nonsense"}, {"vfx": "..\\a.nif"}):
        reply = ask("place", items=[{"form_id": MUG, "on": hex(TABLE_REF), **wrong}])
        assert not reply.ok and "There are:" in reply.text and not placed()


def test_a_circle(game) -> None:
    items = [
        {"form_id": BARREL, "at": "-100, -100, 0", "sound": "campfire", "vfx": "fire"},
        {"form_id": LOG, "count": 4, "around": "#1", "radius": 100},
    ]
    reply = ask("place", items=items)
    assert reply.ok and "Step 1" in reply.text and "BUT" not in reply.text, reply.text
    fire, *logs = placed()
    assert len(logs) == 4 and len(game.krypton.rules) == 2
    for log in logs:
        assert abs(_build_spots.flat(log.foot, fire.foot) - 100) < 20
        long_way = log.yaw - _build_spots.heading(log.foot, fire.foot)
        assert abs(math.cos(long_way)) < 0.2  # its long side to the fire
    assert ask("change", do="undo").ok and not placed() and not game.krypton.rules
    game.measured[CHAIR] = (-15.0, -15.0, 0.0, 15.0, 15.0, 60.0)
    game.shapes[CHAIR] = ((0.0, -13.0), [[0.0, 0.0, 30.0, 0.0, 1.0]])
    items = [{"form_id": CHAIR, "count": 5, "around": "-100, -100, 0"}]
    assert ask("place", items=items).ok
    center = Vec3(-100, -100, 0)
    for chair in placed():
        ahead = _build_spots._Frame(chair.foot, chair.yaw).at(20, 0, 0)
        assert _build_spots.flat(ahead, center) < _build_spots.flat(chair.foot, center) - 15
    items = [{"form_id": LOG, "count": 12, "around": "-100, -100, 0", "radius": 50}]
    assert "at least" in ask("place", items=items).text


def test_a_cold_fire_is_told(game) -> None:
    old = catalog._Index.objects
    game.placeable = [*ROWS, row(0xAE, 34, "", "Campfire01Off", (-20, -20, 0, 20, 20, 20))]
    old.clear()
    item = {"form_id": 0xAE, "at": "-100, -100, 0"}
    assert "does not burn" in ask("place", items=[item], dry=True).text
    assert "does not burn" not in ask("place", items=[{**item, "vfx": "fire"}], dry=True).text


def test_refusals_tell_sizes(game) -> None:
    reply = ask("place", items=[{"form_id": BARREL, "count": 5, "on": hex(TABLE_REF)}])
    assert not reply.ok
    assert "only 1 of 5" in reply.text and "the top is 171x86 cm" in reply.text, reply.text
    assert "asked 57x57 cm" in reply.text and "largest free place" in reply.text
    reply = ask("place", items=[{"form_id": TABLE, "on": hex(TABLE_REF), "scale": 2}])
    assert "asked 343x171 cm" in reply.text and "the top is 171x86 cm" in reply.text
    reply = ask("place", items=[{"form_id": BARREL, "count": 20, "against": "-200, 0, 0"}])
    assert "in a row (1229 cm)" in reply.text, reply.text
    reply = ask("place", items=[{"form_id": TABLE, "scale": 5, "against": "-200, 0, 0"}])
    assert "longest free stretch" in reply.text and "asked 861 cm" in reply.text, reply.text
    reply = ask("place", items=[{"form_id": PICTURE, "scale": 5, "wall": "-200, 0, 0"}])
    assert "the longest is" in reply.text and "asked 440 cm wide" in reply.text, reply.text


def test_the_largest_free_place(game) -> None:
    frame = _build_spots._Frame(Vec3(0, 0, 0), 0.0)
    cells = {(i, k): 0.0 for i in range(6) for k in range(10) if not (i < 4 and k == 3)}
    level = _build_spots.Level(frame, 5.0, 0.0, cells)
    assert _build_spots.free_place(level) == (30, 30)  # 6 by 6 beside the bar, not 2 by 10


def test_projects_of_the_player_are_left_alone(game) -> None:
    items = [{"form_id": MUG, "on": hex(TABLE_REF)}]
    assert "already" in ask("place", items=items, project="Mine").text
    assert ask("place", items=items, project="Nook").ok
    assert "not saved" in ask("place", items=items, project="Other").text
    assert "Taken" in ask("done", what="mod", mod="Taken").text
    assert "Refresh MO2" in ask("done", what="mod", mod="Nook Mod").text
    assert game.krypton.projects == ["Mine", "Nook"]
    assert "Nook Mod" in ask("done", what="drop", project="Nook").text
    assert game.krypton.projects == ["Mine"]
    assert "nothing is being built" in ask("done", what="keep").text
    assert not any(a.get("do") in ("new", "use") for c, a in game.krypton.said if c == "project")


def test_drop_while_the_game_has_the_plugin(game) -> None:
    items = [{"form_id": MUG, "on": hex(TABLE_REF)}]
    assert ask("place", items=items, project="Nook").ok and ask("done", what="mod").ok
    game.krypton.loaded = True
    reply = ask("done", what="drop", project="Nook")
    assert reply.ok and "switches the mod off" in reply.text
    assert list(game.krypton.objects) == ["p1"] and game.krypton.said[-1][1]["do"] == "save"
    game.krypton.loaded = False
    assert ask("place", items=items, project="Next").ok
    assert "Nook" not in game.krypton.projects


def test_dry_and_without_krypton(game) -> None:
    items = [{"form_id": BARREL, "at": "-150, 0, 0"}]
    assert "would stand" in ask("place", items=items, dry=True).text
    assert not placed()
    game.list_native_plugins = lambda: []
    for tool, args in (("place", {"items": items}), ("change", {"do": "undo"}), ("done", {})):
        reply = ask(tool, **args)
        assert not reply.ok and "Krypton" in reply.text
    assert ask("find", what="barrel").ok


def _on_table(game, form, base, at=(0.0, 100.0), z=50.0, **more) -> None:
    pos = {"x": at[0], "y": at[1], "z": z}
    zero = {"x": 0.0, "y": 0.0, "z": 0.0}
    known = {"form_id": form, "base_form_id": base, "pos": pos, "is_3d_loaded": True}
    game.ref_details[form] = {**known, "angle": zero, "scale": 1.0, **more}
    kept = [ref for ref in _nearby(game) if ref["form_id"] != form]
    game.near = [*kept, {**known, "is_actor": False}]


def _nearby(game) -> list[dict]:
    return getattr(game, "near", [])


@pytest.fixture
def laid(game, monkeypatch):
    """A table with a mug, a bottle on a plate, a quest thing and something the player dropped."""
    game.ref_details[TABLE_REF]["is_3d_loaded"] = True
    _on_table(game, 0x910, MUG, (-30.0, 100.0))
    _on_table(game, 0x911, CANDLE, (-30.0, 100.0), 60.0)  # stands on the mug
    _on_table(game, 0x912, MUG, (0.0, 100.0), has_quest_object=True)
    _on_table(game, 0xFF000912, MUG, (15.0, 100.0))
    _on_table(game, 0x913, BARREL, (30.0, 100.0))
    _on_table(game, 0x914, MUG, (0.0, 100.0), 0.0)  # under the table
    _on_table(game, 0x915, MUG, (150.0, 100.0))
    game.room.boxes.append((0x910, (-34, 96, 50), (-26, 104, 60)))
    monkeypatch.setattr(game, "get_references_in_range", lambda *a, **k: _nearby(game))
    game.get_inventory = lambda form, limit=256: [{"form_id": 1, "count": 1}]
    return game


def test_a_table_is_cleared_and_laid_again(laid) -> None:
    dry = ask("change", do="clear", on=hex(TABLE_REF), dry=True)
    assert dry.ok and "0x910" in dry.text and "0x911" in dry.text, dry.text
    assert not laid.krypton.hidden and not _build_work.Work().project
    reply = ask("change", do="clear", on=hex(TABLE_REF), project="Fresh")
    assert reply.ok and set(laid.krypton.hidden) == {0x910, 0x911}, reply.text
    for words in ("quest", "dropped", "contents"):
        assert words in reply.text
    assert "0x914" not in reply.text and "0x915" not in reply.text
    assert laid.krypton.said[-1] == ("panel", {"open": False, "discard": True})
    assert ask("done", what="keep").ok and laid.krypton.edits_saved
    assert ask("change", do="undo").ok and not laid.krypton.hidden
    laid.krypton.edits_saved = False
    ask("place", items=[{"form_id": MUG, "at": "-150, 0, 0"}])
    assert ask("done", what="keep").ok and laid.krypton.edits_saved  # the undo has to be written


def test_named_things_are_cleared_and_come_back_with_drop(laid) -> None:
    reply = ask("change", do="clear", on=hex(TABLE_REF), **{"except": ["0x911"]}, project="Some")
    assert reply.ok and set(laid.krypton.hidden) == {0x910}
    assert ask("change", do="clear", refs=["0x915"]).ok and len(laid.krypton.hidden) == 2
    assert "2 things of the game" in ask("done", what="open").text
    gone = laid.ref_details.pop(0x915)
    assert "Go there first" in ask("done", what="drop").text and len(laid.krypton.hidden) == 2
    laid.ref_details[0x915] = gone
    assert "cleared is back (2)" in ask("done", what="drop").text
    assert not laid.krypton.hidden
    assert not ask("change", do="clear").ok


def test_what_krypton_refuses_stays(laid) -> None:
    laid.krypton.players = {0x910}
    reply = ask("change", do="clear", on=hex(TABLE_REF))
    assert reply.ok and "refused" in reply.text and set(laid.krypton.hidden) == {0x911}


def test_a_wall_far_from_the_thing_is_not_its_wall(game, monkeypatch) -> None:
    table = _build_spots.pose_of(TABLE_REF)
    assert table is not None
    monkeypatch.setattr(_build_spots, "FAR", 60.0)
    reply = ask("place", items=[{"form_id": PICTURE, "wall": hex(TABLE_REF)}])
    assert not reply.ok and "m away: give `wall`" in reply.text, reply.text
    monkeypatch.setattr(_build_spots, "FAR", 300.0)
    assert ask("place", items=[{"form_id": PICTURE, "wall": hex(TABLE_REF)}]).ok


def test_what_hangs_on_a_wall_is_not_covered(laid) -> None:
    items = [{"form_id": PICTURE, "wall": "-200, 0, 0", "height": 200}]
    (plain,) = [placed() for _ in [ask("place", items=items)]][0]
    ask("change", do="undo")
    _on_table(laid, 0x920, MUG, (-296.0, plain.foot.y), 135.0)
    assert "BUT" not in ask("place", items=items).text
    assert abs(placed()[-1].foot.y - plain.foot.y) >= 32
    ask("change", do="undo")
    for n in range(41):  # everywhere, on all walls
        _on_table(laid, 0xA00 + n, MUG, (-296.0, -400 + 20 * n), 135.0)
        _on_table(laid, 0xA40 + n, MUG, (296.0, -400 + 20 * n), 135.0)
        _on_table(laid, 0xA80 + n, MUG, (-400 + 20 * n, 296.0), 135.0)
        _on_table(laid, 0xAC0 + n, MUG, (-400 + 20 * n, -296.0), 135.0)
    reply = ask("place", items=items)
    assert reply.ok and "covers what hangs there: MugStatic01 0x" in reply.text, reply.text


def test_a_tight_place_is_taken_and_a_square_is_not_told_to_turn(game) -> None:
    game.room.boxes += [
        (0x902, (-60, 70, 50), (-6, 130, 60)),
        (0x903, (6, 70, 50), (60, 130, 60)),
    ]
    reply = ask("place", items=[{"form_id": MUG, "count": 4, "on": hex(TABLE_REF)}])
    assert reply.ok, reply.text  # 60 long: four of 8 with their usual gaps
    mug = catalog.get_object(MUG)
    assert mug is not None
    level, _ = _build_spots.top_of(TABLE_REF)
    words = _build_spots.room_words(level, _build_spots.Wish(mug, yaw=0.0))
    assert "turned" not in words


def test_huge_things_come_last(game) -> None:
    hall = row(0xB0, 34, "", "SOVMeadHall02", (-5000, -2500, 0, 5000, 2500, 4000))
    keg = row(0xB1, 34, "", "MeadBarrelLongName01", (-20, -20, 0, 20, 20, 40))
    game.placeable = [*ROWS, hall, keg]
    catalog._Index.objects, catalog._Index.measured = {}, set()
    assert [one.form_id for one in catalog.find_objects("mead")] == [0xB1, 0xB0]
    assert catalog.find_objects("mead hall")[0].form_id == 0xB0


def test_things_far_apart_get_pictures_of_their_own() -> None:
    near = [Vec3(0, 0, 0), Vec3(50, 0, 0), Vec3(100, 50, 0)]
    groups = _agent_build._groups([*near, Vec3(700, 0, 0)])
    assert sorted(map(len, groups)) == [1, 3]
    many = [Vec3(1000.0 * n, 0, 0) for n in range(7)]
    assert len(_agent_build._groups(many)) == _agent_build._PICTURES


def test_a_failed_first_step_does_not_leave_the_last_work_to_drop(game) -> None:
    items = [{"form_id": MUG, "on": hex(TABLE_REF)}]
    assert ask("place", items=items, project="Kept").ok and ask("done", what="keep").ok
    game.room.boxes.append((0x901, (-60, 70, 50), (60, 130, 60)))
    assert ask("place", items=items, project="New", dry=True).text.count("open") == 0
    reply = ask("place", items=items, project="New")
    assert not reply.ok and "No work is open" in reply.text, reply.text
    assert "nothing is being built" in ask("done", what="drop").text
    assert "Kept" in game.krypton.projects and "b1" in game.krypton.objects
    assert ask("done", what="open", project="Kept").ok
    reply = ask("done", what="drop")
    assert not reply.ok and "'Kept'" in reply.text and "b1" in game.krypton.objects
    assert "no work 'Nope'" in ask("done", what="drop", project="Nope").text
    assert ask("done", what="drop", project="kept").ok and "b1" not in game.krypton.objects


def test_an_unsaved_work_stays_open_when_another_fails(game) -> None:
    items = [{"form_id": MUG, "on": hex(TABLE_REF)}]
    assert ask("place", items=items, project="Draft").ok
    game.room.boxes.append((0x901, (-60, 70, 50), (60, 130, 60)))
    assert "'Draft' is still open" in ask("place", items=items, project="New").text
    assert _build_work.Work().project == "Draft"


def test_an_empty_project_can_be_dropped(game) -> None:
    assert ask("place", items=[{"form_id": MUG, "on": hex(TABLE_REF)}], project="Thin").ok
    assert ask("done", what="keep").ok
    assert ask("change", do="remove", ids=["w1"]).ok
    _build_work.Work().clear()  # its record is lost
    assert ask("done", what="open", project="Thin").ok
    assert ask("done", what="drop", project="Thin").ok
    assert game.krypton.projects == ["Mine"]


def test_things_of_the_player_do_not_go_with_a_work(game) -> None:
    krypton = game.krypton
    assert ask("place", items=[{"form_id": MUG, "on": hex(TABLE_REF)}], project="Nook").ok
    krypton.objects["p2"] = {"id": "p2", "form_id": 6, "set": None}  # not saved yet
    krypton.in_use = "Nook"
    reply = ask("done", what="mod")
    assert not reply.ok and "1 unsaved things of the player" in reply.text, reply.text
    assert not any(name == "export" and a["do"] == "write" for name, a in krypton.said)
    krypton.in_use = "Mine"
    assert ask("done", what="mod").ok
    krypton.objects["p2"]["set"] = "Nook"  # the player put it there
    reply = ask("done", what="drop", project="Nook")
    assert reply.ok and "holds 1 things of the player" in reply.text, reply.text
    assert "p2" in krypton.objects and "b1" not in krypton.objects
    assert "Nook" in krypton.projects and "Nook" not in _build_work.Work().ours()
