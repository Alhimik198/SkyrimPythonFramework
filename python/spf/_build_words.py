"""Russian words of furnishing and what the English names of things call them."""

from __future__ import annotations

_PAIRS = """
алтарь: altar | амфора: urn | банка: jar | балка: beam | баннер: banner | барельеф: carving
бочка: barrel | бочонок: keg, cask | бревно: log | бревна: log | бутылка: bottle | бутыль: jug
ведро: bucket | веревка: rope | верстак: workbench | вешалка: rack | вино: wine | вода: water
ворота: gate | гроб: coffin | горшок: pot | гобелен: tapestry | гриб: mushroom | дверь: door
дерево: tree | доска: plank, board | дрова: firewood, woodpile | еда: food | жаровня: brazier
забор: fence | занавеска: curtain | зеркало: mirror | знамя: banner | зелье: potion | камень: rock
камин: fireplace | картина: painting | карта: map | кастрюля: pot | книга: book | клетка: cage
ковер: rug, carpet | колесо: wheel | колодец: well | колонна: column, pillar | копье: spear
корзина: basket | коробка: box | костер: campfire | котел: cauldron, kettle | кресло: chair, throne
кровать: bed | кружка: tankard, mug | кубок: goblet | кувшин: jug, pitcher | куст: bush, shrub
ладан: incense | лавка: bench | лампа: lamp, lantern | лестница: ladder, stairs | лодка: boat
ложка: spoon | лопата: shovel | мед: mead | мельница: mill | метла: broom | мешок: sack
миска: bowl | могила: grave | мост: bridge | наковальня: anvil | нож: knife | ограда: fence
палатка: tent | печь: oven | пень: stump | перо: quill | плуг: plow | полка: shelf | подушка: pillow
подсвечник: candlestick, candelabra | полено: firewood | прилавок: counter | решетка: grate
рог: horn | рыба: fish | свеча: candle | свечи: candle | свиток: scroll, paperroll | скамья: bench
сено: hay | скелет: skeleton | солома: straw, hay | статуя: statue | стена: wall | стог: haystack
стойка: counter, rack | стол: table | столик: endtable, table | столб: post, pillar | стул: chair
сундук: chest | сыр: cheese | табурет: stool | тарелка: plate | телега: cart | ткань: cloth
тотем: totem | трон: throne | трава: grass | тумба: endtable, nightstand | тумбочка: nightstand
урна: urn | факел: torch | флаг: flag, banner | фонарь: lantern | хлеб: bread | цветок: flower
цветы: flower | цепь: chain | череп: skull | чаша: bowl | чучело: mounted, dummy | шатер: tent
шкаф: wardrobe, cupboard | шкура: pelt, hide | щит: shield | ящик: crate | яблоко: apple
"""
_WORDS = {
    pair.split(":")[0].strip(): [w.strip() for w in pair.split(":")[1].split(",")]
    for line in _PAIRS.strip().splitlines()
    for pair in line.split("|")
}

ALSO = {
    "mug": ["tankard"], "cup": ["goblet", "tankard"], "picture": ["painting"], "lamp": ["lantern"],
    "carpet": ["rug"], "sofa": ["bench"], "cupboard": ["wardrobe"], "bonfire": ["campfire"],
    "couch": ["bench"], "torch": ["sconce"], "sack": ["bag"], "closet": ["wardrobe"],
}  # fmt: skip
"""What people say in English, and what the game calls it."""


def _same(one: str, other: str) -> bool:
    """The same word in another case or number: its endings differ."""
    stem = max(min(len(one), len(other)) - 2, min(3, len(other)))
    return abs(len(one) - len(other)) <= 2 and one[:stem] == other[:stem]


def english(word: str) -> list[str]:
    """The English words for a Russian one; [] when it is not known."""
    word = word.casefold().replace("ё", "е")
    if word in _WORDS:
        return _WORDS[word]
    near = [known for known in _WORDS if _same(word, known)]
    near.sort(key=lambda known: (-_common(word, known), len(known)))
    return _WORDS[near[0]] if near else []


def _common(one: str, other: str) -> int:
    return next((i for i, (a, b) in enumerate(zip(one, other, strict=False)) if a != b), len(one))
