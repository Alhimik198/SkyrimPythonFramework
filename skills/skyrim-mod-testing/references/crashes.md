# Crashes, freezes, broken saves

## Is it a crash?
`game_ctl.py status`. Closed + fresh `crash-*.log`: yes. Closed, no log: closed by itself, out of memory, or a crash before the logger was up. Alive but silent: loading, a message box, idle mode, or a deadlock (0 % CPU for minutes; look at the last line of each log).

## Reading the log
`game_ctl.py crash 1 --dll MyMod`.
- **Call stack from the top**: the first line that is not the game or the system is the suspect, not the culprit. A DLL named only in the register or stack dump is weak evidence. A DLL in the list of modules is none.
- Names and FormIDs in registers and stack ("Character", "Hulda", `*.nif`) tell what was being worked on. A mesh or texture there: suspect the asset.
- `EXCEPTION_ACCESS_VIOLATION` near `0x0`: a null object, unloaded or deleted meanwhile. Near a large number: freed memory, often a thread.
- Look up the address library id (`-> 25850+0x11A`) to learn the function. The clock in the log may be UTC.
- Compare with older logs: the same stack before the build was installed means it is not the build.

## Proving it
1. Repeat with the same steps, three times. Write the steps down.
2. The mod off, the same steps. Then the previous build (`restore`).
3. Narrow: options off one by one, half of the suspects at a time. Never sort the user's load order for that; use `disable` and put back.
4. Fixed = the steps that crashed pass several times, and the old build still crashes.

## Typical causes in plugins
Pointers kept over a cell or save change (keep handles or FormIDs); engine calls from another thread; form tables read while loading; hooks on the wrong runtime; a vtable slot shared by other classes; work on an NPC whose 3D is not loaded.

## Saves
Crash on load only of saves made with the mod: serialization. Test an empty record, a truncated one, a FormID whose plugin is gone, an old version of the record. The co-save is the `.skse` beside the `.ess`. Copy before every experiment.
