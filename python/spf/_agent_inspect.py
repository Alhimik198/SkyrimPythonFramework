"""The AI assistant looks behind things: whose it is, where one can walk, who sees whom, what
shines and sounds, what is tied to what."""

from __future__ import annotations

from typing import TYPE_CHECKING, Any

import spf
from spf import _agent_tools as tools
from spf import insight
from spf._agent_link import Reply
from spf.types import PLAYER_FORM_ID, Vec3

if TYPE_CHECKING:
    from spf._agent_link import Link

Args = dict[str, Any]
_FOR_THINGS = ("origin", "links")


def _target(raw: Any) -> int | Vec3:
    return PLAYER_FORM_ID if str(raw).strip().lower() == "player" else tools._target(raw)


def _point(place: int | Vec3) -> Vec3 | None:
    if isinstance(place, Vec3):
        return place
    ref = spf.get_player() if place == PLAYER_FORM_ID else spf.get_ref_details(place)
    return ref.pos if ref is not None else None


def _listed(title: str, lines: list[str], limit: int) -> str:
    if not lines:
        return f"{title}: none"
    more = f"\n  {len(lines) - limit} more; raise `limit`" if len(lines) > limit else ""
    return "\n  ".join([f"{title}:", *lines[:limit]]) + more


def _origin(ref: int) -> str | None:
    found = insight.get_origin(ref)
    if found is None:
        return None
    note = "" if found.knows_swaps else "\nBase Object Swapper is not installed"
    return f"{found}{note}"


def _links(ref: int) -> str | None:
    found = insight.get_links(ref)
    return None if found is None else str(found)


def _navmesh(place: int | Vec3, to: int | Vec3 | None, radius: float) -> str | None:
    found = insight.describe_navmesh(place, radius)
    if found is None:
        return None
    lines = [str(found)]
    if to is not None:
        lines.append(f"The way: {insight.describe_way(place, to)}")
    return "\n".join(lines)


def _senses(who: int, whom: int, radius: float, limit: int) -> str | None:
    if who != whom:
        view = insight.get_view(who, whom)
        return None if view is None else str(view)
    views = insight.find_watchers(who, radius, limit=limit)
    if views is None:
        return None
    return _listed("Who is near and what they notice", [str(view) for view in views], limit)


def _makes(maker: insight.SoundSource, sound: spf.SoundSnapshot) -> bool:
    place = maker.thing.pos
    if place is None or maker.sound.form_id != sound.descriptor_id:
        return False
    return insight._apart(place, sound.pos) < 200.0


async def _sources(place: int | Vec3, radius: float, limit: int) -> str | None:
    at = _point(place)
    lamps = insight.get_lights(place, radius)
    makers = insight.get_sound_sources(place, radius)
    if at is None or lamps is None or makers is None:
        return None
    shining = [f"{insight._where(at, lamp.pos)}: {lamp}" for lamp in lamps]
    able = [f"{insight._where(at, one.thing.pos or at)}: {one}" for one in makers]
    near = [s for s in spf.get_recent_sounds(8.0) or [] if insight._apart(s.pos, at) < radius]
    near = sorted(near, key=lambda s: insight._apart(s.pos, at))[: limit * 2]
    files = await spf.find_sound_files(near) if near else []
    heard = []
    for sound, file in zip(near, files, strict=True):
        by = next((f", from {one.thing}" for one in makers if _makes(one, sound)), "")
        number = f" 0x{sound.descriptor_id:X}" if sound.descriptor_id else ""
        name = sound.name or sound.category or "a voice or a sound without a name"
        now = "" if sound.is_playing else f", {sound.age:.0f} s ago"
        where = insight._where(at, sound.pos)
        heard.append(f"{where}: {name}{number}{by}{f', {file}' if file else ''}{now}")
    return "\n".join(
        [
            _listed("Lights", shining, limit),
            _listed("Things with a sound of their own", able, limit),
            _listed("Heard in the last seconds", list(dict.fromkeys(heard)), limit)
            + ("" if heard else " (the first call only begins to listen)"),
        ]
    )


async def inspect(link: Link, args: Args) -> Reply:
    if (no := tools._in_game()) is not None:
        return no
    what = str(args.get("what", ""))
    raw = args.get("target")
    if raw is None and what in _FOR_THINGS:
        return Reply(f"`target` is needed for {what}: a number, a name or a FormID.", False)
    place = _target(raw) if raw is not None else PLAYER_FORM_ID
    to = _target(args["to"]) if args.get("to") is not None else None
    radius = min(max(float(args.get("radius", 1500)), 50.0), 8000.0)
    limit = min(max(int(args.get("limit", 10)), 1), 50)
    text: str | None
    if what == "navmesh":
        text = _navmesh(place, to, radius)
    elif what == "sources":
        text = await _sources(place, radius, limit)
    elif not isinstance(place, int) or isinstance(to, Vec3):
        return Reply("a point does not fit here: give a number, a name or a FormID", False)
    elif what == "origin":
        text = _origin(place)
    elif what == "links":
        text = _links(place)
    elif what == "senses":
        text = _senses(place, PLAYER_FORM_ID if to is None else to, radius, limit)
    else:
        return Reply("`what` is one of: origin, links, navmesh, senses, sources", False)
    if text is None:
        return tools._done("Nothing is known about it: it is not there or not loaded.", False)
    return tools._done(text)
