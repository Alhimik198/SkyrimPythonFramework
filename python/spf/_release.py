"""Giving the player back: nothing of a script that is gone may still act."""

from __future__ import annotations

from spf import _player_keys, _player_view


def let_go(owner: str | None = None) -> None:
    """Release the keys and the view held by a module, or by everybody."""
    _player_keys.release_owner(owner)
    _player_view.release_owner(owner)
