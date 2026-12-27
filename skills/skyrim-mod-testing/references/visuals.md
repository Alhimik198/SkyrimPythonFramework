# Meshes, textures, light, LOD, shaders

- **Same point, same look, same hour, same weather, two states.** Fix them: `set_position`, `pl.look`, `set_game_hour`, `set_time_scale(0)` or a small one, `force_weather(id)`; put back after. Best is a switch inside one run; a restart changes too much.
- Hang in the air for far views: `set_position` in first person and shoot soon, you fall. `spf.run_console("tcl")` holds you.
- Exposure adapts: wait 2-3 s after a turn or a change of hour. Move away the cursor and hide the HUD (`tm` in the console, again to show).
- Check **noon, dusk, night, overcast, snow and an interior**. Most differences show at dusk.
- Compare numbers as well as eyes. Mean brightness or colour of the same crop, A against B, with Pillow:
  ```python
  from PIL import Image, ImageStat; print(ImageStat.Stat(Image.open(p).convert("L").crop(box)).mean)
  ```
  Repeat A twice: the difference A-A is the noise (clouds, leaves, people).
- Flicker, popping and seams are motion: `spf_film`, or a row of pictures while walking slowly, not one still.
- ENB and similar work after the game: something may be in the depth buffer and not in the colour. Take the final frame (`window=True`) as the truth, and the plugin's probes for the cause. Parameters of ENB cannot be set from a foreign thread.
- Missing texture: purple; missing mesh: red triangle with "!"; dark face: FaceGen of another mod. Find the winner of the file conflict in MO2 before blaming the asset.
- NIF replaced but nothing changed: the cell keeps it. Leave the area, `spf.run_console("pcb")`, come back.
