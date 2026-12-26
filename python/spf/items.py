"""Things on their way: from hand to hand, into a chest, onto the ground."""

from __future__ import annotations

from spf._backend import get_backend
from spf.types import PLAYER_FORM_ID

__all__ = ["drop_item", "move_item"]


def move_item(from_id: int, to_id: int, item_id: int, count: int = 1) -> int:
    """Move items between people, bodies and chests. Returns how many went.

    They keep their enchantment, tempering and name, which `remove_item` with `add_item` would lose.
    Of several of one kind the special ones go first and worn ones last, taken off before that.
    Quest items never go.
    """
    if count <= 0:
        return 0
    return int(get_backend().move_item(int(from_id), int(to_id), int(item_id), int(count)) or 0)


def drop_item(item_id: int, count: int = 1, actor_id: int = PLAYER_FORM_ID) -> int:
    """Drop items on the ground, as from the menu of the bag. Returns the FormID of what lies there.

    0: they have none, or it is a quest item.
    """
    if count <= 0:
        return 0
    return int(get_backend().drop_item(int(actor_id), int(item_id), int(count)) or 0)
