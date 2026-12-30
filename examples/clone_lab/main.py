"""Clone Lab: one in-game pass over clone_form for every common item type.

Shift+F7 clones a sword, dagger, bow, arrows, cuirass, helmet, shield, potion and
spell tome, edits each (name, weight, value, damage/armour) and gives them to the
player. Ctrl+F7 equips the cloned weapon, bow-free armour set and shield.

What to check (write down anything that looks wrong):
  1. Inventory: every "Lab ..." item has the right icon, name, weight and value.
  2. Equipped: sword visible in hand (1st and 3rd person), cuirass/helmet/shield
     visible on the body, armour rating in the inventory went up.
  3. Bow: equip it by hand, shoot a "Lab arrow", the arrow flies and is visible.
  4. Potion: drink it, it heals. Tome: read it, Flames is learned.
  5. Save, quit to main menu, load: everything above is still true.
"""

from __future__ import annotations

import spf

# (editor id, label, weight, value, extra edit)
_ITEMS: list[tuple[str, str, float, int, str]] = [
    ("IronSword", "sword", 3.0, 111, "weapon"),
    ("IronDagger", "dagger", 1.0, 112, "weapon"),
    ("LongBow", "bow", 2.0, 113, "weapon"),
    ("IronArrow", "arrow", 0.0, 2, ""),
    ("ArmorIronCuirass", "cuirass", 10.0, 114, "armor"),
    ("ArmorIronHelmet", "helmet", 2.0, 115, "armor"),
    ("ArmorIronShield", "shield", 4.0, 116, "armor"),
    ("RestoreHealth01", "potion", 0.25, 117, ""),
    ("SpellTomeFlames", "tome", 1.5, 118, ""),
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
        spf.set_form_name(fid, f"{spf.tr('Lab')} {spf.tr(label)}")
        spf.set_form_weight(fid, weight)
        spf.set_form_value(fid, value)
        if extra == "weapon":
            spf.edit_weapon(fid, damage=25, speed=1.1)
        elif extra == "armor":
            spf.edit_armor(fid, 50.0)
        spf.add_item(spf.PLAYER_FORM_ID, fid, 30 if label == "arrow" else 1, silent=True)
        made[label] = fid
        spf.log_info(f"clone_lab: {editor_id} -> 0x{fid:08X}")
    _storage.set("made", made)
    msg = spf.tr("Clone Lab: made {count} of {all}").format(count=len(made), all=len(_ITEMS))
    if failed:
        msg += spf.tr(", not found: {names}").format(names=", ".join(failed))
        spf.log_warn(f"clone_lab: failed {failed}")
    spf.show_notification(msg)


@spf.on_hotkey("F7", ctrl=True)
def _equip(_ev: spf.EventContext) -> None:
    made = _storage.get("made", {}) or {}
    if not made:
        spf.show_notification(spf.tr("Clone Lab: Shift+F7 first"))
        return
    ok = 0
    for label in ("sword", "cuirass", "helmet", "shield"):
        fid = made.get(label)
        if fid and spf.equip_item(spf.PLAYER_FORM_ID, int(fid), silent=True):
            ok += 1
    spf.show_notification(
        spf.tr("Clone Lab: {count} of 4 put on (the bow is yours to equip)").format(count=ok)
    )


def on_load() -> None:
    spf.log_info("clone_lab ready: Shift+F7 clone set, Ctrl+F7 equip")
