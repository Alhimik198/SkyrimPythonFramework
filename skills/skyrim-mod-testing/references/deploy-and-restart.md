# Builds and restarts

## Before installing
- The game must be closed: DLLs, BSAs and ESPs are locked or read once. SPF scripts (`.py`) and most INI files that a mod re-reads need no restart. Translations, swf, meshes and textures: usually a reload of the menu, the cell or the save.
- Take the build from a folder that nobody rebuilds meanwhile (`builds/<commit>/`), and compare md5 after copying.
- Check that DLL and its data (INI, JSON, ESP, scripts) are of the same version. Copy only what changed. The user's INI stays; new keys are the mod's business to add.
- Two enabled mods may carry the same file: in MO2 the one with the higher priority wins. `find <mods> -name MyMod.dll` shows copies. `overwrite` beats them all.
- A file written into `overwrite` while the game runs (from outside, or by its full path from inside) is not seen through `Data` until the restart, and `Data` goes on showing the old copy. Seen with `overwrite` in MO2; read by the full path meanwhile.
- For VFS: running programs outside MO2 do not see the merged `Data`; read files from the mod folders.

## Mod Organizer 2
- `modlist.txt`: `+` on, `-` off, `*` foreign; the first line has the highest priority. Keep the CRLF line ends (`game_ctl.py` does). A running MO2 must be told: `ModOrganizer.exe refresh`.
- An ESP also needs a line `*Name.esp` in `plugins.txt`: safer to let the user tick it.
- `ModOrganizer.exe "moshortcut://:SKSE"` starts the executable titled SKSE of the open portable instance; for a named instance `moshortcut://Instance:SKSE`. Works while MO2 is open.
- Never start `SkyrimSE.exe` directly: no mods, no SKSE. If it happened, stop that process and start again.

## Waiting
- About 25-90 s to the main menu, more with many mods. `wait` accepts only a log written after `start`: an old log looks ready at once.
- In the main menu only `spf.load_game` works. Loading takes 10-40 s.
- No process and no crash log a minute after `start`: look at MO2's window (a question, a missing master) and at `skse64.log`, `skse64_loader.log`.
- A plugin is loaded? `game_ctl.py log skse64 -g mymod`: "loaded correctly", or why not (wrong runtime, missing dependency, address library).

## Closing
- `leave()` in a loaded game (ConsoleUtil). Without it `spf.run_console("qqq")`. In the main menu: keys or `kill`.
- Say it in the game first.

## Back
- `restore BACKUP` puts replaced files back and names the ones that were new.
- After the test: test keys in INI files back, mods as they were, `spf_test_*` saves deleted.
