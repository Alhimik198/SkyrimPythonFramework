"""Part of spf.player. Getting away: those who chase the player give up for a while."""

from __future__ import annotations

import time

from spf.api import get_references_in_range
from spf.batch import read_many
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
        who = [r.form_id for r in near if r.form_id != PLAYER_FORM_ID and not r.is_dead]
        if not who:
            return
        # In one go: a question to the game costs a frame, and the player runs on meanwhile.
        told = read_many(
            [("get_actor", i) for i in who] + [("is_hostile_to_actor", i) for i in who]
        )
        for form_id, actor, hostile in zip(who, told, told[len(who) :], strict=False):
            if actor is None or actor.is_player_teammate:
                continue
            if actor.is_in_combat or hostile:
                block_combat(form_id, _LONG)
