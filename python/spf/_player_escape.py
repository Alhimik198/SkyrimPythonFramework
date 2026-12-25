"""Part of spf.player. Getting away: those who chase the player give up for a while."""

from __future__ import annotations

import time

from spf.actor_ai import is_hostile_to_actor
from spf.api import get_actor, get_references_in_range
from spf.npc_control import block_combat
from spf.types import PLAYER_FORM_ID

_FAR = 4500.0
_EVERY = 4.0  # seconds between two looks around
_LONG = 12.0  # seconds they stay calm


class Escape:
    """Calms down enemies on the way. In a fight the game's AI leads the player at a crawl."""

    def __init__(self, wanted: bool) -> None:
        self._wanted = wanted
        self._next = 0.0

    def look(self) -> None:
        now = time.monotonic()
        if not self._wanted or now < self._next:
            return
        self._next = now + _EVERY
        near = get_references_in_range(PLAYER_FORM_ID, _FAR, 48, actors_only=True) or []
        for ref in near:
            if ref.form_id == PLAYER_FORM_ID or ref.is_dead:
                continue
            actor = get_actor(ref.form_id)
            if actor is None or actor.is_player_teammate:
                continue
            if actor.is_in_combat or is_hostile_to_actor(ref.form_id):
                block_combat(ref.form_id, _LONG)
