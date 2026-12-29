"""Words of NPCs that have no voice: shown where the game shows speech."""

from __future__ import annotations

from spf._backend import get_backend
from spf.api import get_actor, show_notification

_SHORTEST, _LETTERS_A_SECOND = 2.5, 14.0


def time_to_read(text: str) -> float:
    return max(_SHORTEST, 1.0 + len(text) / _LETTERS_A_SECOND)


def show_subtitle(speaker_id: int | str, text: str, seconds: float = 0.0) -> bool:
    """Show what an NPC says as a subtitle, under their name. Shown even with subtitles off.

    Without `seconds` it stays as long as it takes to read. A new line of the same speaker replaces
    the old one. The name is added by the game: give the words alone.

    `speaker_id` may be any name instead of an NPC ("Voice", "" for none). Such a line is
    written over by the next words of an NPC, and mods that draw subtitles their own way do not
    show it.
    """
    if not text:
        return False
    if seconds <= 0.0:
        seconds = time_to_read(text)
    if isinstance(speaker_id, str):
        show_as = getattr(get_backend(), "show_subtitle_as", None)
        if show_as is not None:
            return bool(show_as(speaker_id, str(text), float(seconds)))
        return show_notification(f"{speaker_id}: {text}" if speaker_id else text)  # an older core
    show = getattr(get_backend(), "show_subtitle", None)
    if show is not None:
        return bool(show(int(speaker_id), str(text), float(seconds)))
    actor = get_actor(int(speaker_id))  # an older core
    return show_notification(f"{actor.name}: {text}" if actor is not None else text)
