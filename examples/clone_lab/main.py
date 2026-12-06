"""Clone Lab: one in-game pass over clone_form for every common item type.

Shift+F7 clones a sword, dagger, bow, arrows, cuirass, helmet, shield, potion and
spell tome, edits each (name, weight, value, damage/armour) and gives them to the
player. Ctrl+F7 equips the cloned weapon, bow-free armour set and shield.

What to check (write down anything that looks wrong):
  1. Inventory: every "Лаб-..." item has the right icon, name, weight and value.
  2. Equipped: sword visible in hand (1st and 3rd person), cuirass/helmet/shield
     visible on the body, armour rating in the inventory went up.
  3. Bow: equip it by hand, shoot a "Лаб-стрела", the arrow flies and is visible.
  4. Potion: drink it, it heals. Tome: read it, Flames is learned.
  5. Save, quit to main menu, load: everything above is still true.
"""

from __future__ import annotations

import spf

# (editor id, label, weight, value, extra edit)
_ITEMS: list[tuple[str, str, float, int, str]] = [
    ("IronSword", "меч", 3.0, 111, "weapon"),
    ("IronDagger", "кинжал", 1.0, 112, "weapon"),
    ("LongBow", "лук", 2.0, 113, "weapon"),
    ("IronArrow", "стрела", 0.0, 2, ""),
    ("ArmorIronCuirass", "кираса", 10.0, 114, "armor"),
    ("ArmorIronHelmet", "шлем", 2.0, 115, "armor"),
    ("ArmorIronShield", "щит", 4.0, 116, "armor"),
    ("RestoreHealth01", "зелье", 0.25, 117, ""),
    ("SpellTomeFlames", "том", 1.5, 118, ""),
]

_storage = spf.get_save_storage()


@spf.on_hotkey("F7", shift=True)
def _clone_all(_ev: spf.EventContext) -> None:
    made: dict[str, int] = {}
    failed: list[str] = []
    for editor_id, label, weight, value, extra in _ITEMS:
        base = spf.lookup_form_by_editor_id(editor_id)
        clone = spf.clone_form(base.form_id) if base is not None else None
        if clone is None:
            failed.append(editor_id)
            continue
        fid = clone.form_id
        spf.set_form_name(fid, f"Лаб-{label}")
        spf.set_form_weight(fid, weight)
        spf.set_form_value(fid, value)
        if extra == "weapon":
            spf.edit_weapon(fid, damage=25, speed=1.1)
        elif extra == "armor":
            spf.edit_armor(fid, 50.0)
        spf.add_item(spf.PLAYER_FORM_ID, fid, 30 if label == "стрела" else 1, silent=True)
        made[label] = fid
        spf.log_info(f"clone_lab: {editor_id} -> 0x{fid:08X}")
    _storage.set("made", made)
    msg = f"Clone Lab: создано {len(made)}/{len(_ITEMS)}"
    if failed:
        msg += f", не найдено: {', '.join(failed)}"
        spf.log_warn(f"clone_lab: failed {failed}")
    spf.show_notification(msg)


@spf.on_hotkey("F7", ctrl=True)
def _equip(_ev: spf.EventContext) -> None:
    made = _storage.get("made", {}) or {}
    if not made:
        spf.show_notification("Clone Lab: сначала Shift+F7")
        return
    ok = 0
    for label in ("меч", "кираса", "шлем", "щит"):
        fid = made.get(label)
        if fid and spf.equip_item(spf.PLAYER_FORM_ID, int(fid), silent=True):
            ok += 1
    spf.show_notification(f"Clone Lab: надето {ok}/4 (лук надень вручную)")


def on_load() -> None:
    spf.log_info("clone_lab ready: Shift+F7 clone set, Ctrl+F7 equip")
