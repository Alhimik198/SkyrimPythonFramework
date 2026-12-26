"""Part of spf.player. Keeping the view on something, what lies ahead, and marks for pictures."""

from __future__ import annotations

import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend
from spf._player_sight import _KINDS, find
from spf._player_ui import _wait
from spf.api import get_camera, get_references_in_range
from spf.observe import RayHit, cast_ray
from spf.types import PLAYER_FORM_ID, Vec3


def keep_looking(target: int | str, seconds: float = 0.0, *, glide: float = 0.1) -> bool:
    """Keep the view on a reference while it and the player move, for `seconds` (0 = until
    `stop_looking`, ten minutes at most). It lets go when the target is unloaded.

    `look`, `look_at` and `go` still turn the view; half a second after them it comes back.
    """
    if isinstance(target, str):
        target = find(target)
    return bool(target) and bool(
        get_backend().player_hold_look(int(target), float(glide), max(0.0, float(seconds)))
    )


def stop_looking() -> None:
    """Let go of what `keep_looking` holds. The view stays where it is."""
    get_backend().player_hold_look(0, 0.1, 0.0)


def looking_at() -> int:
    """FormID of what `keep_looking` holds, or 0."""
    return int(get_backend().player_held_look())


@contextmanager
def focus(target: int | str, *, glide: float = 0.1) -> Iterator[bool]:
    """Keep the view on a reference inside the block, then return to what was held before it."""
    before = looking_at()
    held = keep_looking(target, glide=glide)
    try:
        yield held
    finally:
        if before:
            keep_looking(before)
        else:
            stop_looking()


def ahead(distance: float = 1000.0, what: str = "sight") -> RayHit | None:
    """The first thing in the middle of the view, as `spf.cast_ray` tells it. None: no answer."""
    camera = get_camera()
    if camera is None:
        return None
    a, way = camera.pos, camera.forward
    end = Vec3(a.x + way.x * distance, a.y + way.y * distance, a.z + way.z * distance)
    return cast_ray(a, end, what)


@dataclass(frozen=True, slots=True)
class Mark:
    """A thing on the player's screen. `x` and `y` go from 0 to 1 from the top left corner."""

    number: int
    form_id: int
    name: str
    kind: str
    x: float
    y: float
    distance: float
    visible: bool
    behind: int  # FormID of what hides it, if that is a reference

    def __str__(self) -> str:
        hidden = "" if self.visible else ", hidden"
        place = f"{self.x:.2f} {self.y:.2f}"
        return f"{self.number}. {self.kind} {self.name} 0x{self.form_id:X}: {place}, " + (
            f"{self.distance:.0f}{hidden}"
        )


def marks(radius: float = 2000.0, *, limit: int = 30, hidden: bool = False) -> list[Mark]:
    """People and things on the screen with their places on it, nearest first.

    Only what is really seen, unless `hidden`. Together with `spf.take_screenshot` it tells what
    is on the picture.
    """
    people = get_references_in_range(PLAYER_FORM_ID, radius, 64, actors_only=True) or []
    things = (
        get_references_in_range(PLAYER_FORM_ID, radius, 256, base_form_types=list(_KINDS)) or []
    )
    known = {r.form_id: r for r in (*people, *things) if r.name and not r.is_disabled}
    known.pop(PLAYER_FORM_ID, None)
    raw = get_backend().player_marks(list(known)) or []
    seen = [m for m in raw if m["on_screen"] and (hidden or m["visible"])]
    out = []
    for number, m in enumerate(sorted(seen, key=lambda m: m["distance"])[:limit], 1):
        ref = known[m["ref_id"]]
        kind = "person" if ref.is_actor else _KINDS.get(ref.base_form_type, "other")
        out.append(
            Mark(
                number,
                ref.form_id,
                ref.name,
                kind,
                m["x"],
                m["y"],
                m["distance"],
                m["visible"],
                m["behind"],
            )
        )
    return out


async def until(condition: Callable[[], Any], timeout: float = 5.0, *, every: float = 0.05) -> Any:
    """Wait until `condition()` gives something true and return it; the last value on `timeout`.

    Also counts while a menu pauses the game. Better than a sleep of a guessed length.
    """
    end = time.monotonic() + timeout
    while not (value := condition()) and time.monotonic() < end:
        await _wait(every)
    return value
