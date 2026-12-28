# The player: `spf.player` (`pl` in the prelude)

`await` everything marked *a*. A name works in place of a FormID.

## Walking

- *a* `pl.go(target, reach=120, timeout=90, keys=False, shake_off=False)` returns a `Walk`: true on arrival, else `.reason`: `timeout`, `stuck`, `no way`, `no door`, `gone`, `seated`, `menu`, `player`. Passes doors, also several. The game's AI leads first, keys take over where it gets stuck.
- About 300-400 units/s. Long ways in pieces or through `spf_go` + `spf_wait job`. `shake_off=True` when enemies follow, otherwise a fight slows the walk to a crawl.
- *a* `pl.go_through(door)`, *a* `pl.use(ref)`, *a* `pl.jump()`, *a* `pl.sneak(True)`.
- `pl.blocked(target)`: what stops a body on the straight way. `spf.find_path(a, b)`: is there a way (`.reachable`, `.note`).

## Teleport

- *a* `pl.appear(ref_or_point)`: onto a free place, waits for the loading. Use this one.
- `spf.move_to(0x14, door)` puts the body INSIDE the door; `spf.move_to_nearest_navmesh(0x14)` repairs it.
- `spf.set_position(0x14, x, y, z)`: exact point in the same world, for camera work.
- `spf.run_console("coc WhiterunOrigin")`: any cell by its editor id. Then `await loaded()` and 5 s more in a crowd. `coc` may land far from the village you mean: check the position.
- `pl.free_spots(near, count, room=90)`: places to stand for the player and for NPCs.

## View

- *a* `pl.look_at(target)`; `pl.look(yaw, pitch, glide=0.2)`: radians, yaw 0 = north, clockwise, pitch > 0 looks down.
- `pl.keep_looking(ref)` / `pl.stop_looking()`, `with pl.focus(ref):`.
- `pl.set_first_person(True)`. `await view(point, back, side, facing=..., name=...)` of the prelude walks round a point and takes the picture.
- After 2 min without keys the vanity camera circles and pictures are useless: `await no_vanity()` before long work, `no_vanity(False)` after.
- `pl.marks()`: what is on the screen and where (0..1). `pl.ahead()`: what the centre of the screen hits.

## Senses

`pl.about_me()`, `pl.look_around(1500)`, `pl.touching()`, `pl.listen()`, `pl.find("Hulda")`, `with pl.watch() as news: ... news.read()`.

## Keys and fighting

- *a* `pl.press("activate")`, *a* `pl.press("attack", 0.7)`, `with pl.holding("forward"):`. Keys go through the core: the window need not be in front. Plugins that poll Windows for keys do not see them.
- *a* `pl.fight(target, ranged=False)`, *a* `pl.attack(target, times=3, power=False)`, `shoot`, `block`, `shout`. True = the game confirmed the swing, not a hit: for hits listen to `actor_hit`.
- *a* `pl.strike(thing, times=1, weapon=0x12EB7, teleport=True)`: finds where to stand, aims, hits, stops when it breaks. Do not work out the place by hand. `.reason` tells why not. In one call with the proof: `async with trial(thing, 350) as t: r = await pl.strike(thing); await nap(2)`, then `print(r, t)`. The player must have the weapon: `spf.add_item(0x14, 0x12EB7, 1)`.
- `spf.draw_weapon(0x14, False)` before talking to guards.
- `brave()`: cannot be killed.

## Windows

- `pl.get_ui()`: `.menus`, `.is_paused`, `.message`, `.buttons`, `.topics`, `.subtitles`.
- `pl.answer(0)` or `pl.answer("Yes")`; *a* `pl.close_menus()`; `pl.show_menu("InventoryMenu")`.
- Any Scaleform menu: `call_menu(menu, method, ...)` (what the button calls in the game, the most robust), `invoke_menu(menu, path, ...)`, `get_menu_value`, `set_menu_value` (paths depend on the interface mod). Sleep/wait: `pl.invoke_menu("Sleep/Wait Menu", "_root.SleepWaitMenu_mc.onOKPress")`.
- Windows drawn by plugins (ImGui, own renderers) are invisible to `get_ui`: use `window=True` pictures and the plugin's own commands, `spf.invoke_plugin_command("Plugin", "command", {...})`.

## Things and trade

`pl.use_item(id)`, `pl.drop(id, n)`; *a* `pl.loot(chest)` then *a* `pl.take("gold", 50)` / `pl.put`; `pl.open_barter(npc)` then *a* `pl.buy("arrow", 20)` / `pl.sell(id)`; `pl.get_menu_items("BarterMenu")`. Taking from the chest of somebody else is theft and may start a fight.

## Talks

```python
talk = await pl.talk_to(0x1A66E)          # None: only a greeting, try again
if talk:
    async with talk:
        print([t.text for t in talk.topics]); print(await talk.say(0, skip=True))
```

Do not close a guard's arrest talk: the whole town attacks. Answer it; `spf.player_pay_crime_gold` makes peace.

## Speed

`pl.set_game_speed(2)`: always back to 1.0. Do not go high: walking overshoots and physics misbehave.

## Not possible yet

Riding, swimming, lockpicking, pickpocketing and crafting through their menus, gamepad, requests in the main menu except `load_game`.
