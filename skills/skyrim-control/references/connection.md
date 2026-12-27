# Connection

SPF copies the MCP server to `%LOCALAPPDATA%\TheElderPythonScrolls\ai` when the game first reaches the main menu.

Connect: in the game **Shift+F5**, tab **AI Assistant**, **Connect…** beside the program. By hand for Claude Code:

```powershell
claude mcp add --scope user --transport stdio skyrim -- "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py"
```

A running session sees new tools only after a restart of the AI program. The first call opens a question in the game; only the player presses Allow, once and for good. It is not shown in the main menu.

## Without MCP tools: a terminal

```powershell
& "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py" --check
& "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py" --run script.py -t 60
```

`--run -` reads the code from stdin. Same namespace rules as `spf_run_python`. Exit code 0: done, 1: an error or no answer. It asks for permission as `spf-developer`.

## No answer

| Sign | Meaning |
|---|---|
| "Skyrim is not running" and there is no `SkyrimSE.exe` | start through SKSE (Mod Organizer) |
| Process lives, a fresh crash log | the crash reporter holds it: read the log |
| Process lives, no crash log, just teleported or loaded | loading; wait 20-40 s and call `spf_status` |
| "Skyrim runs but does not answer" | the same; the call was withdrawn, send it again. Older versions said "not running" here, though the game was only loading |
| Steady ~0.3 fps, reads give `None` | idle mode: the player is away or the window lost focus. `bAlwaysActive=1` in `[General]` of Skyrim.ini, display sleep off |
| Only `spf.load_game` works | the main menu. `spf.load_game("<save name without extension>")` works there, other requests time out |
| "Busy" | another program holds the control: Stop on the AI Assistant tab |
| Names have vanished (`NameError`) | the game restarted or `lib/spf` was reloaded: load prelude.py again |
| A request was cut off | a file in `lib/spf` or in a module changed: reload, wait ~8 s |

Logs: `Documents\My Games\Skyrim Special Edition\SKSE\SkyrimPythonFramework.log`. Pictures: `SPF_Screenshots` beside it.
