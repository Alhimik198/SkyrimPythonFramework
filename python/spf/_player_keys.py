"""Part of spf.player. Keys the way the player presses them."""

from __future__ import annotations

from collections.abc import Iterator
from contextlib import contextmanager

from spf._backend import get_backend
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

_MOUSE = {"Right Attack/Block": 256, "Left Attack/Block": 257}


# -- Keys and the view -----------------------------------------------------------------------


def key_of(control: str | int) -> int:
    """Code of the key bound to a control now (`KEYS` or the game's own name), or 0."""
    if isinstance(control, int):
        return control
    name = KEYS.get(control.casefold(), control)
    code = int(get_backend().player_control_key(name))
    return code if code != 255 else _MOUSE.get(name, 0)  # 255: not on the keyboard


def _hold(key: int, down: bool) -> None:
    get_backend().player_hold_key(key, down)


@contextmanager
def holding(control: str | int) -> Iterator[None]:
    """Hold a key inside the block. It is released however the block ends."""
    key = key_of(control)
    if not key:
        raise ValueError(f"no key is bound to {control!r}")
    _hold(key, True)
    try:
        yield
    finally:
        _hold(key, False)


async def press(control: str | int, seconds: float = 0.0) -> bool:
    """Press a key, by control or by key code. False when no key is bound to the control."""
    key = key_of(control)
    if not key:
        return False
    if seconds <= 0.0:
        _hold(key, True)
        _hold(key, False)
        await _wait(0.1)
    else:
        with holding(key):
            await _wait(seconds)
    return True
