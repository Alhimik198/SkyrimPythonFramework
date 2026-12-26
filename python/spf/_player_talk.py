"""Part of spf.player. Talks with people."""

from __future__ import annotations

import time

from spf._player_sight import find, look_at
from spf._player_ui import (
    _DIALOGUE,
    _HIDE_TALK,
    Topic,
    _pick,
    _wait,
    call_menu,
    get_ui,
    invoke_menu,
)
from spf._player_walk import go
from spf.actor_ai import activate_ref
from spf.tasks import spawn_task

# -- Talking ---------------------------------------------------------------------------------


def choose_topic(topic: int | str) -> bool:
    """Say a line of the open talk, by number from 0 or by a part of its text."""
    ui = get_ui()
    index = _pick([t.text for t in ui.topics], topic) if ui else -1
    return index >= 0 and call_menu(_DIALOGUE, "TopicClicked", float(index))


class Talk:
    """A talk with an NPC, from `talk_to`. `heard` keeps what the NPC has said."""

    def __init__(self, npc: int) -> None:
        self.npc = npc
        self.heard: list[str] = []

    @property
    def is_open(self) -> bool:
        ui = get_ui()
        return ui is not None and ui.is_open(_DIALOGUE)

    @property
    def topics(self) -> list[Topic]:
        ui = get_ui()
        return list(ui.topics) if ui else []

    async def listen(self, *, skip: bool = False, timeout: float = 60.0) -> list[str]:
        """Wait until the NPC has finished, and return what it said. `skip` cuts it short."""
        said: list[str] = []
        end = time.monotonic() + timeout
        quiet = 0
        while time.monotonic() < end and quiet < 4:
            ui = get_ui()
            if ui is None or ui.message is not None or not ui.is_open(_DIALOGUE):
                break
            lines = [text for who, text in ui.subtitles if who == self.npc and text]
            for text in lines:
                if text not in said[-2:]:
                    said.append(text)
            if ui.is_npc_speaking or lines:
                quiet = 0
                if skip:
                    call_menu(_DIALOGUE, "SkipText")
            else:
                quiet += 1
            await _wait(0.15)
        self.heard += said
        return said

    async def say(self, topic: int | str, *, skip: bool = False) -> list[str] | None:
        """Say a line and return the answer, or None when there is no such line."""
        if not choose_topic(topic):
            return None
        await _wait(0.4)
        return await self.listen(skip=skip)

    async def leave(self) -> None:
        for i in range(20):
            if not self.is_open:
                return
            if i == 0:
                invoke_menu(_DIALOGUE, _HIDE_TALK)  # fades out, then tells the game
            elif i % 8 == 0:
                call_menu(_DIALOGUE, "CloseMenu")
            await _wait(0.3)

    async def __aenter__(self) -> Talk:
        return self

    async def __aexit__(self, kind: type[BaseException] | None, *_: object) -> None:
        if kind is GeneratorExit:  # cancelled, it cannot wait: another task says goodbye
            spawn_task(self.leave(), name="player.talk.leave")
        else:
            await self.leave()


async def talk_to(npc: int | str, *, skip: bool = False, timeout: float = 60.0) -> Talk | None:
    """Walk to an NPC and start a talk. None when it did not begin: an NPC may only greet.

    ``async with`` ends the talk when the block is left.
    """
    if isinstance(npc, str):
        npc = find(npc)
    if not await go(npc, reach=130.0, timeout=timeout):
        return None
    talk = Talk(npc)
    for _ in range(3):
        await look_at(npc)
        activate_ref(npc)
        for _ in range(10):
            await _wait(0.2)
            if talk.is_open:
                await talk.listen(skip=skip)
                return talk if talk.is_open else None
    return None
