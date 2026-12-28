"""Helpers for driving a live Skyrim through spf_run_python. Load once per game session:

    exec(open(r"<skill folder>/scripts/prelude.py", encoding="utf8").read(), globals())

Names persist between calls until the game restarts or lib/spf is reloaded.
`await clean()` at the end.
"""

import gc
import inspect
import math
import statistics
import time

import spf
from spf import player as pl

PLAYER = 0x14
MINE = globals().get("MINE", [])  # everything we spawned, for clean()
BEFORE = globals().get("BEFORE", {})  # what clean() puts back: "pos", "vanity"
BACKGROUND_MENUS = (
    "idget",
    "TrueHUD",
    "SkyParkour",
    "oxygenMeter",
    "BTPS",
    "STBActive",
    "HUD Menu",
)


# -- time, words to the player ---------------------------------------------------------------


async def nap(seconds):
    "Wait in real time; also while a menu pauses the game."
    await spf.sleep(seconds, pause_in_menus=False)


def tell(text, seconds=8, color="#8FD0FF"):
    "A line for the person at the screen: the EleriumUI feed, else the corner of the game."
    try:
        if spf.invoke_plugin_command(
            "EleriumUI", "notify", {"text": text[:400], "seconds": seconds, "color": color}
        ):
            return "elerium"
    except Exception:
        pass
    spf.show_notification(text)
    return "corner"


# -- state -----------------------------------------------------------------------------------


def menus():
    "Open menus that matter (HUD layers of mods are left out)."
    ui = pl.get_ui()
    return (
        None if ui is None else [m for m in ui.menus if not any(b in m for b in BACKGROUND_MENUS)]
    )


async def shut():
    "Close menus. NOT during an arrest: guards take it for resisting."
    r = pl.close_menus()
    return await r if inspect.isawaitable(r) else r


def state(ref=PLAYER):
    "Short state of an actor."
    a = spf.get_actor(ref)
    if a is None:
        return None
    p = a.pos
    return {
        "name": a.name,
        "hp": round(a.health),
        "combat": a.is_in_combat,
        "dead": a.is_dead,
        "sit": a.sit_sleep_state,
        "pos": (round(p.x), round(p.y), round(p.z)),
    }


def clips(ref):
    "Animations that play on an actor now."
    return [
        c.animation.rsplit("\\", 1)[-1] for c in spf.get_active_clips(ref) or [] if not c.finished
    ]


def bag(ref=PLAYER):
    "{form id: (name, count)}"
    return {i.form_id: (i.name, i.count) for i in spf.get_inventory(ref) or []}


def people(radius=2000, at=PLAYER):
    "[(distance, name, hex id)] of living actors around, nearest first."
    found = spf.get_references_in_range(at, radius, 100, actors_only=True) or []
    return sorted(
        (round(r.distance), r.name, hex(r.form_id))
        for r in found
        if r.form_id != PLAYER and not r.is_dead
    )


class record:
    """Events while the block runs, as (name, payload): `with record("actor_hit") as got: ...`"""

    def __init__(self, *names):
        self.names, self.got, self.ids = names, [], []

    def __enter__(self):
        from spf.events import bus

        for name in self.names:
            note = lambda e, name=name: self.got.append((name, dict(e.payload)))  # noqa: E731
            self.ids.append(bus.subscribe(name, note))
        return self.got

    def __exit__(self, *_):
        for i in self.ids:
            spf.off(i)


class trial:
    """What an action changes around, and what looks broken meanwhile:
    `async with trial(0x14, 1200) as t: ...` then `print(t)`. Give it time to end inside."""

    def __init__(self, around=PLAYER, radius=1200):
        self.around, self.radius, self.changes, self.alarms = around, radius, None, []

    async def __aenter__(self):
        self.before = spf.take_scene(self.around, self.radius)
        if self.before is None:
            raise RuntimeError("no scene: is the game loading?")
        self.sentry = spf.post_sentry()
        return self

    async def __aexit__(self, *_):
        self.alarms = self.sentry.read()
        self.sentry.stop()
        self.changes = self.before.changes()

    def __str__(self):
        alarms = "\n".join(f"  {a}" for a in self.alarms) or "  none"
        return f"{self.changes}\nalarms:\n{alarms}"


async def loaded(timeout=40):
    "Wait until the player stands in a loaded world (after a teleport, a door, coc)."
    return await pl.until(lambda: pl.about_me(), timeout, every=0.5)


# -- camera and pictures ----------------------------------------------------------------------


def angles(eye, point):
    "(yaw, pitch) from one (x,y,z) to another; yaw 0 = north, clockwise; pitch > 0 looks down."
    dx, dy = point[0] - eye[0], point[1] - eye[1]
    return math.atan2(dx, dy), math.atan2(eye[2] - point[2], max(1.0, math.hypot(dx, dy)))


async def view(point, back=250, side=0.6, up=10, facing=0.0, name=None, aim=45):
    """Stand `back` units from a point, turned `side` radians off its `facing`, and look at it.
    With `name` takes a picture (window=True, so windows of mods are on it too)."""
    x, y, z = point
    if "pos" not in BEFORE:
        me = spf.get_player()
        BEFORE["pos"] = (me.cell_name, me.pos.x, me.pos.y, me.pos.z)
    spf.set_position(
        PLAYER, x + math.sin(facing + side) * back, y + math.cos(facing + side) * back, z + up
    )
    await nap(0.7)
    p = spf.get_player().pos
    pl.look(*angles((p.x, p.y, p.z + 120), (x, y, z + aim)))
    await nap(0.7)
    return await shot(name) if name else None


async def shot(name, badge=False):
    "Full-size picture as the player sees it. badge=False hides the sign of the assistant."
    if not badge:
        for link in gc.get_objects():
            if "_hud_text" in getattr(link, "__dict__", {}) and getattr(link, "_hud", None):
                link._hud.hide()
        await nap(0.25)
    return await spf.take_screenshot(name, 0, window=True)


async def no_vanity(on=True):
    "The idle camera starts circling after 2 minutes without keys. no_vanity(False) puts it back."
    BEFORE["vanity"] = on
    await spf.papyrus.script("Utility").SetINIFloat(
        "fAutoVanityModeDelay:Camera", 99999.0 if on else 120.0
    )


def frames(seconds=5.0):
    """Frame times by asking the game once per frame. Blocks all scripts meanwhile: keep it <= 10 s.
    Says nothing useful when a frame limiter is on, except hitches."""
    ms, last, end = [], time.perf_counter(), time.perf_counter() + min(seconds, 20)
    while last < end:
        spf.get_player()
        now = time.perf_counter()
        ms.append((now - last) * 1000)
        last = now
    ms = sorted(ms[1:])
    if not ms:
        return None
    return {
        "frames": len(ms),
        "fps": round(1000 / statistics.mean(ms), 1),
        "median_ms": round(statistics.median(ms), 2),
        "p99_ms": round(ms[int(len(ms) * 0.99) - 1], 2),
        "worst_ms": round(ms[-1], 1),
        "hitches_over_50ms": sum(m > 50 for m in ms),
    }


# -- actors for tests --------------------------------------------------------------------------


async def dummy(base, place, name="", essential=True):
    "Spawn an actor on a point. Remembered in MINE."
    r = spf.place_at_me(base)
    if r is None:
        return 0
    n = r.form_id
    MINE.append(n)
    spf.set_position(n, *place)
    await nap(1.0)
    if essential:
        spf.set_essential(n, True)
    if name:
        spf.set_ref_display_name(n, name)
    spf.move_to_nearest_navmesh(n)
    await nap(0.3)
    return n


async def puppet(base, place, name="Puppet"):
    "A dummy that stands still and does not fight (its AI is off)."
    n = await dummy(base, place, name)
    if n:
        spf.block_combat(n, 600)
        spf.enable_ai(n, False)
    return n


def brave(on=True):
    "The player cannot be killed. Turn off after the test."
    spf.set_essential(PLAYER, on)
    spf.restore_actor_value(PLAYER, "Health", 9999)


async def clean():
    """Remove what we spawned, put the player back where view() took them from (same cell only),
    let go of the view, close menus, normal speed and idle camera. Returns what is still there."""
    pl.stop_looking()
    pl.set_game_speed(1.0)
    for n in MINE:
        spf.block_combat(n, 30)  # a hostile dummy must not strike while it is being removed
        spf.delete_reference(n)
    for _ in range(12):
        await nap(0.5)
        left = [hex(n) for n in MINE if spf.get_actor(n) is not None]
        if not left:
            break
    MINE[:] = [int(n, 16) for n in left] if MINE else []
    spf.set_essential(PLAYER, False)
    if BEFORE.get("vanity"):
        await no_vanity(False)
    await shut()
    me, was = spf.get_player(), BEFORE.pop("pos", None)
    if me and was and me.cell_name == was[0]:
        spf.set_position(PLAYER, *was[1:])
    return {"left": [hex(n) for n in MINE]}


def leave():
    "Close the game (needs ConsoleUtil; works only inside a loaded game). The answer comes first."
    spf.after(1.0, lambda: spf.papyrus.script("ConsoleUtil").ExecuteCommand("qqq"))
