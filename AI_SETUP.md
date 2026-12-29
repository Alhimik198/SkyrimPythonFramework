# Set up The Elder Python Scrolls: instructions for an AI agent

**For the player.** Give this file to an AI that can run commands on your computer (Claude Code, Codex, Cursor and others) and write: *"Read this file and set everything up for me."* A link is enough:

`https://raw.githubusercontent.com/Alhimik198/SkyrimPythonFramework/master/AI_SETUP.md`

An AI in a plain chat, without access to your computer, can only read the steps to you. Everything below is written for the AI.

---

You are going to connect yourself to the player's Skyrim through The Elder Python Scrolls (SPF): an SKSE plugin with its own Python and an MCP server named `skyrim`. Work through the steps in order. Each one ends with **Done when**: check it yourself and do not go on before it is true.

## Rules

1. Speak the player's language, in short plain sentences. They may never have seen a terminal. Do yourself what you can; ask only for what needs their hands.
2. Look before you change. If a step is already done, say so and skip it.
3. **Ask first** before you download, install, overwrite or delete anything. One question for the whole plan is enough; a new kind of change needs a new question.
4. Never overwrite the player's `SkyrimPythonFramework.ini`, scripts, saves or the settings of their AI programs as a whole. Copy a file before you change it.
5. Do not close the game, Mod Organizer 2 or Vortex: ask the player to do it. Mod Organizer must be closed while its files are changed.
6. The question **Allow** in the game belongs to the player. Never press it for them, and never edit the file that stores the answer.
7. Download only from the addresses in this file. Nexus Mods needs the player's own account: give them the link and wait.
8. Do not send names, paths or logs of the player anywhere.
9. If a check fails twice, stop repeating it. Go to [When something fails](#when-something-fails).

Commands are for Windows PowerShell. SPF works on Windows only.

## Step 1. Find out what there is

Ask the player these things in one message, and look up yourself whatever you can:

- **Which folder is the game in?** You need the folder with `SkyrimSE.exe`. The registry and Steam can point to another copy, so show the path you found and let the player confirm it.
- **How do they install mods:** Mod Organizer 2, Vortex or by hand? For Mod Organizer you need its folder `mods`. For a portable copy it is beside `ModOrganizer.exe`; otherwise look at `base_directory` in `%LOCALAPPDATA%\ModOrganizer\<name>\ModOrganizer.ini`.
- **Which AI programs** should be connected: you alone, or others too?
- **Do they want extras:** talking to the AI by voice, a voice for the AI, building by words? See step 8.

```powershell
$game = "C:\path\to\Skyrim Special Edition"        # confirmed by the player
$mods = "C:\path\to\MO2\mods"                      # only with Mod Organizer 2
(Get-Item "$game\SkyrimSE.exe").VersionInfo.FileVersion
```

**Done when** you know the folder of the game, its version and the way mods are installed.

## Step 2. Check the requirements

| What | How to check | If it is missing |
|---|---|---|
| Skyrim SE **1.6.1170** | the command above says `1.6.1170.0` | SPF is tested on this version only. On 1.5.97 or another 1.6 it may work: tell the player and let them decide |
| **SKSE64** for exactly this version | `skse64_loader.exe` and `skse64_1_6_1170.dll` in the folder of the game; some mod lists start it in another way | the player gets it from https://skse.silverlock.org/ |
| **Address Library** | `versionlib-1-6-1170-0.bin` in a folder `SKSE\Plugins`, of `Data` or of a mod | the player installs https://www.nexusmods.com/skyrimspecialedition/mods/32444 , the file for their version |
| **Visual C++ 2015-2022 x64** | the last command below prints a version | https://aka.ms/vs/17/release/vc_redist.x64.exe |

```powershell
Test-Path "$game\skse64_loader.exe", "$game\skse64_1_6_1170.dll"
Get-ChildItem "$game\Data\SKSE\Plugins" -Filter "versionlib*.bin" -ErrorAction SilentlyContinue
Get-ChildItem $mods -Directory | ForEach-Object { Get-ChildItem "$($_.FullName)\SKSE\Plugins" -Filter "versionlib*.bin" -ErrorAction SilentlyContinue }
(Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" -ErrorAction SilentlyContinue).Version
```

**Done when** all four are there. Python is **not** needed: SPF brings its own.

## Step 3. Install SPF

Skip this step if the player has SPF already: look for `SKSE\Plugins\SkyrimPythonFramework.dll` in `Data` and in the folders of mods. Offer an update if the release is newer.

Get the newest release and check it. The archive you need is named `TheElderPythonScrolls-<version>.zip`, not the one that ends with `-source`.

```powershell
$release = Invoke-RestMethod "https://api.github.com/repos/Alhimik198/SkyrimPythonFramework/releases/latest"
$asset = $release.assets | Where-Object { $_.name -match '^TheElderPythonScrolls-[\d.]+\.zip$' }
$zip = Join-Path ([Environment]::GetFolderPath("UserProfile")) "Downloads\$($asset.name)"
Invoke-WebRequest $asset.browser_download_url -OutFile $zip -UseBasicParsing
"sha256:" + (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() -eq $asset.digest    # must be True
```

Then, by the player's way:

- **Mod Organizer 2.** The surest way is by the player's hand: *Install a new mod from an archive*, choose the zip, confirm, tick the mod in the list. If they want you to do it: Mod Organizer is closed, unpack into a **new** folder of `mods`, then the player opens Mod Organizer and ticks the mod.

  ```powershell
  $target = "$mods\TheElderPythonScrolls"
  if (Test-Path $target) { "There already: this is an update, see below" } else { Expand-Archive $zip $target }
  ```
- **Vortex.** The player drags the zip into Vortex, installs, enables and deploys it.
- **By hand.** Unpack the zip into `Data`. Keep a list of the files, so that it can be taken out again.

**An update:** the game is closed. Copy the old folder of the mod somewhere else first. Replace its files with the new ones, then put back the player's `SKSE\Plugins\SkyrimPythonFramework.ini` and their own folders in `PythonScripts`.

**Done when** the folder of the mod (or `Data`) has `SKSE\Plugins\SkyrimPythonFramework.dll` and `SKSE\Plugins\SkyrimPythonFramework\ai\server.py`, and the mod is switched on.

## Step 4. Start the game once

Ask the player to start the game the usual way, through SKSE, and to wait for the **main menu**. SPF then prepares the files for AI programs in `%LOCALAPPDATA%\TheElderPythonScrolls`. The first start may take a minute longer.

```powershell
$ai = "$env:LOCALAPPDATA\TheElderPythonScrolls\ai"
Test-Path "$ai\python\python.exe", "$ai\python\python313.dll", "$ai\server.py"     # three times True
& "$ai\python\python.exe" "$ai\server.py" --check
```

**Done when** all three files are there and `--check` answers `The connection works`. With the game closed it says `The files are in place. The game is not running or does not answer.`: that is fine for step 5.

## Step 5. Connect the AI programs

See what is on the computer. The answer is a list with `found`, `connected` and `skills` for each program:

```powershell
& "$ai\python\python.exe" "$ai\server.py" --apps
```

Connect those the player wants. The command keeps the other servers in their settings:

```powershell
& "$ai\python\python.exe" "$ai\server.py" --connect claude-code     # or: codex, cursor
```

- **Claude Desktop:** the file `$ai\skyrim-spf.mcpb` is an extension. The player double-clicks it and presses **Install**.
- **Any other program with MCP** (stdio): add this to its settings, with the real path instead of `NAME`. Copy the file of settings first and keep what is in it.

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

**Done when** `--apps` shows `"connected": true` for Claude Code, Codex or Cursor. Claude Desktop always shows `false` there: look into its list of extensions.

## Step 6. Install the skills

Skills teach you to play and to write scripts without the usual mistakes.

```powershell
& "$ai\python\python.exe" "$ai\server.py" --install-skills
```

It works for Claude Code, Codex and Cursor, and keeps a copy of skills the player has changed. For Claude Desktop run `--zip-skill`: it prints the path of a zip that the player adds in the settings, on the page of skills. If your program has no skills, read these files yourself before you play:

- `%LOCALAPPDATA%\TheElderPythonScrolls\skills\skyrim-control\SKILL.md` and its folder `references`

**Done when** the command says that the skills are installed, or you have read the files.

## Step 7. Say hello in the game

1. New servers and skills are seen only by a **new session**. If you have no tools whose names begin with `spf_`, ask the player to restart the AI program and to write: *"Go on with AI_SETUP.md from step 7."* Tell them now where the file is.
2. The player loads a save. The question is not shown in the main menu.
3. Call `spf_status`. The game asks the player whether to let you in: they press **Allow**, once and for good.
4. Call `spf_look` and tell the player what you see. Say hello with `spf_say`.

**Done when** `spf_look` gave you a picture. The player has these keys:

| Key | What it does |
|---|---|
| `Shift+F5` | the menu of SPF: scripts, AI Assistant, settings |
| `Shift+F6` | a small window to write to you without leaving the game |
| hold `]` | speaks to you, when Whisper is installed (step 8) |
| any movement key | stops you and gives control back |

Offer to set `bAlwaysActive=1` in the section `[General]` of `Skyrim.ini` (in `Documents\My Games\Skyrim Special Edition`; Mod Organizer keeps its own copy in the profile). Without it the game stands still while the player is in your window.

## Step 8. Extras

Offer them, do not push them.

- **A voice for you.** Newer versions than 0.2.0 can say lines aloud with the voices of Windows: `Shift+F5`, tab **AI Assistant**. More voices: Windows settings, *Time & language*, *Speech*. If the tab has no such setting, the player's version is older.
- **Building by words** ("put a candle on the counter") needs the separate mod Krypton. If it is not there, `spf_build_find` says so. Everything else works without it.
- **Example scripts** Auto Heal and Starter Spells are in the archive, switched off. The player turns them on in the menu, on the tab **Scripts**.

### Talking to you by voice

The player holds `]`, waits for `Listening`, speaks and lets go: the words become text and come to you. It needs a version of SPF newer than 0.2.0 and Whisper, which is downloaded separately. First see whether this version has it:

```powershell
Test-Path "$ai\voice_setup.py"     # False: this version cannot do it yet, say so and go on
```

1. **Tell the player before you ask for their yes:** the sound is recognised on their own computer and the recording is deleted at once. The microphone is open only while the key is held. The **text** goes to the connected AI, so usually to the cloud of its maker, like everything they write to it.
2. **Let them choose.** Look at the graphics card with `(Get-CimInstance Win32_VideoController).Name`.

   | Kind | For | Download | A phrase takes |
   |---|---|---|---|
   | `quick` | any computer | 68 MB | about 2 s, but it sometimes mishears, above all rare words, names and a strong accent |
   | `best` | NVIDIA cards only | 1.24 GB; 1.6 GB on the disk, about 3.1 GB free while it installs | about 1 s |

3. **Install.** Always name the kind: without a word the command takes `best` by itself when there is an NVIDIA card. It shows no progress and `best` can take many minutes, so run it in the background or with a long time limit.

   ```powershell
   & "$ai\python\python.exe" "$ai\server.py" --voice-setup quick     # or: best
   ```
4. **Check.**

   ```powershell
   & "$ai\python\python.exe" "$ai\server.py" --voice-check
   ```

   The answer looks like `Whisper (quick) works, 2.0 s. A microphone is connected and allowed.` This records nothing: it only shows that the program runs and that Windows sees and allows a microphone. A wav file after the command is recognised too.
5. **What only the player can do:** allow the microphone in the Windows settings (*Privacy*, *Microphone*, also for desktop apps) and choose the right one as the default input in the sound settings.
6. **Try it.** The game notices Whisper by itself. A save is loaded and you are allowed in the game: the player holds `]`, waits for `Listening`, says a sentence (up to 29 s), lets go. If the words you get are odd or would do harm, ask before you act. You wait with `spf_wait`: it ends as soon as the words arrive. Answer with `spf_say`, `way` `voice`, in their language. Tell the player: an AI that has finished its turn does not hear them, the words wait for its next action in the game. For a long talk they write once: *"Stay in the game and wait for what I say."*

The key is changed on the tab **Settings** (*Talk to the AI (hold)*), the switch is on the tab **AI Assistant**. `--voice-remove` takes Whisper off the disk again.

**Done when** `--voice-check` says that Whisper works and that a microphone is allowed, and a sentence of the player has reached you.

## Step 9. Tell the player what you did

Short: what was installed and where, which programs are connected, which files you changed and where the copies are, what did not work. Then offer three things to try:

- "Look around and tell me who is here."
- "Walk to the innkeeper and ask about a room."
- "Make a script: guards greet me when I pass by."

## When something fails

Begin with `--check`, then read the log. `Documents` may be in OneDrive or on another drive:

```powershell
$logs = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "My Games\Skyrim Special Edition\SKSE"
Get-Content "$logs\SkyrimPythonFramework.log" -Tail 60 -Encoding UTF8
Get-Content "$logs\skse64.log" -Encoding UTF8 | Select-String "Python"
```

| What you see | Cause and cure |
|---|---|
| No `SkyrimPythonFramework.log` | SPF was not loaded: the mod is off, the game was started without SKSE, or SKSE is for another version. Look into `skse64.log` |
| The game stops with a message about Address Library | it is missing or for another version: step 2 |
| `skse64.log` says that the plugin could not be loaded | Visual C++ is missing, or the archive was not unpacked whole |
| The log says that Python was not found | the folder `SKSE\Plugins\SkyrimPythonFramework\python` is missing: install the archive again. Leave `python_home` in the ini empty |
| No folder `%LOCALAPPDATA%\TheElderPythonScrolls` | the game has not been in the main menu with SPF yet: step 4 |
| `Skyrim is not running`, but it is | another copy of the game runs, or it is loading. Wait a minute, then `--check` |
| `Waiting for the player's permission` | a save must be loaded; or `Shift+F5`, tab **AI Assistant**, button **Allow** |
| You have no `spf_*` tools | the AI program was not restarted, or it reads another file of settings: `--apps` |
| `Busy` | another AI is playing. The player presses **Stop** on the tab **AI Assistant** |
| `No microphone is connected or enabled in Windows.` or `Windows does not let programs use the microphone...` | step 8, *What only the player can do* |
| `Whisper was not installed: ...` | no network, too little space or a damaged file. What was half loaded is removed: just run it again |
| `The best kind needs an NVIDIA card: take quick.` | run `--voice-setup quick` |
| In the game: `Nothing was heard. Is this the right microphone?` | another microphone is the default one in Windows, or it is muted |
| In the game: `No words were understood.` | speak a little longer and closer; with an NVIDIA card offer `best` |
| The game crashed | the newest `crash-*.log` in the same folder names the plugin. Do not blame SPF, or clear it, without reading it |

Still stuck: tell the player plainly what works, what does not and what you tried, and offer https://github.com/Alhimik198/SkyrimPythonFramework/issues . Show them the text before anything is sent: logs contain the name of their Windows user.

## Take it out again

`--disconnect claude-code` (or `codex`, `cursor`) removes the server from a program; Claude Desktop removes it in its list of extensions. The skills are the folders `skyrim-control` and `skyrim-mod-testing` in the program's folder of skills. `--voice-remove` deletes Whisper. Then the player switches the mod off, and the folder `%LOCALAPPDATA%\TheElderPythonScrolls` can go. Scripts may have stored data in saves: SPF does not need them, and without SPF they do nothing.

## Read more

After the setup you will want these. In the player's language there are Russian versions of the first two.

| For what | Local copy in `SKSE\Plugins\SkyrimPythonFramework\docs` of the mod |
|---|---|
| the connection, for people | `CONNECT_AI_EN.md`, `CONNECT_AI.md` |
| writing scripts | `SCRIPTING_GUIDE_EN.md`, `SCRIPTING_GUIDE.md`; also by `spf_help` |
| every function | `API_REFERENCE.md` |
| Papyrus | `PAPYRUS_EN.md`, `PAPYRUS.md` |

A new script goes into `PythonScripts\<id>` of a mod **of the player's own**, not into the folder of SPF: an update could sweep it away. `spf_script create` puts a script beside the player's other scripts, but the very first one lands beside those of SPF. With Mod Organizer make an empty mod for scripts (for example `My Scripts`) and move the first one there while the game is closed.
