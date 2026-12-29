"""Starter kit (Skyrim.esm): basic spells, basic shouts (words learned and unlocked), Soul Trap,
soul gems and gold. Spells/shouts: checked on every load; gems and gold: once per save."""

from __future__ import annotations

import spf

SPELLS: dict[int, str] = {
    0x00012FCD: "Flames",
    0x0002B96B: "Frostbite",
    0x0002DD2A: "Sparks",
    0x0001C789: "Firebolt",
    0x0002B96C: "Ice Spike",
    0x0002DD29: "Lightning Bolt",
    0x00012FCC: "Healing",
    0x0002F3B8: "Fast Healing",
    0x0005AD5C: "Oakflesh",
    0x00043324: "Candlelight",
    0x000640B6: "Conjure Familiar",
    0x000204C3: "Conjure Flame Atronach",
    0x00021143: "Clairvoyance",
    0x0004DBA4: "Soul Trap",
}

# word editor id -> fallback form id (Skyrim.esm); unlock_word also adds the shout itself
WORDS: dict[str, int] = {
    "WordFus": 0x00013E22,  # Unrelenting Force
    "WordRo": 0x00013E23,
    "WordDah": 0x00013E24,
    "WordWuld": 0x0002F7BC,  # Whirlwind Sprint
    "WordNah": 0x0002F7BD,
    "WordKest": 0x0002F7BE,
    "WordYol": 0x00060291,  # Fire Breath
    "WordToor": 0x00060292,
    "WordShul": 0x00060293,
    "WordFo": 0x0005D16D,  # Frost Breath
    "WordKrah": 0x0005D16E,
    "WordDiin": 0x0005D16F,
}
UNRELENTING_FORCE = 0x00013E07

GOLD = 0x0000000F
GOLD_AMOUNT = 10_000
SOUL_GEMS: dict[int, str] = {  # empty gems of every size, GEMS_EACH of each
    0x0002E4E2: "Petty",
    0x0002E4E4: "Lesser",
    0x0002E4E6: "Common",
    0x0002E4F3: "Greater",
    0x0002E4FB: "Grand",
    0x0002E500: "Black",
}
GEMS_EACH = 10

PLAYER = 0x14


def _teach() -> None:
    learned: list[str] = []
    for spell_id, label in SPELLS.items():
        if spf.has_spell(PLAYER, spell_id):
            continue
        details = spf.get_form_details(spell_id)
        if details is None or not details.valid:
            spf.log_warn(f"[starter_spells] {label} (0x{spell_id:08X}) not found, skipped")
            continue
        if spf.add_spell(PLAYER, spell_id):
            learned.append(details.name or label)
        else:
            spf.log_warn(f"[starter_spells] add_spell failed for {label} (0x{spell_id:08X})")
    if learned:
        spf.show_notification(f"{spf.tr('Spells learned')}: {', '.join(learned)}")
        spf.log_info(f"[starter_spells] learned: {', '.join(learned)}")
    else:
        spf.log_info("[starter_spells] player already knows every starter spell")


def _word_id(editor_id: str, fallback: int) -> int:
    form = spf.lookup_form_by_editor_id(editor_id)
    if form is not None and form.form_id:
        return form.form_id
    det = spf.get_form_details(fallback)
    return fallback if det is not None and det.valid else 0


def _teach_shouts() -> None:
    store = spf.get_save_storage("starter_spells")
    known = set(store.get("words", []))
    new: list[str] = []
    for editor_id, fallback in WORDS.items():
        if editor_id in known:
            continue
        word = _word_id(editor_id, fallback)
        if not word:
            spf.log_warn(f"[starter_spells] word {editor_id} not found, skipped")
            continue
        if spf.unlock_word(PLAYER, word):  # learn + unlock (no dragon soul spent)
            known.add(editor_id)
            new.append(editor_id[4:])
    store.set("words", sorted(known))
    if new:
        spf.equip_shout(PLAYER, UNRELENTING_FORCE)
        spf.show_notification(f"{spf.tr('Words of power learned')}: {', '.join(new)}")
        spf.log_info(f"[starter_spells] words learned: {', '.join(new)}")


def _give_kit() -> None:
    store = spf.get_save_storage("starter_spells")
    if store.get("kit_given", False):
        return
    for gem_id, label in SOUL_GEMS.items():
        if not spf.add_item(PLAYER, gem_id, GEMS_EACH, silent=True):
            spf.log_warn(f"[starter_spells] could not add {label} soul gems")
    spf.add_item(PLAYER, GOLD, GOLD_AMOUNT, silent=True)
    store.set("kit_given", True)
    spf.show_notification(spf.tr("Starter kit: soul gems and gold are in your bag"))
    spf.log_info("[starter_spells] starter kit given (soul gems + gold)")


def on_load() -> None:
    """Switched on in the middle of a game: do not wait for the next loading."""
    if spf.get_session_info().get("in_game", False):
        spf.after(2.0, _run)


def _run() -> None:
    _teach()
    _teach_shouts()
    _give_kit()


@spf.on("game_loaded")
def _on_loaded(_ev: spf.EventContext) -> None:
    spf.after(2.0, _run)


@spf.on("new_game")
def _on_new_game(_ev: spf.EventContext) -> None:
    spf.after(5.0, _run)
