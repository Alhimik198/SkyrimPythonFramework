"""Playing for the player: walk, look, fight, talk, trade and answer the game's windows.

``from spf import player``, then ``await player.go(ref)`` in an async task. Walking and fighting
press the player's own keys, so everything looks and counts as if a person did it. Only the
functions that take time are ``async``.
"""

from __future__ import annotations

from spf._player_body import blocked
from spf._player_fight import attack, block, fight, jump, shoot, shout, sneak
from spf._player_keys import KEYS, holding, key_of, press
from spf._player_place import appear, free_spots
from spf._player_senses import Heard, Touch, listen, touching
from spf._player_sight import (
    Around,
    Me,
    Seen,
    about_me,
    find,
    look,
    look_around,
    look_at,
    set_first_person,
    set_game_speed,
)
from spf._player_strike import Strike, strike
from spf._player_talk import Talk, choose_topic, talk_to
from spf._player_trade import (
    MenuItem,
    buy,
    drop,
    get_menu_items,
    loot,
    open_barter,
    open_container,
    put,
    select_menu_item,
    sell,
    take,
    use_item,
)
from spf._player_ui import (
    Topic,
    UiState,
    answer,
    call_menu,
    close_menus,
    get_menu_value,
    get_ui,
    invoke_menu,
    set_menu_value,
    show_menu,
)
from spf._player_view import (
    Mark,
    ahead,
    focus,
    keep_looking,
    looking_at,
    marks,
    stop_looking,
    until,
)
from spf._player_walk import Walk, go, go_through, use
from spf._player_watch import Happening, Watch, watch

__all__ = [
    "Around",
    "Happening",
    "Heard",
    "KEYS",
    "Mark",
    "Me",
    "MenuItem",
    "Seen",
    "Strike",
    "Talk",
    "Topic",
    "Touch",
    "UiState",
    "Walk",
    "Watch",
    "about_me",
    "ahead",
    "answer",
    "appear",
    "attack",
    "block",
    "blocked",
    "buy",
    "call_menu",
    "choose_topic",
    "close_menus",
    "drop",
    "fight",
    "find",
    "focus",
    "free_spots",
    "get_menu_items",
    "get_menu_value",
    "get_ui",
    "go",
    "go_through",
    "holding",
    "invoke_menu",
    "jump",
    "keep_looking",
    "key_of",
    "listen",
    "look",
    "look_around",
    "look_at",
    "looking_at",
    "loot",
    "marks",
    "open_barter",
    "open_container",
    "press",
    "put",
    "select_menu_item",
    "sell",
    "set_first_person",
    "set_game_speed",
    "set_menu_value",
    "shoot",
    "shout",
    "show_menu",
    "sneak",
    "stop_looking",
    "strike",
    "take",
    "talk_to",
    "touching",
    "until",
    "use",
    "use_item",
    "watch",
]
