# Pitfalls found in live sessions

Observed mainly on AE 1.6.1170 with a large mod list. Mark: (mods) = depends on the installed mods.

## Loading and links
- After entering a town the game may stall 20 s and the link reports "closed or frozen". Process alive + no new crash log = wait.
- Right after a door `spf.get_player()` is None for a second.
- After a teleport into a crowd leave 5 s before acting: body and hair mods morph many people at once and have crashed there (mods).
- The first walk after a load may see several "timed out (750 ms)" in a row; it recovers.
- `ExecuteCommand("qqq")` and `run_console` do nothing in the main menu.
- Teleport only with `spf.run_console("coc ...")`, never with `ConsoleUtil.ExecuteCommand("coc ...")`: the second crashes the game on returning to a cell (SkyrimSE+14DF6EB on 1.6.1170, a null in BSLightingShader; 0 of 3 against 1 of 1 in the same run). Such a crash log is not the fault of the mod under test.

## Player
- Pressing keys "for the main menu" inside a loaded game opens windows of mods. Check `spf.get_session_info()["in_game"]` first.
- `go` ending with `menu` in an inn: a waitress began a talk. `await shut()` and go on.
- A script or library reload kills the task that waits for an open `spf.ask` box: close the orphan with `pl.answer(n)`.
- Real mouse clicks fail while the person moves the mouse. Prefer commands. If you must: move, 0.3 s, button down, 0.15 s, up.
- Some interface mods draw their own craft, wait and item windows: the vanilla paths `_root.Menu` do not answer (mods).
- `coc` puts you at the cell's marker, which may be 3000 units from the village. Compare positions before saying "there is nothing here".

## NPCs
- An essential dummy never becomes a corpse; many bandit bases are essential in some lists (mods): check `is_dead`.
- An NPC that gives away what it wears stays undressed: remember and `equip_item`.
- Fights near a town kill named people. Load the save afterwards.
- Attack tests: an attack also hits bystanders and things; taking from somebody's rack is theft.
- `enable_ai(False)` and `set_dont_move` get into saves. For keeping still use `hold_position`.
- An NPC spawned and deleted in the same frame has crashed the game on old cores: leave a second.
- A summoned dragon takes off at once; `keep_looking` follows it.

## Test places
- Open ground, daylight, few people, no fine: e.g. the field by the farm under Whiterun (map marker `0x16373`). It still counts as the city; for wilderness `coc GuardianStones`.
- A busy interior with stairs, inner doors and people: The Bannered Mare (door inside `0x16072`, Hulda `0x1A66E`). Good for walking tests.
- Whiterun `coc WhiterunOrigin`, Dragonsreach `coc WhiterunDragonsreach`, Riverwood village centre 20300, -45300.

## Tools
- Do not name helper files like stdlib modules (`re.py`, `json.py`).
- Files the game writes into `Data` land in some mod folder under MO2. Write to a real path.
- Names in `spf_run_python` are global: a background task and your `a` or `T` collide. Use longer names for what lives on.
- `await` coroutines: `pl.press`, `pl.look_at`, `pl.close_menus`. Without it nothing happens and there is only a warning.
