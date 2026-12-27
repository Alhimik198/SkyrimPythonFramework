# Scripts that stay in the game

Search `spf_help` first; the guide has sections on every topic below.

`spf_script create script=my_mod name="My Mod" text=...` makes `PythonScripts/my_mod/main.py` + `spf_module.json`, loads it and answers with errors. By hand: put the folder in a mod of its own (under MO2 `mods/<your mod>/PythonScripts/<id>/`), it loads within seconds. Not into the framework's own mod: an update would mix them.

```json
{"id": "my_mod", "name": "My Mod", "version": "1.0", "entry": "main.py", "description": "What it does", "category": "NPC", "uses_mods": []}
```

```python
import spf

@spf.on("actor_hit")
def hit(ev: spf.EventContext) -> None:
    if ev.payload["target_is_player"]:
        answer(ev.payload["cause_id"])

@spf.async_task()
async def answer(npc: int) -> None:
    await spf.sleep(0.5)
    spf.show_notification(spf.tr("Ouch"))

@spf.on_hotkey("G")
def key(_ev) -> None: ...
```

- A handler has 2 s. Longer work belongs into `async_task`. Three timeouts or ten errors in a row put the script into quarantine.
- Saving a file reloads the module about 3 s later; variables are reset. Keep what matters in `spf.get_save_storage()` (this save) or `spf.get_global_storage()`.
- `game_loaded` does not come after a hot reload: do the same work in `on_load()` when `spf.get_player()` is not None.
- `game_saving`: put data into the storage before the first `await`; the game waits 300 ms at most.
- Settings for people: `McmPage`; read them where they are used, not once.
- English is the base language; translations in `lang/ru.json` beside the script; own messages through `spf.tr`.
- Before taking an NPC check it is free (`borrow_npcs` does). NPCs in the vanilla scenes for dropped things (`WIRemoveItem*`) belong to the game.
- Before writing a behaviour look how the game or a mod does it in Papyrus (`WI*` scripts, `.psc` of installed mods).
- Imports such as `ctypes`, `subprocess`, `threading` are blocked in scripts; they work in `spf_run_python`.
- Check: `spf_menu log script=...`, `spf_menu problems`, then the situation itself in the game, then once more after save and load, and after a reload in the middle of the action.
- A finished script: "Save as a mod" on its card makes an archive for Mod Organizer or Vortex.
