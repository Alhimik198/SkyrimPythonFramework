"""Reversible NPC control: packages, movement, combat decisions, sneaking, voice, home, values.

Everything set here belongs to the calling module and is put back by ``release_npc`` or, on its
own, when the module is unloaded, reloaded, disabled or deleted, and when a save is loaded.
After ``game_loaded`` a script sets its overrides again if it still wants them.

Techniques adapted from PKID, Horde and APMF: see THIRD_PARTY_NOTICES.md.
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass
from typing import Any

from spf._backend import get_backend, get_current_owner
from spf.types import FormSnapshot, Vec3

_FACETS = {
    "package": 1 << 0,
    "packages": 1 << 1,
    "movement": 1 << 2,
    "target": 1 << 3,
    "combat": 1 << 4,
    "actions": 1 << 5,
    "sneak": 1 << 6,
    "voice": 1 << 7,
    "home": 1 << 8,
    "values": 1 << 9,
}
_ALL_FACETS = (1 << 10) - 1

_ACTIONS = {
    "melee": 1 << 0,
    "ranged": 1 << 1,
    "spell": 1 << 2,
    "shout": 1 << 3,
    "block": 1 << 4,
    "potion": 1 << 5,
    "flight": 1 << 6,
}

_REPLACE, _INSERT, _REMOVE = 0, 1, 2


def _mask(names: Iterable[str], table: Mapping[str, int], what: str) -> int:
    mask = 0
    for name in names:
        bit = table.get(str(name).lower())
        if bit is None:
            raise ValueError(f"unknown {what} {name!r}; expected one of {', '.join(table)}")
        mask |= bit
    return mask


def _names(mask: int) -> tuple[str, ...]:
    return tuple(name for name, bit in _FACETS.items() if mask & bit)


def _owner() -> str:
    return get_current_owner() or ""


@dataclass(frozen=True, slots=True)
class NpcAiState:
    """What an NPC's AI is doing now, and which controls SPF holds on it."""

    form_id: int
    package: FormSnapshot | None
    package_type: int
    procedure_index: int
    in_combat: bool
    is_fleeing: bool
    is_sneaking: bool
    combat_target_id: int
    combat_target_ids: tuple[int, ...]
    controls: tuple[str, ...]
    # The scene the NPC takes part in (a bard's song, a quest scene), 0 = none. While it plays,
    # the NPC ignores orders.
    scene_id: int = 0
    # What the package does: "sandbox", "sit", "sleep", "follow", "guard", "travel", "escort"...
    activity: str = "none"
    # More than everyday life: it goes somewhere, escorts, talks, flees. Better leave it alone.
    busy: bool = False

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> NpcAiState:
        package = data.get("package")
        return cls(
            form_id=int(data.get("form_id", 0)),
            package=FormSnapshot.from_dict(package) if package else None,
            package_type=int(data.get("package_type", -1)),
            procedure_index=int(data.get("procedure_index", -1)),
            in_combat=bool(data.get("in_combat", False)),
            is_fleeing=bool(data.get("is_fleeing", False)),
            is_sneaking=bool(data.get("is_sneaking", False)),
            combat_target_id=int(data.get("combat_target_id", 0)),
            combat_target_ids=tuple(int(i) for i in data.get("combat_target_ids", ())),
            controls=_names(int(data.get("controls", 0))),
            scene_id=int(data.get("scene_id", 0)),
            activity=str(data.get("activity", "none")),
            busy=bool(data.get("busy", False)),
        )


def npc_control_support() -> tuple[str, ...]:
    """Return the control names that work on the running game version."""
    return _names(int(get_backend().npc_control_support()))


def get_npc_ai_state(actor_id: int) -> NpcAiState | None:
    """Return the current package, combat targets, sneaking and active SPF controls of an NPC."""
    raw = get_backend().npc_ai_state(int(actor_id))
    return NpcAiState.from_dict(raw) if raw is not None else None


def get_npc_packages(actor_id: int) -> list[FormSnapshot] | None:
    """Return the AI package list of the NPC's base record, highest priority first."""
    raw = get_backend().npc_packages(int(actor_id))
    return [FormSnapshot.from_dict(p) for p in raw] if raw is not None else None


def override_package(actor_id: int, package_id: int) -> bool:
    """Make this one NPC run `package_id` ahead of its own list, until released (`"package"`)."""
    return bool(get_backend().npc_override_package(int(actor_id), int(package_id), _owner()))


def _place(place: int | Vec3 | Sequence[float] | None) -> tuple[int, list[float] | None]:
    if place is None:
        return 0, None
    if isinstance(place, int):
        if place <= 0:
            raise ValueError("a place must be a reference or cell FormID, or a point (x, y, z)")
        return int(place), None
    if isinstance(place, Vec3):
        return 0, [place.x, place.y, place.z]
    point = [float(v) for v in place]
    if len(point) != 3:
        raise ValueError("a point needs three coordinates: (x, y, z)")
    return 0, point


def travel_to(
    actor_id: int,
    destination: int | Vec3 | Sequence[float],
    radius: float = 96.0,
    speed: int = 0,
    *,
    stay: bool = False,
    stop_on_combat: bool = True,
    timeout: float = 0.0,
) -> bool:
    """Send an NPC to a reference, a cell or a point `(x, y, z)`; ends with `npc_travel_end`.

    `speed` is one of the `TRAVEL_*` constants. On arrival the NPC returns to its own schedule,
    or waits there until released (`"package"`) with `stay=True`.
    """
    form_id, point = _place(destination)
    if not form_id and point is None:
        raise ValueError("travel_to needs a destination")
    return bool(
        get_backend().npc_travel(
            int(actor_id),
            form_id,
            point,
            float(radius),
            max(0, min(int(speed), 3)),
            bool(stay),
            bool(stop_on_combat),
            float(timeout),
            _owner(),
        )
    )


def use_furniture(
    actor_id: int, furniture_id: int, *, stop_on_combat: bool = True, timeout: float = 0.0
) -> bool:
    """Make an NPC walk to a chair, bed or workbench and use it until released (`"package"`).

    Ends with `npc_travel_end` like `travel_to`; `"arrived"` means the NPC sits, lies or works.
    """
    return bool(
        get_backend().npc_use_furniture(
            int(actor_id), int(furniture_id), bool(stop_on_combat), float(timeout), _owner()
        )
    )


def follow_actor(
    actor_id: int, target_id: int, min_distance: float = 128.0, max_distance: float = 256.0
) -> bool:
    """Make an NPC follow an actor the way followers do, until released (`"package"`)."""
    return bool(
        get_backend().npc_follow(
            int(actor_id), int(target_id), float(min_distance), float(max_distance), _owner()
        )
    )


def use_magic(actor_id: int, spell_id: int, target_id: int = 0, seconds: float = 0.0) -> bool:
    """Let an NPC cast a spell with its hands, again and again until released (`"package"`).

    `spell_id` may be a shout as well. `target_id` is a reference, by default the NPC itself.
    A spell that is held, such as flames, is held for `seconds`. Each cast raises the event
    `spell_cast`. `cast_spell` applies a spell at once and without a gesture.
    """
    return bool(
        get_backend().npc_use_magic(
            int(actor_id), int(spell_id), int(target_id), float(seconds), _owner()
        )
    )


def use_weapon(
    actor_id: int,
    target_id: int,
    *,
    ranged: bool = False,
    damage: bool = False,
    pause: float = 1.0,
) -> bool:
    """Let an NPC strike or shoot at a target until released (`"package"`), without a fight.

    It uses a weapon of that kind from its inventory: a bow needs arrows. `target_id` is any
    reference, an actor or a practice dummy. Nobody is hurt unless `damage`. `pause` is the time
    between barrages in seconds.
    """
    return bool(
        get_backend().npc_use_weapon(
            int(actor_id), int(target_id), bool(ranged), bool(damage), float(pause), _owner()
        )
    )


def wander(
    actor_id: int, around: int | Sequence[float] | None = None, radius: float = 512.0
) -> bool:
    """Let an NPC live around a place (walk, sit, eat, talk) until released (`"package"`).

    `around` is a reference, a cell or a point `(x, y, z)`; by default, where the NPC stands.
    """
    form_id, point = _place(around)
    return bool(get_backend().npc_wander(int(actor_id), form_id, point, float(radius), _owner()))


def _edit(actor_id: int, mode: int, package_ids: Iterable[int], index: int = 0) -> bool:
    ids = [int(p) for p in package_ids]
    return bool(get_backend().npc_edit_packages(int(actor_id), mode, ids, int(index), _owner()))


def set_npc_packages(actor_id: int, package_ids: Iterable[int]) -> bool:
    """Replace the base NPC's package list (index 0 runs first); affects every copy of the NPC."""
    return _edit(actor_id, _REPLACE, package_ids)


def insert_npc_package(actor_id: int, package_id: int, index: int = 0) -> bool:
    """Insert a package into the base NPC's list, or move it there; `index=-1` appends."""
    return _edit(actor_id, _INSERT, [package_id], index)


def remove_npc_package(actor_id: int, package_id: int) -> bool:
    """Remove a package from the base NPC's list."""
    return _edit(actor_id, _REMOVE, [package_id])


def hold_position(actor_id: int) -> bool:
    """Make a loaded NPC stand still, without freezing its AI, until released (`"movement"`)."""
    return bool(get_backend().npc_hold_position(int(actor_id), _owner()))


def turn_to(actor_id: int, target: int | Sequence[float]) -> bool:
    """Turn a loaded NPC to face a reference or a point, then hold the position.

    Takes up to a second or two and ends with the event `npc_turn_end`: `actor_id`, `result`
    (`"done"`, `"timeout"`, `"lost"`, `"cancelled"`, `"refused"`), `degrees_left`. Release with
    `"movement"`.
    """
    form_id, point = _place(target)
    x, y = (point[0], point[1]) if point else (0.0, 0.0)
    return bool(get_backend().npc_turn_to(int(actor_id), form_id, x, y, _owner()))


def follow_with_offset(
    actor_id: int,
    target_id: int,
    x: float = 0.0,
    y: float = -150.0,
    z: float = 0.0,
    *,
    catch_up_radius: float = 20.0,
    follow_radius: float = 5.0,
) -> bool:
    """Keep a loaded NPC at an offset from a target (Papyrus `KeepOffsetFromActor`).

    The NPC walks straight at its place and does not go around obstacles: bring it near first and
    use it in the open. `follow_actor` finds its way indoors.
    """
    return bool(
        get_backend().npc_follow_with_offset(
            int(actor_id),
            int(target_id),
            float(x),
            float(y),
            float(z),
            float(catch_up_radius),
            float(follow_radius),
            _owner(),
        )
    )


def pin_combat_target(actor_id: int, target_id: int) -> bool:
    """Make an NPC fight `target_id` and keep choosing it while it is a valid combat target."""
    return bool(get_backend().npc_pin_combat_target(int(actor_id), int(target_id), _owner()))


def block_combat(actor_id: int, seconds: float = 10.0, *, stop_current: bool = True) -> bool:
    """Refuse every combat start of an NPC for `seconds`; by default also end its current fight."""
    return bool(
        get_backend().npc_block_combat(int(actor_id), float(seconds), bool(stop_current), _owner())
    )


def deny_combat_actions(actor_id: int, *actions: str) -> bool:
    """Forbid combat actions: melee, ranged, spell, shout, block, potion, flight.

    A new call replaces the previous set. Release with `release_npc(actor_id, "actions")`.
    """
    if not actions:
        raise ValueError(f"name at least one action: {', '.join(_ACTIONS)}")
    mask = _mask(actions, _ACTIONS, "combat action")
    return bool(get_backend().npc_deny_combat_actions(int(actor_id), mask, _owner()))


def force_sneak(actor_id: int) -> bool:
    """Make an NPC sneak, in and out of combat, until released (`"sneak"`)."""
    return bool(get_backend().npc_force_sneak(int(actor_id), _owner()))


def set_voice_type(actor_id: int, voice_type_id: int) -> bool:
    """Change the voice type of the base NPC; affects every copy of the NPC."""
    return bool(get_backend().npc_set_voice_type(int(actor_id), int(voice_type_id), _owner()))


def set_npc_home(actor_id: int, ref_id: int) -> bool:
    """Move the "editor location" that home packages (sandbox, sleep) use to a reference's place."""
    return bool(get_backend().npc_set_home(int(actor_id), int(ref_id), _owner()))


def override_actor_values(actor_id: int, values: Mapping[str, float]) -> bool:
    """Set actor values, e.g. `{"Aggression": 0, "SpeedMult": 130}`, until released (`"values"`)."""
    backend, owner = get_backend(), _owner()
    results = [
        bool(backend.npc_override_actor_value(int(actor_id), str(name), float(value), owner))
        for name, value in values.items()
    ]
    return bool(results) and all(results)


def release_npc(actor_id: int, *controls: str, force: bool = False) -> bool:
    """Put back the named controls of an NPC, or all of them when none is named.

    Only what this module holds; `force=True` also drops the controls of other modules.
    """
    mask = _mask(controls, _FACETS, "control") if controls else _ALL_FACETS
    return bool(get_backend().npc_release(int(actor_id), mask, _owner(), bool(force)))
