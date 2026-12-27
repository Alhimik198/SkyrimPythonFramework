# SKSE plugins

## Ask for a door for tests
A plugin that can be asked is tested ten times faster than one that must be watched. Worth adding (or asking the author for), as plain C exports:

```cpp
extern "C" __declspec(dllexport) int  MyMod_GetStatsJson(char* buf, int size);      // bytes written; state, counters, reasons for refusals
extern "C" __declspec(dllexport) bool MyMod_SetOption(const char* name, float v);   // memory only, never the INI
extern "C" __declspec(dllexport) bool MyMod_SetEnabled(bool on);                    // A/B in one run
extern "C" __declspec(dllexport) void MyMod_Rescan();
```

- The caller is not on the game thread: copy a snapshot under a lock for reading, queue engine work with `SKSE::GetTaskInterface()->AddTask`.
- Count **why not**: `skipped_combat`, `skipped_package`, `no_target`. Zero results with reasons lead to the bug at once.
- Report version and commit in the JSON and the first lines of the log.

In the game:

```python
exec(open(r"<skill>/scripts/native.py", encoding="utf8").read(), globals())
P = Plugin("MyMod.dll"); print(P.json("MyMod_GetStatsJson"))
P.option("MyMod_SetOption", "fRange", 900)
```

Plugins with an SPF bridge answer `spf.invoke_plugin_command("Name", "command", {...})` instead.

## Order of checks
1. `skse64.log`: loaded. The mod's log: version, settings read, hooks installed, no errors.
2. Settings: a fresh INI is created, an old one is kept or migrated, a nonsense value does no harm.
3. The feature: works, and does nothing where it should do nothing.
4. New game / load / load over a running game / two loads in a row / death. State from the save before must be gone.
5. Save, restart, load: what was stored comes back. Then load a save made without the mod.
6. Cells: interior, town, wilderness; fast travel; through a door in the middle of the action.
7. Menus, pause, console, alt-tab.
8. With the mod off: did the save survive.

## Reading the code beside the game
When the log says "done" and nothing is seen, suspect in this order: wrong object or cell, order accepted and replaced at once by the game (AI packages, animation graph), wrong thread or moment, wrong version of an address. An actor obeys its package choice: a package put on from outside lives until the next evaluation. Offsets and flags: prove them on two known objects (one that has the property, one that has not) before relying on them.

Licence note: a DLL built on CommonLibSSE NG of alandtse (GPL-3.0-or-later) must itself be released under the GPL.
