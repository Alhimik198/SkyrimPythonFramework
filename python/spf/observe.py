"""Seeing what happens in the game: animations that play, body parts, sounds, paths, pictures.

The sound watcher and the path search are adapted from X-Ray: see THIRD_PARTY_NOTICES.md.
"""

from __future__ import annotations

import math
import time
from collections.abc import Iterable, Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from spf._backend import get_backend
from spf.tasks import wait_for_event
from spf.types import PLAYER_FORM_ID, Vec3

BODY_NODES = {
    "head": "NPC Head [Head]",
    "chest": "NPC Spine2 [Spn2]",
    "pelvis": "NPC Pelvis [Pelv]",
    "left_hand": "NPC L Hand [LHnd]",
    "right_hand": "NPC R Hand [RHnd]",
    "left_foot": "NPC L Foot [Lft ]",
    "right_foot": "NPC R Foot [Rft ]",
}

_EYES_ABOVE = math.radians(27.0)


@dataclass(frozen=True, slots=True)
class AnimClip:
    """One animation file that plays on an actor now. Several play at once and are blended."""

    animation: str
    node: str
    time: float
    duration: float
    speed: float
    looping: bool
    finished: bool


@dataclass(frozen=True, slots=True)
class SoundSnapshot:
    """A sound of the world: `name` and `category` may be empty when the game keeps no names."""

    name: str
    category: str
    descriptor_id: int
    pos: Vec3
    distance: float
    volume: float
    duration: float
    age: float
    is_playing: bool
    file_hash: tuple[int, int] = (0, 0)  # for `find_sound_files`


@dataclass(frozen=True, slots=True)
class NavPath:
    """A way over the navmesh. When `reachable` is False, `points` lead to the nearest place."""

    reachable: bool
    points: tuple[Vec3, ...]
    note: str

    @property
    def length(self) -> float:
        steps = zip(self.points, self.points[1:], strict=False)
        return sum(
            ((a.x - b.x) ** 2 + (a.y - b.y) ** 2 + (a.z - b.z) ** 2) ** 0.5 for a, b in steps
        )


def get_active_clips(actor_id: int) -> list[AnimClip] | None:
    """Animation files that play on a loaded actor now, or None when the actor is not loaded.

    Tells what an actor really does after `play_animation`, and how far it has got.
    """
    raw = get_backend().get_active_clips(int(actor_id))
    return None if raw is None else [AnimClip(**item) for item in raw]


def get_node_positions(ref_id: int, names: Iterable[str] | None = None) -> dict[str, Vec3] | None:
    """World positions of parts of a loaded model, or None when it is not loaded.

    Without `names`: the main body parts, by the keys of `BODY_NODES`. Names may be those keys or
    names of nodes in the model. Nodes that the model does not have are left out.
    """
    if names is None:
        names = BODY_NODES
    elif isinstance(names, str):
        names = (names,)
    wanted = {str(n): BODY_NODES.get(str(n), str(n)) for n in names}
    raw = get_backend().get_node_positions(int(ref_id), list(dict.fromkeys(wanted.values())))
    if raw is None:
        return None
    return {key: Vec3.from_dict(raw[node]) for key, node in wanted.items() if node in raw}


def get_gaze(actor_id: int) -> Vec3 | None:
    """Direction the actor's face points to, as a vector of length 1, or None when not loaded."""
    nodes = get_node_positions(actor_id, ("head", "NPCEyeBone")) or {}
    head, eyes = nodes.get("head"), nodes.get("NPCEyeBone")
    if head is None or eyes is None:
        return None
    # The bone between the eyes lies 27 degrees above the middle of the head.
    flat = math.hypot(eyes.x - head.x, eyes.y - head.y) or 1.0
    pitch = math.atan2(eyes.z - head.z, flat) - _EYES_ABOVE
    x, y = (eyes.x - head.x) / flat, (eyes.y - head.y) / flat
    return Vec3(x * math.cos(pitch), y * math.cos(pitch), math.sin(pitch))


def get_recent_sounds(seconds: float = 5.0, radius: float = 0.0) -> list[SoundSnapshot] | None:
    """Sounds of the world that play now or started in the last `seconds`, oldest first.

    `radius` (0 = any) counts from the player. Sounds are noted only while somebody asks: the first
    call starts it (and hears nothing yet), it stops a minute after the last one. No music.
    """
    raw = get_backend().get_recent_sounds(float(seconds), float(radius))
    if raw is None:
        return None
    return [SoundSnapshot(**{**item, "pos": Vec3.from_dict(item["pos"])}) for item in raw]


def _point(place: int | Sequence[float] | Vec3) -> list[float] | None:
    if isinstance(place, Vec3):
        return [place.x, place.y, place.z]
    if isinstance(place, int):
        backend = get_backend()
        found: dict[str, Any] | None = (
            backend.get_player() if place == PLAYER_FORM_ID else backend.get_ref_details(place)
        )
        return _point(Vec3.from_dict(found.get("pos"))) if found else None
    x, y, z = place
    return [float(x), float(y), float(z)]


def find_path(
    start: int | Sequence[float] | Vec3, goal: int | Sequence[float] | Vec3
) -> NavPath | None:
    """Look for a way over the navmesh of the loaded area between two references or points.

    A rough check of whether an NPC can get there; the game's own route may differ. Locked doors
    and moved objects are not seen. None when a reference is unknown or the game did not answer.
    """
    a, b = _point(start), _point(goal)
    raw = get_backend().find_path(a, b) if a and b else None
    if raw is None:
        return None
    points = tuple(Vec3.from_dict(p) for p in raw["points"])
    return NavPath(bool(raw["reachable"]), points, str(raw["note"]))


def get_navmesh(
    center: int | Sequence[float] | Vec3 = PLAYER_FORM_ID, radius: float = 1500.0
) -> list[tuple[Vec3, Vec3, Vec3]] | None:
    """Walkable triangles of the loaded area around a reference or a point (6000 at most)."""
    middle = _point(center)
    raw = get_backend().get_navmesh(middle, float(radius)) if middle else None
    if raw is None:
        return None
    corners = [Vec3(*raw[i : i + 3]) for i in range(0, len(raw), 3)]
    return [(corners[i], corners[i + 1], corners[i + 2]) for i in range(0, len(corners), 3)]


RAY_LAYERS = {"sight": 41, "item": 40, "body": 30, "camera": 39, "projectile": 6}
"""What `cast_ray` can stand for: the numbers are collision layers of the game."""


@dataclass(frozen=True, slots=True)
class RayHit:
    """Where a ray ended. Not `hit`: the way is free, `pos` is its end."""

    hit: bool
    pos: Vec3
    normal: Vec3
    distance: float
    ref_id: int  # 0: the ground, or a thing that is no reference
    layer: int  # collision layer of what was hit, -1 for none

    def __bool__(self) -> bool:
        return self.hit


def cast_rays(
    rays: Iterable[tuple[int | Sequence[float] | Vec3, int | Sequence[float] | Vec3]],
    what: str | int = "sight",
) -> list[RayHit] | None:
    """What each straight way (start, end) meets first. All in one frame, so many cost as one.

    `what` goes along the way: "sight", "item" (also meets people and small things), "body" (a
    walking person), "camera", "projectile", or the number of a collision layer. The player is
    passed through. A FormID stands for its position, which is on the ground: for people give a
    point. None when the game did not answer or a reference is unknown.
    """
    layer = RAY_LAYERS[what] if isinstance(what, str) else int(what)
    ways = []
    for start, end in rays:
        a, b = _point(start), _point(end)
        if a is None or b is None:
            return None
        ways.append([*a, *b])
    raw = get_backend().cast_rays(ways, layer)
    if raw is None:
        return None
    points = ("pos", "normal")
    return [RayHit(**{**r, **{key: Vec3.from_dict(r[key]) for key in points}}) for r in raw]


def cast_ray(
    start: int | Sequence[float] | Vec3,
    end: int | Sequence[float] | Vec3,
    what: str | int = "sight",
) -> RayHit | None:
    """What a straight way meets first; see `cast_rays`."""
    found = cast_rays([(start, end)], what)
    return found[0] if found else None


def _picture_name(name: str) -> str:
    now = time.time()
    stamp = time.strftime("%Y%m%d_%H%M%S", time.localtime(now))
    return str(name) or f"{stamp}_{int(now * 1000) % 1000:03d}"


async def _saved(name: str, timeout: float) -> Path | None:
    ev = await wait_for_event(
        "screenshot_saved",
        predicate=lambda e: e.payload.get("name") == name,
        timeout=timeout,
        pause_in_menus=False,
    )
    return Path(ev.payload["path"]) if ev is not None and ev.payload.get("ok") else None


async def take_screenshot(
    name: str = "", max_width: int = 1280, *, window: bool = False
) -> Path | None:
    """Save what is on the game's screen as a JPEG and return its path, or None when it failed.

    The file goes to `SPF_Screenshots` next to the SKSE logs. `name` (Latin letters, digits, `_`,
    `-`) replaces an earlier picture of that name; without it the time is the name. `max_width=0`
    keeps the full size.

    The game's own menus are on it. `window=True` takes the window as the desktop shows it, also
    with what other plugins draw over the game; not in exclusive full screen.
    """
    name = _picture_name(name)
    if not get_backend().request_screenshot(name, max(0, int(max_width)), [], bool(window)):
        return None
    return await _saved(name, 10.0)


def keep_film(seconds: float = 60.0) -> None:
    """Record the game for so many seconds from now (600 at most), so that `take_film` can look
    back. 0 stops it. While the AI assistant works, it records by itself.
    """
    get_backend().keep_film(float(seconds))


async def take_film(
    name: str = "",
    seconds: float = 5.0,
    frames: int = 6,
    *,
    ahead: bool = False,
    zoom: float = 1.0,
    max_width: int = 1440,
) -> Path | None:
    """Several moments of the game on one JPEG, each with its time in seconds; None when it failed.

    What has just happened (6 seconds back at most, and only what `keep_film` has recorded), with
    times before 0. With `ahead` the `seconds` that come now (30 at most), from 0 on: that needs no
    `keep_film`. `frames` from 1 to 12, left to right and down.

    `zoom` (with `ahead`) shows the middle of the screen that many times larger. To judge an
    animation, hold the view on the actor with `player.focus` meanwhile.
    """
    name = _picture_name(name)
    if not get_backend().request_film(
        name, float(seconds), int(frames), bool(ahead), float(zoom), int(max_width)
    ):
        return None
    return await _saved(name, 10.0 + (float(seconds) if ahead else 0.0))
