"""Minimal SPF example module: greets player on load and persists load counter."""

from __future__ import annotations

import spf

_storage = spf.get_save_storage("hello_player")


@spf.on("game_loaded")
def on_game_loaded(event: spf.EventContext) -> None:
    if not event.payload.get("success", True):
        return
    player = spf.get_player()
    if player is None:
        return

    loads = int(_storage.get("load_count", 0)) + 1
    _storage.set("load_count", loads)

    msg = (
        f"[SPF] Welcome back, {player.name}! "
        f"(HP {player.health:.0f}/{player.max_health:.0f}, load #{loads})"
    )
    spf.log_info(msg)
    spf.show_notification(msg)
