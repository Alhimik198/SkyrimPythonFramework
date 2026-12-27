# Speed, stutter, load

1. **Is a limiter on?** ENB (`EnableFPSLimit`), SSE Display Tweaks, VSync, the driver. With 60 fps capped every mod "costs nothing". Lifting the cap means the user's files: ask, change one key, put back. Over 60 fps physics may go wild: only while measuring.
2. **Same place, look, hour, weather; no menus; the window in front.** Wait 20 s after loading.
3. `frames(5)` of the prelude: fps, median, p99, worst, hitches. It holds the scripts for that time. Run it A B A B at least twice each: the difference must be larger than A against A.
4. Standing still shows the average, **running and entering cells shows hitches**: a fixed course (`pl.go` between two markers), the same each time; report the worst frames and how many are over 50 ms.
5. `python scripts/load.py 20`: GPU %, clock, watts, VRAM (NVIDIA), CPU cores used by the game. GPU at 100 %: the picture is the limit; lower with bad fps: the main thread.
6. A lower clock at the same fps is a real saving that fps does not show under a cap.
7. Memory: VRAM and the process before and after half an hour or ten cell changes. Growth that does not come back is a leak.
8. SPF scripts: `spf_menu show tab=performance`, `spf.get_perf_snapshot()`.

A steady ~0.3 fps is not the mod: the game idles because the person is away or the window is in the background.

Report: numbers of both states, how many runs, what was fixed, what was not measured. "1.5 % faster in one spot" is not "faster".
