"""Animation events, commands written into animations, and animation sequences.

Bus names used here: ``anim:<tag>``, ``anim:<tag>@<HEXID>``, ``anim:*@<HEXID>`` and
``animcmd:<name>``. The native side forwards only what somebody is subscribed to.

Hook point adapted from Payload Interpreter: see THIRD_PARTY_NOTICES.md.
"""

from __future__ import annotations

from collections.abc import Awaitable, Callable, Iterable, Sequence
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

from spf._backend import game_data_dir, get_backend
from spf.api import get_actor, get_actor_extended
from spf.events import EventHandler, bus, on
from spf.tasks import sleep, wait_for_event
from spf.types import EventContext

# actor -> token of the sequence that owns the actor's animation now
_running: dict[int, object] = {}
# actor -> the last event name played on it: animations of mods end in a way of their own
_last: dict[int, str] = {}


def _bus_name(event_name: str, actor_id: int | None) -> str:
    tag = str(event_name).strip().lower()
    if not tag:
        raise ValueError("an animation event needs a name")
    if actor_id is None:
        if tag == "*":
            raise ValueError(
                '"*" (every event) needs actor_id: all events of all actors are too many'
            )
        return f"anim:{tag}"
    if int(actor_id) <= 0:
        raise ValueError("actor_id must be a FormID")
    # Upper-case hex, exactly as AnimationEvents.cpp names the event: the bus compares names as is.
    return f"anim:{tag}@{int(actor_id):X}"


def on_animation_event(
    event_names: str | Iterable[str],
    *,
    actor_id: int | None = None,
    priority: int = 0,
    owner: str | None = None,
    throttle_sec: float = 0.0,
) -> Callable[[EventHandler], EventHandler]:
    """Call a handler when an animation reaches an event, e.g. `weaponSwing` or `FootLeft`.

    `event_names` is one name or several (any case); `actor_id` limits it to one actor, and only
    then may the name be `"*"`. Payload: `actor_id`, `event`, `payload`, `actor_is_player`.
    """
    names = [event_names] if isinstance(event_names, str) else list(event_names)
    keys = list(dict.fromkeys(_bus_name(name, actor_id) for name in names))
    if not keys:
        raise ValueError("name at least one animation event")

    def _decorator(fn: EventHandler) -> EventHandler:
        for key in keys:
            on(key, priority=priority, owner=owner, throttle_sec=throttle_sec)(fn)
        return fn

    return _decorator


def on_animation_command(
    name: str, *, priority: int = 0, owner: str | None = None, throttle_sec: float = 0.0
) -> Callable[[EventHandler], EventHandler]:
    """Call a handler for the annotation `<event>.@SPF|<name>|arg|arg` in any actor's animation.

    Payload: the fields of `on_animation_event` plus `command` and `args` (a list of strings).
    """
    key = str(name).strip().lower()
    if not key or "|" in key:
        raise ValueError(f"bad animation command name {name!r}")
    return on(f"animcmd:{key}", priority=priority, owner=owner, throttle_sec=throttle_sec)


def wait_for_animation_event(
    actor_id: int, event_name: str, timeout: float | None = 5.0
) -> Awaitable[EventContext | None]:
    """Suspend an async task until the actor's animation reaches an event; `None` on timeout."""
    return wait_for_event(_bus_name(event_name, actor_id), timeout=timeout)


_ENDINGS = frozenset({"IdleStop", "IdleChairExitStart", "OffsetStop", "IdleForceDefaultState"})


def play_animation(actor_id: int, animation: str | int, target_id: int = 0) -> bool | None:
    """Play an animation event (`str`) or an idle form (FormID) and tell if the actor took it.

    Unlike `send_animation_event` and `play_idle` it waits for the game's answer: `False` when
    the actor refused (e.g. sits), is dead or not loaded; `None` when the game did not answer.
    """
    event, idle = ("", int(animation)) if isinstance(animation, int) else (str(animation), 0)
    if not event and idle <= 0:
        raise ValueError("animation must be an event name or an idle FormID")
    result = get_backend().play_animation(int(actor_id), event, idle, int(target_id))
    if result and event not in _ENDINGS:
        _last.pop(int(actor_id), None)
        _last[int(actor_id)] = event
        if len(_last) > 256:
            del _last[next(iter(_last))]
    return None if result is None else bool(result)


def play_any_animation(
    actor_id: int, *animations: str | int, target_id: int = 0
) -> str | int | None:
    """Play the first of several animations the actor takes; return that one, or None.

    Put animations of mods first and a vanilla one last: the game refuses names it does not know.
    A busy or seated actor refuses known ones too.
    """
    if not animations:
        raise ValueError("name at least one animation")
    for animation in animations:
        if play_animation(actor_id, animation, target_id) is True:
            return animation
    return None


@dataclass(frozen=True, slots=True)
class ModAnimation:
    """An animation a mod adds under a name of its own, for `play_animation`.

    `kind` is the FNIS type: `b` basic, `o` with an object in hand, `s` a sequence and `+` its next
    parts, `fu` for furniture, `ofa` arms only, `pa` and `km` paired. `ready` is False when Nemesis,
    Pandora or FNIS was not run with the mod: the game does not know the name then.
    """

    name: str
    file: str
    mod: str
    kind: str
    looping: bool
    objects: tuple[str, ...]
    ready: bool


_KINDS = frozenset({"b", "o", "s", "so", "+", "fu", "fuo", "ofa", "pa", "km", "ch"})


def _read_list(path: Path) -> list[tuple[str, str, str, bool, tuple[str, ...]]]:
    """The lines `<type> [-options] <event> <file> [objects]` of a FNIS list."""
    found = []
    for line in path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        kind, *words = line.split() or [""]
        if kind.lower() not in _KINDS:
            continue
        options: list[str] = []
        if words and words[0].startswith("-"):
            options = words.pop(0)[1:].split(",")
        if len(words) >= 2:
            looping = "a" not in options
            found.append((words[0], words[1], kind.lower(), looping, tuple(words[2:])))
    return found


def _lists(root: Path) -> list[Path]:
    return [
        path
        for path in sorted((root / "animations").glob("*/*.txt"))
        if path.name.lower().startswith(("fnis_", "nemesis_"))
        and path.name.lower().endswith("_list.txt")
    ]


def list_mod_animations(search: str = "", *, actors: str = "character") -> list[ModAnimation]:
    """List the animations installed mods add under names of their own (Nemesis, Pandora, FNIS).

    `search` is a part of the name or of the mod's folder, any case. `actors` is the folder in
    `meshes/actors`, e.g. `canine`. Reads files: call it once and keep the answer. Replacements by
    Open Animation Replacer are not listed: they play under the vanilla names.
    """
    folder = Path(actors)
    if not actors or folder.is_absolute() or ".." in folder.parts:
        raise ValueError(f"bad actors folder {actors!r}")
    root = game_data_dir() / "meshes" / "actors" / folder
    lists = _lists(root)
    if not lists:
        return []
    # The behaviour the game loads first names the behaviours of mods, or their events directly.
    known = b"\0".join(
        path.read_bytes().lower()
        for path in sorted((root / "behaviors").glob("*.hkx"))
        if not path.name.lower().startswith("fnis_")
    )
    wanted = search.lower()
    out = []
    for path in lists:
        mod = path.parent.name
        behaviour = path.name[: -len("_list.txt")].lower() + "_behavior"
        linked = behaviour.encode() in known
        for name, file, kind, looping, objects in _read_list(path):
            if wanted in name.lower() or wanted in mod.lower():
                ready = linked or b"\0" + name.lower().encode() + b"\0" in known
                out.append(ModAnimation(name, file, mod, kind, looping, objects, ready))
    return out


@lru_cache(maxsize=2)
def _mod_kinds(data: Path) -> dict[str, str]:
    """Name of an animation of a mod, in lower case -> its kind. `data` only keys the cache."""
    lists = _lists(data / "meshes" / "actors" / "character")  # without the heavy behaviour files
    return {name.lower(): kind for path in lists for name, _, kind, *_ in _read_list(path)}


def _in_furniture(actor: int) -> bool:
    # A place to lean on or to read a note is furniture too, but does not hold who stands there.
    state, ext = get_actor(actor), get_actor_extended(actor)
    seated = state is None or state.sit_sleep_state != 0
    return seated and ext is not None and ext.occupied_furniture_ref_id != 0


def stop_animation(actor_id: int) -> bool:
    """End the lasting animation of an actor, whatever its kind; True if the actor obeyed.

    Looping idles answer to `IdleStop`, kneeling, lying and cowering ones to another event; getting
    up from those takes 1 to 4 seconds. False while the actor is still getting into the pose (up to
    3 seconds): ask again. An actor in a chair or a bed stays there. Animations of mods are ended
    too, when they were started from a script.
    """
    actor = int(actor_id)
    if play_animation(actor, "IdleStop") is True:
        _last.pop(actor, None)
        return True
    if _in_furniture(actor):
        return False
    if kind := _mod_kinds(game_data_dir()).get(_last.get(actor, "").lower(), ""):
        ending = "OffsetStop" if kind == "ofa" else "IdleForceDefaultState"
        if play_animation(actor, ending) is True:
            del _last[actor]
            return True
    return play_animation(actor, "IdleChairExitStart") is True


@dataclass(frozen=True, slots=True)
class AnimStep:
    """One step of `play_sequence`.

    `play` is an animation event name or an idle FormID, or a tuple of them: the first one the
    actor takes is played, so put the animations of mods first and a vanilla one last. The step
    ends at the animation event `until`, or after `seconds`; without `until` it simply lasts
    `seconds`.
    """

    play: str | int | tuple[str | int, ...]
    until: str = ""
    seconds: float = 5.0
    target_id: int = 0


@dataclass(frozen=True, slots=True)
class SequenceResult:
    """Outcome of `play_sequence`.

    `reason` is `"done"`, `"refused"` (the actor did not take a step) or `"replaced"` (another
    sequence started on the actor). `timed_out` lists the steps whose `until` never came.
    """

    ok: bool
    reason: str
    completed: int
    timed_out: tuple[int, ...] = ()


def _generation() -> int:
    return int(get_backend().get_session_info().get("generation", 0))


def _offer(actor: int, step: AnimStep) -> bool:
    options = step.play if isinstance(step.play, tuple) else (step.play,)
    return play_any_animation(actor, *options, target_id=step.target_id) is not None


async def _start_step(actor: int, step: AnimStep, still_ours: Callable[[], bool]) -> bool:
    """Start one step; an actor still busy with an earlier idle is led out of it first."""
    if _offer(actor, step):
        return True
    state = get_actor(actor)
    if state is None or state.is_dead:
        return False
    # Kneeling and lying idles count as sitting too, but only furniture really holds an actor.
    if _in_furniture(actor):
        # A seated actor plays small idles by itself and takes nothing else during one.
        for _ in range(6):
            stop_animation(actor)
            await sleep(0.3)
            if not still_ours():
                return False
            if _offer(actor, step):
                return True
        return False
    # A lasting idle takes no other animation until the actor has got out of it, and it cannot be
    # ended before the actor has got into it.
    obeyed = False
    patience = 12
    while patience > 0:
        patience -= 1
        if not obeyed and stop_animation(actor):
            obeyed = True
            state = get_actor(actor)
            patience = 16 if state is not None and state.sit_sleep_state != 0 else 5
        await sleep(0.3)
        if not still_ours():
            return False
        if _offer(actor, step):
            return True
    play_animation(actor, "IdleForceDefaultState")
    for _ in range(3):
        await sleep(0.3)
        if not still_ours():
            return False
        if _offer(actor, step):
            return True
    return False


async def _stop_patiently(actor: int, still_ours: Callable[[], bool]) -> None:
    """End the last pose, waiting for an actor that is still getting into it."""
    for _ in range(12):
        if stop_animation(actor) or _in_furniture(actor):
            return
        await sleep(0.3)
        if not still_ours():
            return


async def play_sequence(
    actor_id: int,
    steps: Sequence[AnimStep],
    *,
    finish: str = "IdleStop",
    recover: str = "IdleForceDefaultState",
) -> SequenceResult:
    """Play animations one after another on an actor; await it inside an async task.

    `finish` is the event sent after the last step (`""` keeps the last pose). `recover` is sent
    when the sequence breaks off: a refused step, an error, a cancelled task, a module reload.
    A refused step is tried again while the actor leaves its current idle: usually under a second,
    up to 8 seconds when it has to get up from the ground. An actor in furniture stays there.
    """
    actor = int(actor_id)
    plan = list(steps)
    waits = [_bus_name(step.until, actor) if step.until else "" for step in plan]
    if not plan:
        return SequenceResult(True, "done", 0)

    token = object()
    # Taking over from another sequence makes its pose ours to clean up.
    started = actor in _running
    _running[actor] = token
    generation = _generation()
    timed_out: list[int] = []
    done = False
    try:
        for index, (step, key) in enumerate(zip(plan, waits, strict=True)):
            # Subscribed before the animation starts, or an early event would be missed. The
            # predicate rejects everything: this only keeps the native filter open.
            hold = bus.subscribe(key, lambda _ev: None, predicate=lambda _ev: False) if key else 0
            try:
                if not await _start_step(actor, step, lambda: _running.get(actor) is token):
                    reason = "refused" if _running.get(actor) is token else "replaced"
                    return SequenceResult(False, reason, index, tuple(timed_out))
                started = True
                seconds = max(0.0, float(step.seconds))
                if key:
                    hit = await wait_for_event(key, timeout=seconds)
                else:
                    await sleep(seconds)
                    hit = None
            finally:
                if hold:
                    bus.unsubscribe(hold)
            if _running.get(actor) is not token:
                return SequenceResult(False, "replaced", index, tuple(timed_out))
            if key and hit is None:
                timed_out.append(index)
        if finish == "IdleStop":
            await _stop_patiently(actor, lambda: _running.get(actor) is token)
            finish = ""
        done = True
        return SequenceResult(True, "done", len(plan), tuple(timed_out))
    finally:
        # Cancelling closes the coroutine, so this also runs then: no await in here.
        if _running.get(actor) is token:
            del _running[actor]
            event = finish if done else recover
            if event == "IdleForceDefaultState" and _in_furniture(actor):
                event = "IdleStop"  # the other one would throw the actor out of its chair
            if started and event and _generation() == generation:
                play_animation(actor, event)
