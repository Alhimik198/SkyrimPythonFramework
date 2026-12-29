# Papyrus and SPF: the necessary minimum

*[Русская версия](PAPYRUS.md)*

**You can write whole mods in Python and never touch Papyrus.** You need this page in two cases:

- your Python script wants a function that only Papyrus has, or one of another mod ([Python calls Papyrus](#python-calls-papyrus));
- you have a mod with Papyrus scripts and want to do the hard part in Python ([Papyrus calls Python](#papyrus-calls-python)).

## Python calls Papyrus

Nothing has to be compiled. Any function that is loaded in the game can be called by the name of its script:

```python
import spf


@spf.on("game_loaded")
async def demo(_ev: spf.EventContext) -> None:
    # a global function: Utility.RandomInt(1, 100)
    number = await spf.papyrus.script("Utility").RandomInt(1, 100)

    # a function of an object: the FormID and the type of the script
    player = spf.papyrus.bind(spf.PLAYER_FORM_ID, "Actor")
    level = await player.GetLevel()

    spf.show_notification(f"Level {level}, a random number: {number}")
```

- The answer takes some frames, so `await` it inside an `async` function.
- Pass all arguments, also the optional ones: their default values exist only in the `.psc` sources, which a player may not have.
- Functions of extensions (powerofthree's Papyrus Extender, PapyrusUtil and others) are called the same way. Without the mod, `await` raises an error. Name the mod in `uses_mods` of your manifest.
- What is there: `spf.papyrus.describe("Utility")` lists the functions of a script. The Control Center (`Shift+F5`) has a Papyrus Explorer on the tab for developers.

Python can also hear events of Papyrus, such as `OnActivate`: see section 17 of the [guide](SCRIPTING_GUIDE_EN.md#17-papyrus-calls-events-exports).

## Papyrus calls Python

### 1. The Python side

`Data/PythonScripts/my_mod/main.py`, next to a `spf_module.json` with `"id": "my_mod"`:

```python
import spf


@spf.papyrus_callable()  # Papyrus calls it "my_mod.price"
def price(level: int, is_friend: bool) -> int:
    return level * (5 if is_friend else 10)
```

### 2. The Papyrus side

`Data/Source/Scripts/MyModLever.psc`:

```papyrus
Scriptname MyModLever extends ObjectReference

Event OnActivate(ObjectReference akActionRef)
    If !SPF_Bridge.IsRuntimeReady()
        Return    ; Python is not running
    EndIf
    Int level = Game.GetPlayer().GetLevel()
    Int gold = SPF_Bridge.CallPythonInt("my_mod.price", "[" + level + ", true]")
    Debug.Notification("The price: " + gold)
EndEvent
```

- The arguments are one string with a JSON list. `true` and `false` are written in small letters; a form is passed as its number: `akActionRef.GetFormID()`.
- The script waits for the answer, like `Utility.Wait`.
- Take the function for the type you need: `CallPythonInt`, `CallPythonFloat`, `CallPythonBool`, `CallPythonString`, `CallPythonForm`. `CallPython` returns JSON.
- When the function is not there or fails, you get an empty value (`0`, `False`, `""`, `None`), not an error.
- When no answer is needed, send an event: `SPF_Bridge.EmitEvent("my_mod_lever", "{\"pulled\": true}")`. In Python it is caught by `@spf.on("my_mod_lever")`.

### 3. Compile

You need the **Creation Kit** (free on Steam): it brings the compiler and the sources of the game. If `Data\Source\Scripts` has no `Actor.psc`, unpack `Data\Scripts.zip` into `Data`. `SPF_Bridge.psc` is in the folder `Source\Scripts` of SPF.

Run this in the folder of the game and put your own path to the SPF mod into `$spf`:

```powershell
$spf = "C:\MO2\mods\TheElderPythonScrolls\Source\Scripts"
& ".\Papyrus Compiler\PapyrusCompiler.exe" "MyModLever.psc" -f="TESV_Papyrus_Flags.flg" -i="Data\Source\Scripts;$spf" -o="Data\Scripts"
```

The result is `Data\Scripts\MyModLever.pex`. Players need the `.pex`; the `.psc` is for authors.

### 4. Attach

A compiled script does nothing until it is attached to an object, a quest or an effect in the Creation Kit: that is what a plugin (`.esp`) is for. If you do not need one, do it in Python: `@spf.on("actor_activate")` hears activations without any plugin.

## It does not work?

| What you see | What to do |
|---|---|
| `unable to locate script SPF_Bridge` | the folder with `SPF_Bridge.psc` is missing after `-i=` |
| `Cannot open store for class "SPF_Bridge"` in the Papyrus log | SPF is off: its `SPF_Bridge.pex` is not in the game |
| The call always returns `0` or `""` | check the name (`<id of the module>.<function>`) and whether the module is on, then read `SkyrimPythonFramework.log` |
| Everything works on your PC only | name SPF and the other mods as requirements on the page of your mod |

How the bridge is built inside: [PAPYRUS_INTEGRATION.md](https://github.com/Alhimik198/SkyrimPythonFramework/blob/master/docs/PAPYRUS_INTEGRATION.md).
