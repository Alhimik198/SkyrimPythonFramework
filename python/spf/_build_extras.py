"""Light, sound and effects on things that are placed: from words to the rules of Krypton."""

from __future__ import annotations

from typing import Any

from spf.api import lookup_form

KINDS = ("light", "sound", "vfx")  # as Krypton calls them; also the keys of a thing
_SOUND_FORM = 128

# Loops of Skyrim.esm that play at a place
_SOUNDS = {
    "campfire": 0x3F204, "fire": 0xDDE3B, "big fire": 0x100FA4, "embers": 0x3F3E2,
    "steam": 0x104F00, "drips": 0x3E490, "stream": 0xE9DE1, "waterfall": 0x3E489,
    "bees": 0xF23A5,
}  # fmt: skip

# Models of the game itself that show by themselves; True: at the top of the thing, not at its
# bottom. Seen in the game 2026-12-29. Spark fountains, mist, dust and drips of the game stay
# invisible when attached: most wait for an animation. The fires throw sparks.
_EFFECTS = {
    "fire": ("effects\\fxfirewithembers01.nif", False),
    "small fire": ("effects\\fxfirewithembers01_lite.nif", False),
    "big fire": ("effects\\fxfirewithembersheavytoggle.nif", False),
    "embers": ("effects\\fxfirewithembers03.nif", False),
    "blue embers": ("effects\\c06fxfirebluewithembersheavy.nif", False),
    "purple embers": ("effects\\tg09nocturnalfxfirepurple.nif", False),
    "smoke": ("effects\\ambient\\fxsmokewispslg1x1.nif", True),
    "steam": ("effects\\fxsteambillow.nif", True),
    "steam jet": ("effects\\fxsteamjet.nif", True),
}


def _listed(raw: Any, key: str) -> list[dict[str, Any]]:
    """One or several, each a word or an object with a word in it."""
    many = raw if isinstance(raw, list) else [raw]
    out = [one if isinstance(one, dict) else {key: one} for one in many]
    if len(out) > 4 or not all(str(one.get(key) or "").strip() for one in out):
        raise ValueError(f"`{key}` is a word, an object with `{key}` in it, or a list of up to 4")
    return out


def _number(one: dict[str, Any], key: str, usual: float, low: float, high: float) -> float:
    return min(max(float(one.get(key, usual)), low), high)


def sounds(raw: Any) -> list[dict[str, Any]] | None:
    """What `sound` of an item says, as entries of a rule."""
    if not raw:
        return None
    out = []
    for one in _listed(raw, "sound"):
        word = str(one["sound"]).strip().lower()
        if word in _SOUNDS:
            spec = f"0x{_SOUNDS[word]:X}~Skyrim.esm"
        else:
            try:
                form = lookup_form(int(word, 0))
            except ValueError:
                raise ValueError(
                    f"no sound {word!r}. There are: {', '.join(_SOUNDS)}; or give the FormID of a "
                    "sound descriptor"
                ) from None
            if form is None or not form.valid or form.form_type != _SOUND_FORM:
                raise ValueError(f"{word} is no sound descriptor")
            spec = f"0x{form.local_form_id:X}~{form.plugin_name}"
        out.append({"soundSpec": spec, "volume": _number(one, "volume", 1.0, 0.0, 2.0)})
    return out


def effects(raw: Any, bottom: float, top: float) -> list[dict[str, Any]] | None:
    """What `vfx` of an item says; `bottom` and `top` of the thing are from its origin."""
    if not raw:
        return None
    out = []
    for one in _listed(raw, "vfx"):
        word = str(one["vfx"]).strip().lower().replace("/", "\\").removeprefix("meshes\\")
        if word in _EFFECTS:
            path, high = _EFFECTS[word]
        elif word.endswith(".nif") and "\\" in word and ".." not in word and ":" not in word:
            path, high = word, False
        else:
            raise ValueError(
                f"no effect {word!r}. There are: {', '.join(_EFFECTS)}; or give the path of a "
                "model, effects\\...nif"
            )
        up = float(one.get("up", top if high else bottom))
        scale = _number(one, "scale", 1.0, 0.05, 10.0)
        out.append({"nifPath": path, "offset": [0.0, 0.0, up], "scale": scale})
    return out


def items(thing: dict[str, Any], kind: str) -> list[dict[str, Any]]:
    """The entries of a rule of this kind for a thing of the work."""
    raw = thing.get(kind)
    return [raw] if isinstance(raw, dict) else list(raw or [])
