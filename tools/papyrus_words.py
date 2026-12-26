"""Words that mean the same in a question and in the names of Papyrus functions.

One group a line. The words up to the bar are what a person asks with, as the beginnings of words,
in English and Russian. The words after it are what the functions are called.
"""

from __future__ import annotations

_GROUPS = """
npc person people character нпс персонаж актёр актер человек людей люди | actor
near close around ближ рядом вокруг поблизост | closest nearest nearby range radius cell distance
find search scan look поиск найти найд искать | find scan get
distance far расстоян дистанц далеко | distance
smile face facial emotion expression mimic улыб лиц мимик эмоци выражен | expression phoneme mfg
mouth lips рот губ | phoneme expression
eye blink brow глаз морга бров век | modifier expression eye
hide invisible conceal спрят скры прят невидим | hide invisible visible toggle cull alpha sheathe
show display показ отобраз | show display visible
weapon sword оруж меч | weapon
sheathe holster draw убрать достать | draw sheathe weapon
undress strip раздет снять сним | unequip remove
dress wear equip надет одет одежд | equip worn armor
armor armour брон доспех | armor
sleep bed сон спит спать кроват | sleep
sit chair seat furniture сидит сесть стул мебел | sit furniture
save store remember keep сохран запомн хран | set save store value
load read прочит загруз | load read get
data value данн значен | value data
sound audio music звук музык | sound music play
volume громк | volume
rain snow storm дожд снег погод гроз | weather precipitation
wind ветер ветр | wind
blind deaf notice see spot stealth sneak слеп ослеп глух оглуш замеч | detect detecting detection
видит видн замет скрыт | detect detected detection los
follow companion ally следу спутник напарник | follower follow teammate
friend relation дружб отношен друг | relationship
carry hold pick lift нест нести поднят держ | grab pickup carry hold
drop throw брос | drop
gift present подар | gift
door gate двер ворот | open lock door
open откры | open
shut закры | close open
lock замок запер | lock
key press button клавиш кнопк нажат | key tap input
menu window list меню окно список | menu open
text letter write текст надпис | text string input
light dark lamp свет темн освещ | light
warm cold frost тепл холод | warmth cold
camera камер | camera
size big small scale размер масштаб | scale
speed fast slow скорост быстр медлен | speed
walk move travel go идти ходьб движен путь | path move
teleport телепорт перенест | move
turn rotate face поверн поворот | angle heading rotation
head neck голов | head headtrack
animation gesture pose анимац жест поз | animation idle play
hug hand рукопожат объят | synced animation paired
package behaviour ai пакет поведен | package override
scene quest сцен задан квест | scene quest alias
important essential protect важн бессмерт | essential vip protected
arrow bow shoot стрел лук выстрел | arrow launch ammo
spell magic cast заклин маги колд | spell magic cast launch
effect эффект | effect shader art
fight combat enemy бой враг драк | combat hostile
kill die death dead corpse убит мертв смерт труп | dead kill death
health hp heal здоров лечен | value health heal
freeze stop still замер застыв останов | freeze stop paralyze
fade black затемн | fade
ground floor surface земл поверхн пол | surface material land
time hour date время час дата | time hour
gold money price золот деньг цен | gold value
inventory bag item инвентар предмет вещ | item inventory form
name title имя назван | name
faction guild фракц гильд | faction
race sex gender рас | race sex
body bone node skeleton тел кост узел | node bone
physics breast jiggle физик | physics
command console команд консол | command console
json file файл | json file
array many массив | array list
random случайн | random
player игрок герой | player
"""

_STOP = """
a an the of to in on for is are be do does how what which with by from and or my me any all function
функция функцию в во на из для и или как что кто с со у по ли все
"""
STOP = frozenset(_STOP.split())

_PAIRS = [
    (tuple(left.split()), frozenset(right.split()))
    for left, right in (line.split("|") for line in _GROUPS.strip().splitlines())
]


def _asks(word: str, start: str) -> bool:
    """Does a word of a question begin like this? Short English beginnings must be the word."""
    if start.isascii() and len(start) < 4:
        return word in (start, start + "s")
    return word.startswith(start)


def meanings(word: str) -> frozenset[str]:
    """What the functions may be called that do this."""
    found = [names for starts, names in _PAIRS if any(_asks(word, start) for start in starts)]
    return frozenset[str]().union(*found)
