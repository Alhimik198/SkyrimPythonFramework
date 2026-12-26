"""Facts about people and the world that many scripts need; settings and saves of the game."""

from __future__ import annotations

from dataclasses import dataclass

from spf import _undo
from spf._backend import get_backend

__all__ = [
    "Relation",
    "Vendor",
    "get_combat_allies",
    "get_game_setting",
    "get_ground_height",
    "get_ini_setting",
    "get_relations",
    "get_vendor",
    "list_vendors",
    "load_game",
    "run_console",
    "save_game",
    "set_game_setting",
    "vendor_takes",
]


@dataclass(frozen=True, slots=True)
class Relation:
    """A bond between two people. `base_form_id` is the base form of the other one.

    `kind` is what the other one is to the person asked about, in the language of the game
    ("wife", "brother"), or "" for mere friends and foes. `rank` is from 4 (lover) to -4 (enemy).
    """

    base_form_id: int
    kind: str
    is_family: bool
    rank: int


@dataclass(frozen=True, slots=True)
class Vendor:
    """What a merchant trades with: the chest with the goods and the hours of the shop."""

    faction_form_id: int
    chest_id: int
    opens: int
    closes: int
    buys_stolen: bool
    chest_cell_id: int = 0  # where the goods are kept: the shop itself, as a rule

    def is_open(self, hour: float) -> bool:
        if self.opens == self.closes:
            return True
        if self.opens < self.closes:
            return self.opens <= hour < self.closes
        return hour >= self.opens or hour < self.closes


def get_relations(actor_id: int) -> list[Relation] | None:
    """Family, friends and foes of an NPC as the plugins have them. `None`: no answer."""
    raw = get_backend().get_relations(int(actor_id))
    return None if raw is None else [Relation(**item) for item in raw]


def get_vendor(actor_id: int) -> Vendor | None:
    """The shop of an NPC, or `None` when they do not trade."""
    raw = get_backend().get_vendor(int(actor_id))
    return None if raw is None else Vendor(**raw)


def list_vendors() -> list[Vendor]:
    """All shops of the game, loaded or not. Read it once: it goes through every faction."""
    return [Vendor(**one) for one in get_backend().list_vendors() or ()]


def vendor_takes(faction_form_id: int, item_id: int) -> bool:
    """Whether a merchant of this faction trades in such things: a smith does not take potions."""
    return bool(get_backend().vendor_takes(int(faction_form_id), int(item_id)))


def get_combat_allies(actor_id: int) -> list[int]:
    """Those who fight on the side of this actor now. Empty outside of a fight."""
    return [int(i) for i in get_backend().get_combat_group(int(actor_id)) or ()]


def get_ground_height(x: float, y: float, z: float = 0.0) -> float | None:
    """Height of the land outdoors at a point, or `None` indoors and where nothing is loaded."""
    height = get_backend().get_ground_height(float(x), float(y), float(z))
    return None if height is None else float(height)


def get_game_setting(name: str) -> bool | float | str | None:
    """A setting of the game (GMST), like "fJumpHeightMin". `None` when there is none."""
    return get_backend().get_setting(str(name), False)


def set_game_setting(name: str, value: bool | float) -> bool:
    """Change a number or a switch of the game, for everybody and in every save. The old value comes
    back when your module is unloaded."""
    name, before = str(name), get_game_setting(name)
    if before is None or isinstance(before, str):
        return False
    key = ("game setting", name)
    _undo.remember(key, lambda: get_backend().set_game_setting(name, float(before)), session=False)
    return bool(get_backend().set_game_setting(name, float(value)))


def get_ini_setting(name: str) -> bool | float | str | None:
    """A setting of Skyrim.ini or SkyrimPrefs.ini with its section: "sLanguage:General"."""
    return get_backend().get_setting(str(name), True)


def save_game(name: str) -> bool:
    """Write a save with this name."""
    return bool(get_backend().save_game(str(name)))


def load_game(name: str) -> bool:
    """Load a save by name, without ".ess". Works in the game, not in the main menu."""
    return bool(get_backend().load_game(str(name)))


def run_console(command: str, target_id: int = 0) -> bool:
    """Run a command of the console, for `target_id` if given. True means it was given to the game,
    which does not tell whether it understood."""
    return bool(get_backend().run_console(str(command), int(target_id)))
