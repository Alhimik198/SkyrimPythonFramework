# Menus, HUD, input

- Windows drawn by a plugin (ImGui, D3D) are seen only with `window=True` or `spf_look windows: true`.
- Drive the window through the plugin's own commands or exports if there are any (open page, click at x,y, list elements). They work while the person uses the mouse and in the background.
- Vanilla and SkyUI menus: `pl.show_menu`, `pl.get_ui`, `pl.get_menu_items`, `pl.invoke_menu`.
- For every window look at: 16:9 and ultrawide if possible; interface scale smallest, 1.0, largest; the longest names; empty and very full lists; another language with long words and a non-Latin script; gamepad hints.
- **Read the list of elements and compute** what leaves the screen or overlaps, instead of searching with the eye; then one picture to confirm.
- Behaviour: opens in talks, in combat, on a horse, in the map? Pauses or not as meant? Esc and Tab close it? Keys do not leak to the game (the character attacks behind the window) and the game's keys do not leak in? Two windows at once? Sound?
- After closing: cursor gone, controls free, `menus() == []`.
- Prices, counts and weights against the game's own numbers (`bag()`, `get_menu_items`), not against what looks plausible.
- Looks, layouts and presets belong to the user: read and note them first, restore them exactly, compare afterwards.
- Pictures for a mod page: `await shot("name")`, HUD of tests hidden, one language everywhere, equal size. Never pictures with private names or paths in them.
