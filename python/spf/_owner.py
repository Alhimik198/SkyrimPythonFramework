"""What a script holds in the game, and how all of it is given back when the script is gone."""

from __future__ import annotations

from spf import acting, events, exports, reservations
from spf._backend import get_backend
from spf._release import let_go
from spf._undo import undo_for
from spf.api import forget_papyrus_callbacks
from spf.behaviors import behavior_manager
from spf.events import bus
from spf.mechanics import registry
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.ui import ui_manager


def release_all(owner: str) -> None:
    """End everything a script has started and give back all it holds."""
    registry.deactivate_owner(owner)
    exports.clear_owner(owner)
    behavior_manager.clear_owner(owner)
    task_runner.clear_owner(owner)
    ui_manager.clear_owner(owner)
    bus.clear_owner(owner)
    scheduler.clear_owner(owner)
    forget_papyrus_callbacks(owner)
    acting.forget_owner(owner)
    reservations.forget_owner(owner)
    let_go(owner)
    backend = get_backend()
    for name in ("clear_hotkeys_for_owner", "combat_clear_owner_rules", "npc_release_owner"):
        clear = getattr(backend, name, None)
        if callable(clear):
            clear(owner)
    events.forget_hotkeys(owner)
    undo_for(owner)
