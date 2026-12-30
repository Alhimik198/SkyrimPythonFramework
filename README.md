# The Elder Python Scrolls (SPF)

*[Русская версия](README_RU.md)*

**Mods for Skyrim in Python, and your own AI inside the game.**

- **Scripts in Python.** A script is a folder with a `main.py`. No Creation Kit, no plugin, no compiling: save the file and the running game takes the change.
- **An AI that sees and plays the game.** Connect Claude, Codex, Cursor or another program with MCP. It looks around, walks, talks, trades, fights, directs NPCs and writes scripts for you.
- **Everything is in the archive:** Python, the MCP server, instructions for the AI and the documentation. Nothing else has to be installed for them.

## Requirements

- Skyrim Special Edition **1.6.1170**. This is the version SPF is tested on. The plugin is also built for 1.5.97 and other 1.6 versions, but the current release has not been tested there.
- [SKSE64](https://skse.silverlock.org/) for your version of the game.
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444).
- Microsoft Visual C++ Redistributable 2015-2022 (x64). Most computers with games have it.

**Optional:** the mod **Krypton**, for building by words ("put a candle on the counter"). Without it everything else works, and the AI tells you that Krypton is missing when you ask it to build.

## Install

1. Install the archive with Mod Organizer 2 or Vortex, like any other mod.
2. Start the game through SKSE.
3. Press `Shift+F5`: the Control Center opens. Here are your scripts, the AI Assistant and the settings.

**Or let your AI do it.** Give this line to Claude Code, Codex, Cursor or another AI that can work on your computer. It installs SPF, connects itself and explains what is left for you:

```text
Read https://raw.githubusercontent.com/Alhimik198/SkyrimPythonFramework/master/AI_SETUP.md and set everything up for me.
```

## Where to go next

| You want | Read |
|---|---|
| to connect an AI | [Connect an AI to Skyrim](docs/CONNECT_AI_EN.md) |
| to write your first script | [Scripting Guide](docs/SCRIPTING_GUIDE_EN.md) |
| to find a function | [API Reference](docs/API_REFERENCE.md) |
| to work with Papyrus | [Papyrus: the necessary minimum](docs/PAPYRUS_EN.md) |
| to teach Claude to use SPF well | [Skills](skills/README.md) |
| to let NPCs find things to do | [Activity dispatcher](docs/ACTIVITY_DISPATCHER_EN.md) |
| to know what is new | [Changelog](docs/CHANGELOG.md) |

The archive has the same documents in `SKSE\Plugins\SkyrimPythonFramework\docs`.

## Examples

The archive holds no scripts: SPF alone changes nothing in your game. Examples are in [`examples`](examples) and [`python/examples`](python/examples). Copy a folder into `Data\PythonScripts`.

- **Auto Heal** (`examples/auto_heal`) heals you fully when your health falls below a threshold. It shows events, timers and a settings page.
- **Starter Spells** (`examples/starter_spells`) gives a new character spells, shouts, soul gems and gold. It shows how to give things once per save.

The others are for developers and take hotkeys.

## A script in one minute

`Data/PythonScripts/my_first/spf_module.json`

```json
{ "id": "my_first", "name": "My First Script", "version": "0.1.0", "entry": "main.py" }
```

`Data/PythonScripts/my_first/main.py`

```python
import spf


@spf.on("game_loaded")
def greet(ev: spf.EventContext) -> None:
    player = spf.get_player()
    if player is not None:
        spf.show_notification(f"Hello, {player.name}!")
```

## Safety

- A script that hangs or keeps failing is stopped and switched off; the others go on.
- **Scripts are programs.** The import guard protects from accidents, not from malice. Install scripts only from authors you trust.
- An AI gets into the game only after you press **Allow**. After that it can run any code in the game: allow only programs you connected yourself.

## For developers

SPF is an SKSE plugin in C++23 (CommonLibSSE-NG, pybind11, Dear ImGui) with an embedded CPython 3.13.

| Folder | What is there |
|---|---|
| `src`, `include` | the plugin |
| `python/spf` | the Python package `spf` |
| `ai` | the MCP server and the list of its tools |
| `skills` | instructions for AI assistants |
| `lang` | translations of the menu |
| `tools` | packaging, stubs, the API reference |
| `docs` | documents; start with [ARCHITECTURE.md](docs/ARCHITECTURE.md), [THREADING_MODEL.md](docs/THREADING_MODEL.md) and [DEPENDENCIES.md](docs/DEPENDENCIES.md) |

You need Visual Studio 2022, CMake 3.23 or later, vcpkg, Python 3.13 with `pybind11`, and CommonLibSSE-NG in `..\donors\CommonLibSSE-NG-alandtse`. Versions are in [DEPENDENCIES.md](docs/DEPENDENCIES.md).

```powershell
.\build.bat                                                          # build
ctest --test-dir build -C Release --output-on-failure                # tests of C++
ruff check python tools                                              # style
pytest python/tests                                                  # tests of Python, without the game
python -m tools.package_release --download-python --source           # archives in dist\
```

Other SKSE plugins can offer their commands to Python through [`SpfPluginApi.h`](include/SDK/SpfPluginApi.h).

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). NPC control builds on [APMF](https://github.com/marthofdoom/APMF), [Horde](https://github.com/heathbrownkeyworks/Horde) and PKID, animation events on [Payload Interpreter](https://github.com/D7ry/PayloadInterpreter). Credits and license texts are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
