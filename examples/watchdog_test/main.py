"""Watchdog Test: Ctrl+F10 runs a deliberately endless loop.

Tests in game: the watchdog interrupts the handler after handler_timeout_ms (2 s by default)
even though the loop tries to swallow errors with ``except Exception``. The game freezes for
~2 s, then continues. After the 3rd press the module is quarantined (Control Center ->
Modules shows Quarantined) and the hotkey stops working.
"""

from __future__ import annotations

import spf


@spf.on_hotkey("F10", ctrl=True)
def _hang(_ev: spf.EventContext) -> None:
    n = 0
    spf.log_info("watchdog_test: entering endless loop")
    while True:
        try:
            n += 1
        except Exception:  # noqa: BLE001, S112 - intentionally tries to swallow everything
            continue


@spf.on("game_loaded")
def _hint(_ev: spf.EventContext) -> None:
    spf.show_notification("watchdog_test: Ctrl+F10 hangs this script")


def on_load() -> None:
    spf.log_info("watchdog_test ready: Ctrl+F10")
