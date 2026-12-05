"""Python Blacksmith: Shift+F11 forges a new, stronger copy of the Iron Sword.

Tests in game: clone_form + edit_weapon + set_form_name, and FormJournal persistence.
Check: forge 2-3 blades, save, quit to menu, load -> names and damage must stay the same.
Ctrl+F11 shows how many edits the journal holds for this save.
"""

from __future__ import annotations

import spf

_storage = spf.get_save_storage()


@spf.on_hotkey("F11", shift=True)
def _forge(_ev: spf.EventContext) -> None:
    base = spf.lookup_form_by_editor_id("IronSword")
    if base is None:
        spf.show_notification("IronSword не найден")
        return
    tier = int(_storage.get("tier", 0)) + 1
    clone = spf.clone_form(base.form_id)
    if clone is None:
        spf.show_notification("clone_form не удался")
        return
    spf.set_form_name(clone.form_id, f"Питон-клинок +{tier}")
    spf.edit_weapon(clone.form_id, damage=10 + 5 * tier, speed=1.0 + 0.05 * tier)
    spf.add_item(spf.PLAYER_FORM_ID, clone.form_id, 1, silent=False)
    _storage.set("tier", tier)
    spf.show_notification(f"Выкован Питон-клинок +{tier} (урон {10 + 5 * tier})")


@spf.on_hotkey("F11", ctrl=True)
def _journal(_ev: spf.EventContext) -> None:
    j = spf.get_form_journal()
    spf.show_notification(
        f"Журнал форм: {len(j.get('ops', []))} правок, {len(j.get('clones', {}))} клонов"
    )


def on_load() -> None:
    spf.log_info("python_blacksmith ready: Shift+F11 forge, Ctrl+F11 journal")
