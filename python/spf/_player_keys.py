"""Part of spf.player. Keys the way the player presses them."""

from __future__ import annotations

from collections.abc import Iterator
from contextlib import contextmanager

from spf._backend import get_backend, get_current_owner
from spf._player_ui import _wait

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

# -- Keys and the view -----------------------------------------------------------------------


def key_of(control: str | int) -> int:
    """Code of the key bound to a control now (`KEYS` or the game's own name), or 0."""
    if isinstance(control, int):
        return control
    name = KEYS.get(control.casefold(), control)
    return int(get_backend().player_control_key(name))


class _Grip:
    """One script's finger on a key."""

    __slots__ = ("key", "owner")

    def __init__(self, key: int) -> None:
        self.key, self.owner = key, get_current_owner()


_grips: list[_Grip] = []


def _grab(key: int) -> _Grip:
    grip = _Grip(key)
    _grips.append(grip)  # first: whatever interrupts us now, the key can be found and released
    get_backend().player_hold_key(key, True)
    return grip


def _let_up(grip: _Grip) -> None:
    """The key goes up when nobody else holds it."""
    if grip in _grips:
        _grips.remove(grip)
        if all(g.key != grip.key for g in _grips):
            get_backend().player_hold_key(grip.key, False)


def release_owner(owner: str | None = None) -> None:
    """Let up the keys a module holds, or all of them."""
    for grip in [g for g in _grips if owner is None or g.owner == owner]:
        _let_up(grip)


@contextmanager
def holding(control: str | int) -> Iterator[None]:
    """Hold a key inside the block. It is released however the block ends."""
    key = key_of(control)
    if not key:
        raise ValueError(f"no key is bound to {control!r}")
    grip = _grab(key)
    try:
        yield
    finally:
        _let_up(grip)


async def press(control: str | int, seconds: float = 0.0) -> bool:
    """Press a key, by control or by key code. False when no key is bound to the control."""
    key = key_of(control)
    if not key:
        return False
    if seconds <= 0.0:
        _let_up(_grab(key))
        await _wait(0.1)
    else:
        with holding(key):
            await _wait(seconds)
    return True
