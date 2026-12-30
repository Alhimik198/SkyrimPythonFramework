# The activity dispatcher

[Русская версия](ACTIVITY_DISPATCHER.md)

How to let things to do find their own people. This page explains the idea, how it works and how to add an activity. The SPF functions under it are described in [SCRIPTING_GUIDE_EN.md](SCRIPTING_GUIDE_EN.md).

The dispatcher runs in the script `living_world` (version 0.2.0). That is an ordinary SPF script, not a part of the framework, and it is not in the SPF archive. Its core will move into SPF once it stops changing. Until then the names below may change.

## 1. The idea

A usual script starts from a person: take an NPC, decide what they want, find them a chair. Each such script searches for people and places again, and two scripts pull one person in two directions.

Here it is the other way round. **The world offers things to do:** food on a table calls the hungry, an idle forge calls the smith, an empty place on a table calls the waitress. A person only wants something more or less. The dispatcher brings the two together.

What you get:

- a new activity is one file, and the others know nothing about it;
- queues, promised places, rest, cancelling and giving people back are written once;
- whoever found no place waits and is the first to get the next one.

## 2. The parts

| Part | What it does |
|---|---|
| `core/people.py` | Looks around the player: who is here and who is free. Gives a `World` with a list of `Person` |
| `core/activity.py` | Describes an activity (`Activity`) and an offer (`Offer`) |
| `core/dispatcher.py` | Lets wishes grow, makes pairs, starts, cancels |
| `activities/` | One file for each activity: smith, sharpening. The list is `ALL` |
| `tavern/` | The inn: meals, serving, dishes and their way back |
| `main.py` | When to look, and the settings page |

The core knows no places, trades or inns. All of that is in the activities.

## 3. One step

Every 4 seconds:

1. **Look.** `look()` reads the people around the player in one batch (`spf.Batch`). There is no step while the player fights or the game does not answer.
2. **Wishes grow.** Each person has a number for each kind of wish (`need`). It grows by 1 in the time `again`, up to 2. Menus and loading do not count. At the first meeting it is random, 0.3 to 1, so that not everybody gets up at once.
3. **Who is ready.** The wish is at least 0.7 and the person is not resting.
4. **What there is.** Each activity that is switched on gives its offers. Promised places and those that failed lately are left out.
5. **Pairs** of a person and an offer get a score:

   ```
   score = wish × how well it fits − 0.5 × way / longest way
   ```

   Height counts three times: another floor is farther than it looks.
6. **One start.** The best pair is taken, only one in a step. Several people getting up at the same moment look like a drill.

Whoever found no place keeps the wish. It goes on growing, so the next place is theirs.

### Duties

An activity with `need = ""` is a duty, not a wish: its weight is always 1.5, it needs no rest and is done as long as there is work. This is how the waitress brings dishes back.

## 4. Who is left alone

`look()` skips the dead, the fighting, the alarmed, the sleeping, those who are not people, those in a scene and those under orders of another script. It also skips those whose package is business (`NpcAiState.busy`): an escort, an errand, a talk.

Companions of the player are skipped unless a setting allows them.

The same is checked again at the start by `spf.borrow_npcs(npc, idle_only=True)`: the person may have become busy since the look.

## 5. Places

A place is a reference: a chair, a dish, a forge. It is promised with `spf.reserve_place` before anybody moves, so two people do not walk to one chair. Other SPF scripts see the promise too.

- `Offer.only`: for one person alone, such as the chair they sit on already.
- `Offer.also`: a second place needed together with the first, such as a chair and the dish in front of it. Both are promised, or neither.

## 6. How an activity ends

`run()` returns a string. It goes into the log and decides what comes next.

| Result | What follows |
|---|---|
| begins with `done` | the wish drops to zero, the person rests |
| `occupied` | the place is not offered for 30 s |
| `blocked`, `stuck`, `timeout`, `refused`, `lost`, `no way` | the place is not offered for 240 s |
| anything else | the person was interrupted, the place is fine; they rest |

After each failure of the second and third rows the person waits 15 s, then 30, 60 and up to 120. Without this, somebody hemmed in would try one chair after another. A success resets the count.

This does not apply to duties: they count their failures themselves.

## 7. Cancelling and giving back

People are taken with `borrow_npcs`, so SPF returns them to their own life however it ends: the work is done, an error, a fight, the script is unloaded.

- `stop()`: end everything. The player went through a door, or the script was switched off.
- `recall(condition)`: call some people back, such as a companion the player has left behind.
- `forget()`: `stop()`, and forget the wishes too. Another save is being loaded.

Whatever else an activity changes in the world, it puts back itself. An eaten dish is only hidden. The record of it is in the save, and after 6 hours of the game it is on the table again.

## 8. Adding an activity

One file in `activities/` and one line in `ALL`. Its switch in the settings appears by itself.

```python
"""A broom by the wall calls somebody of the house."""

from __future__ import annotations

import random

import spf

from ..core.activity import Activity, Offer
from ..core.people import Person, World
from .places import furniture_near


class Sweep(Activity):
    id = "sweep"
    title = "Sweeping"  # translated in lang/
    need = "order"      # the same name = the same wish as another activity
    limit = 1           # people doing it at once
    reach = 1200.0      # nobody goes farther for it
    again = 600.0       # times of its own; None = those of the settings

    async def offers(self, world: World) -> list[Offer]:
        return [
            Offer(self, ref.form_id, ref.pos)
            for ref, _ in furniture_near(world, "sit", "MyBroomKeyword")
            if ref.form_id not in world.used
        ]

    def fits(self, person: Person, offer: Offer) -> float:
        return 0.0 if person.is_child or person.is_companion else 1.0

    async def run(self, who: spf.BorrowedNpc, offer: Offer) -> str:
        result = await who.sit_on(offer.place, timeout=40.0)
        if result != "arrived":
            return result
        await who.wait(random.uniform(15.0, 30.0))
        return "done"
```

`MyBroomKeyword` is invented: put in the keyword of real furniture.

Rules:

- `offers` is called every few seconds. Keep what stands still, as `furniture_near` does (20 s).
- `fits` is called for every pair and cannot wait. A question to the game costs up to a frame there, so remember the answers.
- 0 means "does not suit", 1 is usual, more than 1 is better than usual.
- Know people by factions and keywords, not by names: the game may be in any language.
- No answer from the game (`None`) is not a "no". Do not remember it.
- Do not take or release the person in `run`: the dispatcher does.

## 9. Settings

| Setting | Default | Meaning |
|---|---|---|
| `at_once` | 4 | people busy at once |
| `again` | 300 s | the time in which a wish grows by 1 |
| `rest` | 45 s | rest between two activities |
| `meal_again`, `meal_rest` | 150 s, 30 s | the same for meals |
| `bring_after` | 25 s | when the waitress brings back what was eaten |
| `companions` | off | whether companions eat |

## 10. What was tested

Version 0.2.0 in the live game, 30 December 2026:

- an inn, 8 minutes with meals sped up: 63 meals, 23 servings, no errors;
- the street by a smithy, 5 minutes: the smith finished 2 of 3, sharpening 5 of 5;
- leaving in the middle, save and load, reload of the script: places free, nobody stuck;
- 60 frames per second with the script and without it. The frame rate was at its limit, so the exact cost of the script is not known.

An earlier version ran for 36 minutes: 162 meals, 105 servings, no errors.

## 11. What is missing

- **Things for two.** One offer takes one person.
- **Urgency.** There is no rule "an event comes before daily life": a meal is not broken off for a fight nearby.
- **Long ways.** Only what is loaded around the player is seen. Nobody can be called from the other end of a town or through a door.
- **Animals.** `look()` takes only people.
- **Memory of people.** Wishes last until a save is loaded and are not written into it.
