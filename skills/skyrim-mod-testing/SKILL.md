---
name: skyrim-mod-testing
description: Test and debug a Skyrim SE/AE mod in the live game - install a build with a backup, switch mods in Mod Organizer 2, restart the game and load a save without touching the mouse, check behaviour, visuals, menus, saves and speed through SPF, read crash logs, report with evidence. Use when the user wants an SKSE plugin, SPF script, ESP, animation, texture, menu or gameplay mod checked in the game, a new DLL deployed, a crash or stutter explained, before/after pictures or FPS compared; in Russian "протестируй мод", "проверь в игре", "поставь сборку", "перезапусти скайрим", "игра вылетает", "разбери краш-лог", "замерь фпс", "сделай скриншоты до и после". Load skyrim-control too: it holds the way to drive the character.
---

# Testing a mod in the live game

Load **skyrim-control** first: it explains the `spf_*` tools and the helpers. This skill adds what is around the game: builds, restarts, evidence.

**Read `local.md` and `local.json` in this folder if they exist**: paths, habits and permissions of this machine. Without them copy `local.example.json` to `local.json` and set `mo2`. Without Mod Organizer the commands for mods do not apply: install by the user's own way.

## The loop

1. **Goal in one sentence**, in the user's words, and what would prove it. What must keep working counts too.
2. **Is this the right build?** Compare the md5 of the file with the installed one and find the version in the mod's log. Many "bugs" were an old DLL.
3. **Install** with a backup, game closed.
4. **Start, wait, load** the test save.
5. **Look first, measure second.** Reproduce the complaint before touching anything.
6. **Change one thing at a time.** Turn it off to see that the effect goes away: without a control nothing is proved.
7. **Report** what was seen, with numbers and pictures, and what was not checked.
8. **Put back** settings, time, weather, mods; tell the player.

Stop when the goal is met. Ten small polishings after "good enough" cost more than they give; say what is left and let the user choose.

## Outside of the game: `scripts/game_ctl.py`

`python "<this folder>/scripts/game_ctl.py" COMMAND` (any Python 3.12+):

| Command | What it does |
|---|---|
| `status` | process, SPF state, six newest logs and crash. Begin with it; for the mod's own log use `log NAME` |
| `mods WORDS`, `enable MOD`, `disable MOD` | the MO2 list; exact name for the switch |
| `install MOD FILE... --to SKSE/Plugins` | backup, copy, md5 |
| `restore BACKUP` | back to what was replaced |
| `start`, `wait -t 180`, `wait --loaded` | start through MO2, wait for a fresh SPF log |
| `kill` | only a game that hangs or sits in the main menu |
| `ini FILE SECTION KEY VALUE` | one key, everything else byte for byte |
| `log NAME -n 40 -g REGEX` | tail or search of an SKSE log |
| `crash [N] --dll NAME` | exception, call stack, lines about a plugin |
| `saves WORDS` | names ready for `spf.load_game` |

A whole restart, no mouse:

```python
# in the game (spf_run_python): say it, then close
tell("Closing the game for a new build", 4); leave()
```
```bash
python game_ctl.py status            # until "closed"
python game_ctl.py install "My Mod" build/MyMod.dll
python game_ctl.py start && python game_ctl.py wait
```
```python
spf.load_game("<name from saves>")   # works in the main menu
```
```bash
python game_ctl.py wait --loaded
```

Then load `prelude.py` again. Details, rules for files and what to do when it does not start: [references/deploy-and-restart.md](references/deploy-and-restart.md).

## Inside of the game

| Kind of mod | Read |
|---|---|
| SKSE plugin (C++) | [references/plugins.md](references/plugins.md): exports for tests, `scripts/native.py` |
| AI, behaviour, furniture, combat, animations, quests, items | [references/gameplay.md](references/gameplay.md) |
| Meshes, textures, light, LOD, shaders, ENB | [references/visuals.md](references/visuals.md) |
| Menus, HUD, input | [references/interface.md](references/interface.md) |
| Speed, stutter, memory, load | [references/measuring.md](references/measuring.md) |
| Crash, freeze, broken save | [references/crashes.md](references/crashes.md) |
| Several agents: one writes, one tests, one reviews | [references/teamwork.md](references/teamwork.md) |

`scripts/sheet.py OUT.jpg NAMES...` puts many screenshots on one picture: look at that, not at each file.

## Files that are not yours

- Never overwrite an INI, preset, `meta.ini` or script of the user as a whole. Change one key, keep a backup, say so.
- Never close Mod Organizer: it is the user's window.
- Test settings in memory (an export, a console command) are better than in files: they vanish by themselves.
- Never save over the user's saves; tests use names `spf_test_*` and are deleted after.
- Before closing, look whether the person has been playing (`saves`: a save newer than your test; or they are not where your test left them). Then `spf.save_game("spf_test_before")` first, and load that or their newest save at the end.
- Closing the game loses unsaved play: ask, unless the user (or `local.md`) allowed restarts.

## Honest results

- "Installed" is not "works", "queued" is not "seen", "no crash in 2 minutes" is not "stable". Say which one you have.
- When your own test was wrong (wrong place, menu open, limiter on, old log), say it and repeat.
- A thing that nobody has seen happen has not been tested, even if the log says it did.
- Report shape: goal met or not; what was done and seen (numbers, pictures); defects by weight, each with how to repeat it; not checked; state in which the game and files were left.
