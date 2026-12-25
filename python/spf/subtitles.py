"""Words of NPCs that have no voice: shown where the game shows speech."""

from __future__ import annotations

from spf._backend import get_backend
from spf.api import get_actor, show_notification

_SHORTEST, _LETTERS_A_SECOND = 2.5, 14.0


def show_subtitle(speaker_id: int, text: str, seconds: float = 0.0) -> bool:
    """Show what an NPC says as a subtitle, under their name. Shown even with subtitles off.

    Without `seconds` it stays as long as it takes to read. A new line of the same speaker replaces
    the old one. The name is added by the game: give the words alone.
    """
    if not text:
        return False
    if seconds <= 0.0:
        seconds = max(_SHORTEST, 1.0 + len(text) / _LETTERS_A_SECOND)
    show = getattr(get_backend(), "show_subtitle", None)
    if show is not None:
        return bool(show(int(speaker_id), str(text), float(seconds)))
    actor = get_actor(int(speaker_id))  # an older core
    return show_notification(f"{actor.name}: {text}" if actor is not None else text)
