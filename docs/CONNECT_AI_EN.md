# Connect an AI to Skyrim

> **Draft.** This feature is not released yet. Button names and commands may change.

Your Claude or another AI will be able to see the game, walk, talk, trade, fight and write scripts for you. You do not need to install Python or anything else.

**You need:** Skyrim SE or AE with SPF installed, and an AI program that supports MCP. Claude Desktop, Claude Code, Codex and Cursor all do.

## In 2 minutes

### Step 1. Start the game with SPF once

Reaching the main menu is enough: SPF prepares the files for the connection.

### Step 2. Connect your program

**Claude Desktop**

1. In the game press `Shift+F5`, open the **AI Assistant** tab and press **Show the extension file**.
2. Double-click `skyrim-spf.mcpb` and press **Install**.

**Claude Code**

On the same tab press **Copy the command** and paste it into a terminal. It looks like this:

```powershell
claude mcp add --scope user --transport stdio skyrim -- "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py"
```

**Codex**

```powershell
codex mcp add skyrim -- "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py"
```

**Cursor and other programs**

Press **Copy the settings** and paste the block into the MCP settings file. For Cursor it is `.cursor\mcp.json` in your user folder. `NAME` will be the name of your folder:

```json
{
  "mcpServers": {
    "skyrim": {
      "type": "stdio",
      "command": "C:\\Users\\NAME\\AppData\\Local\\TheElderPythonScrolls\\ai\\python\\python.exe",
      "args": ["C:\\Users\\NAME\\AppData\\Local\\TheElderPythonScrolls\\ai\\server.py"]
    }
  }
}
```

Restart the AI program after connecting.

### Step 3. Allow access

Load a save and write to the AI: **"Look around in Skyrim"**. The game will ask whether to let it in. Press **Allow**. It will not ask again for this program.

## What to ask for

- "Look around and tell me who is here."
- "Walk to Hulda and ask about a room."
- "Sell what I do not need, but keep the weapons."
- "Find out why this NPC stands still."
- "Make a script: guards greet me when I pass by."

## Who is in control

- An icon is on the screen while the AI plays.
- Press any movement key and control returns to you.
- **Stop** on the AI Assistant tab ends everything at once.
- The same tab revokes a program's access or turns the assistant off.

Save the game before a long session with an AI: it can make mistakes, spend gold or get into a fight.

## What leaves the game

Screenshots, names, lines and the state of your character go to the AI you connected, under the rules of its developer. SPF sends them nowhere else.

An AI with access can run any code in the game. Allow only programs you connected yourself. The question protects from an accidental connection, not from malware on your computer.

## It does not work?

Start with **Test the connection** on the AI Assistant tab: it names the cause.

| What you see | What to do |
|---|---|
| The AI knows nothing about Skyrim | restart the AI program. In Claude Code check with `claude mcp get skyrim` |
| "The game is not running" | start Skyrim through SKSE. The framework does not work without it |
| "Waiting for the player's permission" | load a save: the question is not shown in the main menu |
| There was no question | open the AI Assistant tab: the program waits there, with an Allow button next to it |
| There is no extension file | start the game with SPF once, up to the main menu |
| The install window of Claude Desktop closed by itself | update the program, or connect with **Copy the settings** |
| "Busy" | another AI already controls the game. Press **Stop** and try again |
| The game barely answers while you are in another window | set `bAlwaysActive=1` in the `[General]` section of `Skyrim.ini` |

Still no luck? Attach `SkyrimPythonFramework.log` from `Documents\My Games\Skyrim Special Edition\SKSE` to your report.

## Disconnect

Turn the assistant off on the AI Assistant tab and remove the connection: in Claude Desktop from the list of extensions, in Claude Code with `claude mcp remove skyrim`, in Codex by deleting the `[mcp_servers.skyrim]` section from `.codex\config.toml` in your user folder.
