"""What an AI assistant notices: the film of the last seconds, sounds, touch and alarms."""

from __future__ import annotations

import time
from typing import TYPE_CHECKING, Any

import spf
from spf import player
from spf._agent_link import OWNER, Reply
from spf._backend import get_backend, module_owner_context
from spf.tasks import sleep
from spf.types import EventContext

if TYPE_CHECKING:
    from spf._agent_link import Link

Args = dict[str, Any]


class News:
    """The watch that runs while an assistant works."""

    watch: player.Watch | None = None

    @classmethod
    def begin(cls) -> None:
        if cls.watch is None:
            with module_owner_context(OWNER):
                cls.watch = player.watch(limit=60)
            player.listen(1.0)  # begins to listen

    @classmethod
    def read(cls, limit: int = 8, expected: tuple[str, ...] = ()) -> tuple[str, str]:
        """What came since the last answer: what is urgent, and the rest. `expected`: kinds that
        the action itself brings about."""
        if cls.watch is None:
            return "", ""
        # Open windows are told in full elsewhere
        fresh = [h for h in cls.watch.read() if h.kind != "window"]
        urgent = [h.text for h in fresh if h.urgent and h.kind not in expected][-4:]
        rest = [h.text for h in fresh if h.text not in urgent][-limit:]
        return "; ".join(urgent), "; ".join(rest)

    @classmethod
    def alarm(cls, since: float) -> str:
        """Something urgent that came later than `since`, as a reason to stop an action."""
        found = cls.watch.alarm(since) if cls.watch is not None else None
        if found is None:
            return ""
        return (
            f"{found.text}. Look (spf_status, spf_look) and decide; "
            "`heedless` true goes on whatever happens"
        )

    @classmethod
    def forget(cls) -> None:
        if cls.watch is not None:
            cls.watch.stop()
        cls.watch = None


def sounds(seconds: float = 8.0) -> str:
    heard = player.listen(seconds) or []
    return "Heard: " + "; ".join(str(h) for h in heard[:10]) if heard else ""


def touch() -> str:
    felt = player.touching()
    return f"The body {felt}." if felt is not None else ""


async def film(link: Link, args: Args) -> Reply:
    from spf._agent_tools import _done, _in_game, _name, _ref

    if (no := _in_game()) is not None:
        return no
    ref = _ref(args["target"]) if args.get("target") is not None else 0
    ahead = bool(args.get("ahead")) or bool(ref)
    seconds = min(max(float(args.get("seconds", 3 if ahead else 5)), 0.2), 30.0 if ahead else 6.0)
    frames = min(max(int(args.get("frames", 6)), 1), 12)
    zoom = min(max(float(args.get("zoom", 1)), 1.0), 6.0)
    shown: list[float] = []

    def note(event: EventContext) -> None:
        if event.payload.get("name") == name:
            shown.extend(event.payload.get("times") or [])

    name = f"film_{int(time.time()) % 4}"  # a few files in turn, not a growing heap
    listening = spf.bus.subscribe("screenshot_saved", note, owner=OWNER)
    try:
        if ref:
            await player.look_at(ref)
            await sleep(0.2, pause_in_menus=False)
            with player.focus(ref):
                path = await spf.take_film(name, seconds, frames, ahead=True, zoom=zoom)
        else:
            path = await spf.take_film(name, seconds, frames, ahead=ahead, zoom=zoom)
    finally:
        spf.bus.unsubscribe(listening)
    if path is None:
        text = "Nothing was recorded yet: it begins with the first action. Try again."
        return _done(text if not ahead else "The film did not work out.", False)
    whom = f" of {_name(ref)}" if ref else ""
    when = "from the call on" if ahead else "before the call"
    times = ", ".join(f"{round(t, 1) + 0.0:.1f}" for t in shown)
    reply = _done(
        f"Film{whom}, left to right and down. The number in the corner is seconds {when}: {times}."
    )
    if ref and spf.has_line_of_sight(0x14, ref) is False:
        reply.text = f"Something stands between you and {_name(ref)}.\n{reply.text}"
    reply.image = str(path)
    return reply


def attend() -> None:
    """Before every action: the film runs and the news are noted while an assistant works."""
    get_backend().keep_film(180.0)
    if get_backend().get_session_info().get("in_game"):
        News.begin()


def forget() -> None:
    get_backend().keep_film(0.0)
    News.forget()
