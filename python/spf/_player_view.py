"""Part of spf.player. Keeping the view on something, what lies ahead, and marks for pictures."""

from __future__ import annotations

import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend, get_current_owner
from spf._player_sight import _KINDS, find
from spf._player_ui import _wait
from spf.api import get_camera, get_references_in_range
from spf.observe import RayHit, cast_ray
from spf.types import PLAYER_FORM_ID, Vec3


@dataclass(eq=False, slots=True)
class _Hold:
    """One script's wish to keep the view on something. The last one wins."""

    owner: str | None
    target: int
    glide: float
    until: float


_holds: list[_Hold] = []
_LONGEST = 600.0  # as long as the native side holds the view


def _hold(target: int, glide: float, seconds: float = 0.0) -> _Hold | None:
    if not looking_at():
        _holds.clear()  # the game has let go: nothing to come back to
    seconds = max(0.0, float(seconds))
    if not get_backend().player_hold_look(int(target), float(glide), seconds):
        return None
    until = time.monotonic() + (seconds or _LONGEST)
    _holds.append(hold := _Hold(get_current_owner(), int(target), float(glide), until))
    return hold


def _drop(gone: list[_Hold]) -> None:
    """Forget wishes, and go back to the last one that is left."""
    if not gone:
        return
    top = _holds[-1] if _holds else None
    now = time.monotonic()
    _holds[:] = [h for h in _holds if h not in gone and h.until > now]
    if top in gone:
        if _holds:
            left = _holds[-1]
            get_backend().player_hold_look(left.target, left.glide, left.until - now)
        else:
            get_backend().player_hold_look(0, 0.1, 0.0)


def release_owner(owner: str | None = None) -> None:
    """Let go of the view for a module, or for everybody."""
    if looking_at():
        _drop([h for h in _holds if owner is None or h.owner == owner])
    if owner is None:
        _holds.clear()


def keep_looking(target: int | str, seconds: float = 0.0, *, glide: float = 0.1) -> bool:
    """Keep the view on a reference while it and the player move, for `seconds` (0 = until
    `stop_looking`, ten minutes at most). It lets go when the target is unloaded.

    `look`, `look_at` and `go` still turn the view; half a second after them it comes back. The
    view is let go when the module is unloaded and when a save is loaded.
    """
    if isinstance(target, str):
        target = find(target)
    return bool(target) and _hold(target, glide, seconds) is not None


def stop_looking() -> None:
    """Let go of what `keep_looking` holds. The view stays where it is."""
    _holds.clear()
    get_backend().player_hold_look(0, 0.1, 0.0)


def looking_at() -> int:
    """FormID of what `keep_looking` holds, or 0."""
    return int(get_backend().player_held_look())


@contextmanager
def focus(target: int | str, *, glide: float = 0.1) -> Iterator[bool]:
    """Keep the view on a reference inside the block, then return to what was held before it."""
    if isinstance(target, str):
        target = find(target)
    hold = _hold(target, glide) if target else None
    try:
        yield hold is not None
    finally:
        if hold in _holds:
            _drop([hold])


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
