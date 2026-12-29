"""What an AI assistant can do in the world. The descriptions it reads are in `ai/tools.json`.

Few and large actions with answers in words: what came of it, what has changed, and when it failed,
why. The menu of SPF and the scripts are in `_agent_menu`.
"""

from __future__ import annotations

import ast
import contextlib
import dataclasses
import time
from collections.abc import Awaitable, Callable
from typing import TYPE_CHECKING, Any

import spf
from spf import _agent_senses as senses
from spf import player
from spf._agent_link import OWNER, Reply
from spf._backend import get_backend
from spf.tasks import sleep, task_runner, wait_for_event
from spf.types import PLAYER_FORM_ID, Vec3

if TYPE_CHECKING:
    from spf._agent_link import Link

Args = dict[str, Any]
Action = Callable[["Link", Args], Awaitable[Reply]]

_COLORS = {"person": 0xFFD54A, "door": 0x6EC6FF, "container": 0xFF9E57, "seat": 0xC9A0FF}
_WALK_ENDS = {
    "timeout": "time ran out on the way. Call again to go on",
    "stuck": "stuck. Look around, then go to something nearer or around it",
    "no way": "no way there on foot from here",
    "gone": "the target is not there any more",
    "no door": "no open way between here and there: a door is locked, or it is another place",
    "seated": "the character does not get up",
    "menu": "a window opened on the way; see spf_status",
    "player": "the player took the movement keys. Ask before you go on",
}


class _World:
    """What is kept between calls."""

    marks: dict[int, int] = {}  # number on the last picture -> FormID
    talk: player.Talk | None = None


def _windows() -> str:
    """Windows that wait for an answer."""
    ui = player.get_ui()
    if ui is None:
        return "\nThe game is loading."
    lines = ""
    if ui.message is not None:
        buttons = ", ".join(f'{i} "{b}"' for i, b in enumerate(ui.buttons))
        lines += f"\nA window asks: {ui.message}\nButtons: {buttons} (spf_answer)"
    elif ui.is_paused:
        lines += f"\nThe game is paused by a menu: {', '.join(ui.menus[-2:])} (spf_answer close)"
    if ui.topics:
        said = [f"  {t.index}. {t.text}" for t in ui.topics]
        lines += "\nThe player may say (spf_talk say):\n" + "\n".join(said)
    return lines


def _done(text: str, ok: bool = True, expected: tuple[str, ...] = ()) -> Reply:
    """The answer of an action, with what else has happened. `expected`: kinds of happenings that
    the action itself brings about, so they are no alarm."""
    urgent, rest = senses.News.read(expected=expected)
    first = f"ATTENTION: {urgent}\n" if urgent else ""
    return Reply(first + text + _windows() + (f"\nMeanwhile: {rest}" if rest else ""), ok)


def _in_game() -> Reply | None:
    if get_backend().get_session_info().get("in_game"):
        return None
    return Reply("No save is loaded: ask the player to load one from the main menu.", False)


def _target(raw: Any) -> int | Vec3:
    """A number from the last picture, a FormID "0x...", a point "x, y, z" or a name."""
    if isinstance(raw, int) or str(raw).strip().isdigit():
        number = int(raw)
        if number in _World.marks:
            return _World.marks[number]
        raise ValueError(f"no number {number} on the last picture; call spf_look")
    text = str(raw).strip()
    if text.casefold().startswith("0x"):
        return int(text, 16)
    parts = text.split(",")
    if len(parts) == 3:
        with contextlib.suppress(ValueError):
            return Vec3(*(float(p) for p in parts))
    found = player.find(text)
    if not found:
        raise ValueError(f"nothing called {text!r} near; spf_look shows what there is")
    return found


def _ref(raw: Any) -> int:
    target = _target(raw)
    if not isinstance(target, int):
        raise ValueError("a point does not fit here: give a number, a name or a FormID")
    return target


def _name(ref: int) -> str:
    details = spf.get_ref_details(ref)
    return (details.name if details else "") or f"0x{ref:X}"


# -- Seeing ----------------------------------------------------------------------------------


async def status(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return Reply(no.text + " The SPF menu and scripts work already (spf_menu, spf_script).")
    lines = [str(player.about_me()), senses.touch()]
    others = [j for j in link.jobs.values() if j.tool not in ("spf_status", "spf_wait")]
    lines += [f'Running: {j.tool}, {j.seconds:.0f} s, job "{j.id}"' for j in others]
    return _done("\n".join(line for line in lines if line))


def _spread(found: list[player.Mark]) -> list[tuple[float, float, str, int]]:
    """Places for the numbers, so that they do not cover each other."""
    out: list[tuple[float, float, str, int]] = []
    for mark in found:
        x, y = min(max(mark.x, 0.015), 0.985), min(max(mark.y, 0.02), 0.98)
        while y > 0.03 and any(abs(x - a) < 0.024 and abs(y - b) < 0.038 for a, b, *_ in out):
            y -= 0.038
        out.append((x, y, str(mark.number), _COLORS.get(mark.kind, 0xB8F28A)))
    return out


async def look(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    if (toward := args.get("toward")) is not None:
        await player.look_at(_target(toward))
        await sleep(0.3, pause_in_menus=False)
    radius = min(max(float(args.get("radius", 2000)), 100.0), 8000.0)
    found = player.marks(radius, limit=min(int(args.get("limit", 25)), 60))
    _World.marks = {m.number: m.form_id for m in found}
    lines = [str(player.about_me()), "On the picture (number, kind, name, distance):"]
    lines += [f"  {m.number}. {m.kind} {m.name}, {m.distance:.0f}" for m in found]
    around = player.look_around(radius)
    seen = {m.form_id for m in found}
    rest = [s for s in around.seen if s.form_id not in seen] if around else []
    unseen = [s for s in rest if s.kind in ("person", "door")][:12]
    if unseen:
        lines.append("Not on the picture:")
        for s in unseen:
            note = f", {s.note}" if s.note else ""
            lines.append(f"  {s.kind} {s.name} 0x{s.form_id:X}, {s.distance:.0f} {s.side}{note}")
    image = ""
    if args.get("picture", True):
        image = await _picture(_spread(found), bool(args.get("windows")))
        if not image:
            lines.append("The game made no picture.")
    reply = _done("\n".join(lines))
    reply.image = image
    return reply


async def _picture(
    labels: list[tuple[float, float, str, int]] | None = None, windows: bool = False
) -> str:
    name = f"ai_{int(time.time()) % 4}"  # a few files in turn, not a growing heap
    if not get_backend().request_screenshot(name, 1280, labels or [], windows):
        return ""
    event = await wait_for_event(
        "screenshot_saved",
        predicate=lambda e: e.payload.get("name") == name,
        timeout=8.0,
        pause_in_menus=False,
    )
    return str(event.payload["path"]) if event is not None and event.payload.get("ok") else ""


async def news(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    urgent, rest = senses.News.read(40)
    lines = [f"ATTENTION: {urgent}"] if urgent else []
    lines += [rest.replace("; ", "\n") or ("" if urgent else "Nothing new."), senses.sounds()]
    return Reply("\n".join(line for line in lines if line) + _windows())


# -- Doing -----------------------------------------------------------------------------------


async def go(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    target = _target(args["target"])
    name = _name(target) if isinstance(target, int) else "the point"
    if args.get("teleport"):
        ok = await player.appear(target)
        return _done(f"Now next to {name}." if ok else f"No free place next to {name}.", ok)
    timeout = min(float(args.get("timeout", 120)), 900.0)
    began = time.monotonic()
    details = spf.get_ref_details(target) if isinstance(target, int) else None
    if args.get("through") and details is not None:
        walk = await player.go_through(details.form_id, timeout=timeout)
    else:
        reach = float(args.get("reach", 120))
        walk = await player.go(target, reach=reach, timeout=timeout, shake_off=True)
    seconds = time.monotonic() - began
    if walk:
        world = spf.get_world()
        place = (world.cell_name or world.location_name) if world and args.get("through") else ""
        text = f"Walked through {name} into {place}" if place else f"Came to {name}"
        return _done(f"{text} in {seconds:.0f} s.")
    why = _WALK_ENDS.get(walk.reason, walk.reason)
    left = f", {walk.distance:.0f} left" if walk.distance > 0 else ""
    felt = f" {senses.touch()}" if walk.reason in ("stuck", "timeout") else ""
    return _done(f"Did not come to {name}{left}: {why}.{felt}", False)


async def use(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    ref = _ref(args["target"])
    name = _name(ref)
    walk = await player.use(ref, timeout=float(args.get("timeout", 60)))
    if not walk:
        why = _WALK_ENDS.get(walk.reason, walk.reason)
        return _done(f"Did not get to {name}: {why}.", False)
    await sleep(0.8, pause_in_menus=False)
    return _done(f"Used {name}.", expected=("talk",))


async def talk(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    skip = bool(args.get("skip", False))
    if args.get("leave"):
        current = _World.talk or player.Talk(0)
        await current.leave()
        _World.talk = None
        return _done("The talk is over.")
    heard: list[str] = []
    if args.get("npc") is not None:
        npc = _ref(args["npc"])
        _World.talk = await player.talk_to(npc, skip=skip)
        if _World.talk is None:
            text = f"No talk with {_name(npc)} began: this one may only greet, or is busy."
            return _done(text, False)
        heard = list(_World.talk.heard)
    ui = player.get_ui()
    if _World.talk is None or not _World.talk.is_open:
        if ui is None or not ui.talking_to:
            return _done("No talk is open: give `npc` to begin one.", False)
        _World.talk = player.Talk(ui.talking_to)  # begun by the NPC or the player
    if (say := args.get("say")) is not None:
        line = int(say) if str(say).isdigit() else str(say)
        answer = await _World.talk.say(line, skip=skip)
        if answer is None:
            return _done(f"There is no line {say!r}.", False)
        heard += answer
    who = _name(_World.talk.npc)
    said = "\n".join(f"{who}: {text}" for text in heard) or f"{who} says nothing."
    if not _World.talk.is_open:
        _World.talk = None
        said += "\nThe talk is over."
    return _done(said, expected=("talk",))


async def _strike(ref: int, name: str, args: Args, power: bool) -> Reply:
    """A thing, not a person: what came of it is told by the scene around it."""
    around = spf.take_scene(ref, 500.0)
    blow = await player.strike(
        ref,
        times=int(args.get("times", 1)),
        power=power,
        weapon=int(str(args.get("weapon") or 0), 0),
        teleport=bool(args.get("teleport")),
        timeout=min(float(args.get("seconds", 60)), 300.0),
    )
    await sleep(1.5, pause_in_menus=False)
    why = _WALK_ENDS.get(blow.reason, blow.reason)
    lines = [f"{name}: struck{', broken' if blow.broken else ''}." if blow else f"{name}: {why}."]
    if around is not None and blow.at is not None:
        lines.append(f"What changed:\n{around.changes()}")
    return _done("\n".join(lines), bool(blow), expected=("hit", "swing"))


async def fight(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    how = str(args.get("how", "until dead"))
    if how == "block":
        ok = await player.block(float(args.get("seconds", 2)))
        return _done("Blocked." if ok else "The block was not raised.", ok)
    if how == "shout":
        ok = await player.shout(float(args.get("seconds", 1.2)))
        return _done("Shouted." if ok else "No shout: not equipped, or it recovers.", ok)
    if args.get("target") is None:
        raise ValueError("this way of fighting needs a `target`")
    ref = _ref(args["target"])
    name, before = _name(ref), spf.get_actor(ref)
    hits = [0]

    def count(event: spf.EventContext) -> None:
        at = event.payload
        hits[0] += at.get("cause_id") == PLAYER_FORM_ID and at.get("target_id") == ref

    listening = spf.bus.subscribe("actor_hit", count, owner=OWNER)
    try:
        if how in ("until dead", "shoot until dead"):
            timeout = min(float(args.get("seconds", 60)), 300.0)
            ok = await player.fight(ref, ranged=how.startswith("shoot"), timeout=timeout)
        elif how == "shoot":
            ok = await player.shoot(ref)
        elif how in ("strike", "power") and before is None:
            return await _strike(ref, name, args, how == "power")
        elif how in ("strike", "power"):
            times = int(args.get("times", 1))
            came = await player.go(ref, reach=100.0, timeout=30.0)
            if not came:
                why = _WALK_ENDS.get(came.reason, came.reason)
                return _done(f"Did not get to {name}: {why}.", False)
            ok = await player.attack(ref, times=times, power=how == "power")
        else:
            raise ValueError(f"how={how!r}")
        await sleep(0.4, pause_in_menus=False)
    finally:
        spf.bus.unsubscribe(listening)
    after = spf.get_actor(ref)
    lines = [f"{name}: hit {hits[0]} times."]
    if after is None:
        lines.append("The target is gone.")
    elif after.is_dead:
        lines.append("Dead.")
    elif before is not None:
        lines.append(f"Health {before.health_pct:.0%} -> {after.health_pct:.0%}.")
    if not ok:
        lines.append("The action did not work out to the end.")
    me = player.about_me()
    if me is not None:
        lines.append(f"Your health {me.health:.0%}.")
    return _done(" ".join(lines), ok, expected=("hit", "swing", "fight"))


async def move(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    what = str(args["what"])
    if what == "sneak" or what == "stand":
        ok = await player.sneak(what == "sneak")
    elif what == "jump":
        ok = await player.jump()
    elif what in ("draw", "sheathe"):
        ok = bool(spf.draw_weapon(PLAYER_FORM_ID, what == "draw"))
    elif what in ("first person", "third person"):
        ok = player.set_first_person(what == "first person")
    elif what == "look at":
        ok = await player.look_at(_target(args["target"]))
    elif what == "keep looking":
        ok = player.keep_looking(_ref(args["target"]))
    elif what == "stop looking":
        player.stop_looking()
        ok = True
    elif what == "press":
        ok = await player.press(str(args["key"]), min(float(args.get("seconds", 0)), 20.0))
    else:
        raise ValueError(f"what={what!r}")
    await sleep(0.5, pause_in_menus=False)
    return _done(f"{what}: done." if ok else f"{what}: it did not work.", ok)


async def items(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    what, item = str(args.get("what", "list")), args.get("item")
    count = int(args.get("count", 1))
    if isinstance(item, str) and item.casefold().startswith("0x"):
        item = int(item, 16)
    if what == "list":
        side = args.get("target")
        holder = PLAYER_FORM_ID if side is None else _ref(side)
        wanted = str(item or "").casefold()
        found = [i for i in spf.get_inventory(holder) or [] if wanted in i.name.casefold()]
        found.sort(key=lambda i: (not i.worn, i.name))
        lines = [
            f"  {i.name} x{i.count} 0x{i.form_id:X}{' (worn)' if i.worn else ''}"
            for i in found[:150]
        ]
        return _done(f"{len(found)} kinds of items:\n" + "\n".join(lines))
    if what in ("open", "trade"):
        ref = _ref(args["target"])
        ok = await player.loot(ref) if what == "open" else player.open_barter(ref)
        await sleep(0.8, pause_in_menus=False)
        menu = "ContainerMenu" if what == "open" else "BarterMenu"
        lines = [
            f"  {i.name} x{i.count}"
            for i in (player.get_menu_items(menu) or [])
            if i.owner_id != PLAYER_FORM_ID
        ]
        text = f"{_name(ref)} has:\n" + "\n".join(lines[:100]) if ok else "It did not open."
        return _done(text, ok)
    if item is None:
        raise ValueError(f"what={what!r} needs `item`")
    if what in ("use", "drop", "take off"):
        mine = spf.get_inventory(PLAYER_FORM_ID) or []
        low = str(item).casefold()
        fits = [i for i in mine if i.form_id == item or low in i.name.casefold()]
        if not fits:
            return _done(f"The player has no {item}.", False)
        best = min(fits, key=lambda i: len(i.name))
        if what == "use":
            ok = player.use_item(best.form_id)
        elif what == "drop":
            ok = player.drop(best.form_id, count)
        else:
            ok = bool(spf.unequip_item(PLAYER_FORM_ID, best.form_id))
        item = best.name
    elif what in ("take", "put", "buy", "sell"):
        ok = await getattr(player, what)(item, count)
    else:
        raise ValueError(f"what={what!r}")
    await sleep(0.4, pause_in_menus=False)
    return _done(f"{what} {item}: {'done' if ok else 'it did not work'}.", bool(ok))


async def answer(link: Link, args: Args) -> Reply:
    if (no := _in_game()) is not None:
        return no
    if (menu := args.get("open_menu")) is not None:
        ok = player.show_menu(str(menu))
    elif args.get("close"):
        ok = await player.close_menus()
    elif args.get("button") is None:
        raise ValueError("say which `button`, or `close`, or `open_menu`")
    else:
        button = args["button"]
        ok = player.answer(int(button) if str(button).isdigit() else str(button))
    await sleep(0.6, pause_in_menus=False)
    return _done("Done." if ok else "It did not work: there is no such window or button.", ok)


async def wait(link: Link, args: Args) -> Reply:
    if (job_id := args.get("job")) is not None:
        job = next((j for j in link.finished if j.id == job_id), link.jobs.get(str(job_id)))
        if job is None:
            return Reply(f"No job {job_id!r}. It may have ended before the last ones.", False)
        end = time.monotonic() + min(max(float(args.get("seconds", 40)), 0.0), 40.0)
        while job.reply is None and time.monotonic() < end:
            await sleep(0.1, pause_in_menus=False)
        if job.reply is not None:
            return Reply(job.reply.text, job.reply.ok, job.reply.image)
        return Reply(f"Still running, {job.seconds:.0f} s. Wait again or stop it.")
    seconds = min(max(float(args.get("seconds", 3)), 0.0), 40.0)
    if (name := args.get("event")) is not None:
        event = await wait_for_event(str(name), timeout=seconds, pause_in_menus=False)
        if event is None:
            return _done(f"No {name} in {seconds:.0f} s.", False)
        return _done(f"{name}: {event.payload}")
    await sleep(seconds, pause_in_menus=False)
    return _done(f"Waited {seconds:.0f} s.")


async def say(link: Link, args: Args) -> Reply:
    text = str(args["text"])[:400]
    me = next((j for j in link.jobs.values() if j.args is args), None)
    if me is not None:
        link.chat.say(me.client, text)
    way = str(args.get("way", "note"))
    if way not in ("note", "subtitle", "voice"):
        raise ValueError(f'way "{way}" is not one of note, subtitle, voice')
    if way != "note":
        who = me.client["title"] if me is not None else "AI"
        allowed = link.access.options["voice"]
        least = min(max(float(args.get("seconds", 0)), 0.0), 30.0)
        quiet, wait = bool(args.get("quiet")), bool(args.get("until_said"))
        aloud = way == "voice" and allowed
        said = await link.speak(text, who, aloud, seconds=least, quiet=quiet, wait=wait)
        if way == "subtitle" or said:
            return Reply("Said aloud." if said else "Shown as a subtitle.")
        why = "no voice of Windows reads this language" if allowed else "the player has it off"
        return Reply(f"Shown as a subtitle, without the voice: {why}.")
    try:
        seconds = min(max(float(args.get("seconds", 8)), 2.0), 30.0)
        note = {"text": text, "seconds": seconds, "color": "#FFD27A"}
        spf.invoke_plugin_command("EleriumUI", "notify", note)
    except RuntimeError:  # another interface: the game's own line in the corner
        spf.show_notification(text)
    return Reply("Shown to the player, unless a menu hides it.")


async def stop(link: Link, args: Args) -> Reply:
    me = next((j for j in link.jobs.values() if j.tool == "spf_stop"), None)
    count = link.stop_all("stopped by spf_stop", but=me.id if me else "")
    player.stop_looking()
    return Reply(f"Stopped {count} actions.")


# -- Code ------------------------------------------------------------------------------------


def plain(value: Any) -> Any:
    """Anything -> what JSON can hold. Unknown objects become their repr."""
    if dataclasses.is_dataclass(value) and not isinstance(value, type):
        return {f.name: plain(getattr(value, f.name)) for f in dataclasses.fields(value)}
    if isinstance(value, dict):
        return {str(k): plain(v) for k, v in value.items()}
    if isinstance(value, (list, tuple, set, frozenset)):
        return [plain(v) for v in value]
    return value if value is None or isinstance(value, (bool, int, float, str)) else repr(value)


_prints: dict[int, list[str]] = {}  # task -> what its code has printed


def _print(*values: Any, sep: str = " ", end: str = "", **_: Any) -> None:
    """To the answer of the call whose code runs now; of the last one, from a timer or an event."""
    task = task_runner.current
    output = _prints.get(task.task_id if task else 0) or next(reversed(_prints.values()), None)
    if output is not None:
        output.append((sep or "").join(str(v) for v in values) + (end or "").rstrip("\n"))


_names: dict[str, Any] = {"spf": spf, "player": player, "print": _print, "__name__": "spf_ai"}


class _Lines(list[str]):
    """Counts as true while still empty."""

    def __bool__(self) -> bool:
        return True


async def run_python(link: Link, args: Args) -> Reply:
    """Names stay between calls; the code may `await`; its last expression is shown."""
    task = task_runner.current
    me = task.task_id if task else 0
    output = _prints[me] = _Lines()
    try:
        return await _run(args, output)
    finally:
        _prints.pop(me, None)


async def _run(args: Args, output: list[str]) -> Reply:
    tree = ast.parse(str(args["code"]), "<ai>")
    last = tree.body.pop() if tree.body and isinstance(tree.body[-1], ast.Expr) else None
    flags = ast.PyCF_ALLOW_TOP_LEVEL_AWAIT
    began = time.monotonic()
    try:
        pending = eval(compile(tree, "<ai>", "exec", flags), _names)  # noqa: S307
        if pending is not None:
            await pending
        if last is not None:
            code = compile(ast.Expression(last.value), "<ai>", "eval", flags)
            value = eval(code, _names)  # noqa: S307
            value = await value if hasattr(value, "__await__") else value
            if value is not None:
                output.append(repr(plain(value)))
    except Exception:  # noqa: BLE001 - what was printed before the error matters too
        import traceback

        trace = traceback.format_exc().split('File "<ai>"', 1)
        output.append('File "<ai>"' + trace[-1] if len(trace) > 1 else trace[0])
        return Reply("\n".join(output)[-20000:], False)
    text = "\n".join(output)[:40000]
    return Reply(f"{text}\n[{time.monotonic() - began:.2f} s]".lstrip())


from spf import _agent_build as _build  # noqa: E402
from spf import _agent_inspect as _inspect  # noqa: E402
from spf import _agent_menu as _menu  # noqa: E402 - it uses what is above
from spf import _agent_npc as _npc  # noqa: E402

ACTIONS: dict[str, Action] = {
    "spf_status": status,
    "spf_look": look,
    "spf_film": senses.film,
    "spf_inspect": _inspect.inspect,
    "spf_build_find": _build.find,
    "spf_build_place": _build.place,
    "spf_build_change": _build.change,
    "spf_build_done": _build.done,
    "spf_go": go,
    "spf_use": use,
    "spf_talk": talk,
    "spf_fight": fight,
    "spf_npc": _npc.npc,
    "spf_move": move,
    "spf_items": items,
    "spf_answer": answer,
    "spf_news": news,
    "spf_wait": wait,
    "spf_say": say,
    "spf_stop": stop,
    "spf_menu": _menu.menu,
    "spf_script": _menu.script,
    "spf_run_python": run_python,
}
HEEDFUL = {"spf_go", "spf_wait"}
"""Actions that end when something urgent happens to the player, unless told not to."""
ALONE = {"spf_go", "spf_use", "spf_talk", "spf_fight", "spf_move"}
"""Actions that hold the keys: a new one replaces the one before it."""


def forget() -> None:
    """The runtime stops: nothing may stay subscribed."""
    senses.forget()
    _World.talk = None
    _World.marks = {}
