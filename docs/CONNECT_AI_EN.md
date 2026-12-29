# Connect an AI to Skyrim

Your Claude or another AI will be able to see the game, walk, talk, trade, fight and write scripts for you. You do not need to install Python or anything else.

**You need:** Skyrim SE or AE with SPF installed, and an AI program that supports MCP. Claude Desktop, Claude Code, Codex and Cursor all do.

## The easiest way: let the AI do it

Give this line to an AI that can work on your computer (Claude Code, Codex, Cursor):

```text
Read https://raw.githubusercontent.com/Alhimik198/SkyrimPythonFramework/master/AI_SETUP.md and set everything up for me.
```

The same file is in the archive: `SKSE\Plugins\SkyrimPythonFramework\docs\AI_SETUP.md`. By hand it is quick too:

## In 2 minutes

### Step 1. Start the game with SPF once

Reaching the main menu is enough: SPF prepares the files for the connection.

### Step 2. Connect your program

In the game press `Shift+F5` and open the **AI Assistant** tab. It has a button for every program that SPF has found on the computer.

- **Claude Code, Codex, Cursor:** press **Connect…**. SPF does the rest.
- **Claude Desktop:** press **Claude Desktop**, double-click the file `skyrim-spf.mcpb` that it shows and press **Install**.

Restart the AI program if it was open.

<details>
<summary>Connect by hand, or connect another program</summary>

**Claude Code**

```powershell
claude mcp add --scope user --transport stdio skyrim -- "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py"
```

**Codex**

```powershell
codex mcp add skyrim -- "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\python\python.exe" "$env:LOCALAPPDATA\TheElderPythonScrolls\ai\server.py"
```

**Cursor and other programs**

Press **Copy the settings for other programs** and paste the block into the MCP settings file. For Cursor it is `.cursor\mcp.json` in your user folder. `NAME` will be the name of your folder:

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

</details>

### Step 3. Allow access

Load a save and write to the AI: **"Look around in Skyrim"**. The game will ask whether to let it in. Press **Allow**.

**You do this once.** From then on the program connects by itself each time you play, in any save and after updates of the mod.

## What to ask for

- "Look around and tell me who is here."
- "Walk to Hulda and ask about a room."
- "Sell what I do not need, but keep the weapons."
- "Find out why this NPC stands still."
- "Which mod placed this chest, and who sees me here?"
- "What has just happened? Watch the last seconds."
- "Put a candle and two mugs on the counter, and a stool at the fire." (needs the mod Krypton)
- "Let Sigurd sit down at a free table, eat and go back."
- "Watch Hulda and tell me whether her walk jerks."
- "Make a script: guards greet me when I pass by."
- "Which scripts are on? Make the fine smaller in the settings."

**Building needs Krypton.** It is a separate mod. Without it the AI answers that Krypton is missing; everything else works.

## Write to it from the game

Press **Shift+F6**: a small window opens over the game. Write a line and press Enter; Esc closes the window. The game goes on, and the AI goes on with what it is doing.

- The AI gets your line with the next answer from the game. The window shows "read by" then, and what the AI says to you.
- **Stop the AI** ends everything it is doing in the game at once.
- An AI that has finished its work does not hear you: programs of today cannot be woken from outside. The line waits until its next action here. To talk for longer, tell it once in its own chat: "stay in the game and wait for what I write".
- With several programs connected, each gets the line. Two chats of the same program count as one: the first to ask gets it.
- Your lines are not a permission for things that cannot be undone or that leave the game. The AI has to ask for these in its own chat.
- The key is on the **Settings** tab, the switch of the window on the **AI Assistant** tab. The window needs at least one allowed program; without it the key does nothing.

### Talk instead of writing

Hold **]**, wait for "Listening", speak, let go. The words become text and go to the AI like written ones. Any language: it is recognised by itself, and the AI is asked to answer in it, aloud.

This needs Whisper, which is not part of the mod. AI Assistant tab, **Download and install Whisper**:

| Choice | Size | For |
|---|---|---|
| Quick | 68 MB | any computer; a phrase takes 2 to 3 s, it sometimes mishears, above all rare words, names and a strong accent |
| Accurate | 1.2 GB (about 3 GB free while it installs) | NVIDIA cards; a phrase takes about a second |

Without the game: `python.exe server.py --voice-setup` (`quick` or `best` may follow), `--voice-check`, `--voice-remove` in `%LOCALAPPDATA%\TheElderPythonScrolls\ai` (its python is there too, in `python`).

Speech is recognised on your computer and the recording is deleted at once. Only your AI gets the text, so usually the cloud of its maker, like everything you write to it. You can speak for up to 29 seconds at a time. The microphone is the one chosen in Windows. The key is changed on the Settings tab.

## Skills for Claude

The folder of the mod has ready instructions that teach Claude to use SPF well: `SKSE\Plugins\SkyrimPythonFramework\skills`. `skyrim-control` is about playing, NPCs and scripts, `skyrim-mod-testing` about checking mods in the game. They are optional, but with them the AI makes far fewer mistakes.

On the **AI Assistant** tab press **Install the skills**, then start a new session of the program. It works for Claude Code, Codex and Cursor. After an update of the mod the button says **Update the skills**; skills you have changed yourself are kept in a backup.

**Claude Desktop** takes them by hand: press **Skill for Claude Desktop** and add the zip file it shows in the settings of the program, on the page of skills.

## Who is in control

- While the AI plays, the top of the screen tells what it does. All its actions are listed on the AI Assistant tab.
- When somebody attacks or speaks to you, the AI breaks off its walk or wait and deals with that first.
- Press any movement key and control returns to you.
- **Stop** on the AI Assistant tab ends everything at once.
- The same tab revokes a program's access or turns the assistant off.

Save the game before a long session with an AI: it can make mistakes, spend gold or get into a fight.

## What leaves the game

While the AI works, SPF keeps the last 6 seconds of the game in memory as small frames. They reach the disk and the AI only when it asks to see them; three minutes after its last command the recording ends.

Screenshots, names, lines and the state of your character go to the AI you connected, under the rules of its developer. SPF sends them nowhere else.

An AI with access can run any code in the game. Allow only programs you connected yourself. The question protects from an accidental connection, not from malware on your computer.

## It does not work?

Start with **Test the connection** on the AI Assistant tab: it names the cause.

| What you see | What to do |
|---|---|
| The AI knows nothing about Skyrim | restart the AI program. In Claude Code check with `claude mcp get skyrim` |
| "Skyrim is not running" | start Skyrim through SKSE. The framework does not work without it |
| "Waiting for the player's permission" | load a save: the question is not shown in the main menu |
| There was no question | open the AI Assistant tab: the program waits there, with an Allow button next to it |
| There is no extension file | start the game with SPF once, up to the main menu |
| The AI stops when I press a movement key | as intended. Turn it off with "My movement keys stop it" |
| The install window of Claude Desktop closed by itself | update the program, or press **Copy the settings for other programs** and paste them into the settings file of Claude Desktop |
| "Busy" | another AI already controls the game. Press **Stop** and try again |
| The game barely answers while you are in another window | set `bAlwaysActive=1` in the `[General]` section of `Skyrim.ini` |

Still no luck? Attach `SkyrimPythonFramework.log` from `Documents\My Games\Skyrim Special Edition\SKSE` to your report.

## Disconnect

Clear **Assistant on** on the AI Assistant tab. To remove the connection, press **Disconnect** there, or by hand: in Claude Desktop from the list of extensions, in Claude Code with `claude mcp remove skyrim --scope user`, in Codex by deleting the `[mcp_servers.skyrim]` section from `.codex\config.toml` in your user folder.
