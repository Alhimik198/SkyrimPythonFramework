"""Load of the machine while the game runs: GPU (nvidia-smi), and CPU cores used by the game.

python load.py SECONDS
"""

import ctypes
import statistics
import subprocess
import sys
import time
from ctypes import wintypes

from game_ctl import game_pid

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 20
pid = game_pid()
if not pid:
    raise SystemExit("the game is not running")
k = ctypes.windll.kernel32
k.OpenProcess.restype = wintypes.HANDLE
handle = wintypes.HANDLE(k.OpenProcess(0x1000, False, pid))


def cpu():
    t = [wintypes.FILETIME() for _ in range(4)]
    k.GetProcessTimes(handle, *[ctypes.byref(x) for x in t])
    return sum((x.dwHighDateTime << 32) + x.dwLowDateTime for x in t[2:]) / 1e7


start, spent = time.time(), cpu()
try:
    gpu = subprocess.Popen(
        "nvidia-smi --query-gpu=utilization.gpu,clocks.gr,power.draw,memory.used "
        "--format=csv,noheader,nounits -lms 250",
        stdout=subprocess.PIPE, text=True,
    )  # fmt: skip
except OSError:
    gpu = None
rows = []
while time.time() - start < seconds:
    if gpu is None:
        time.sleep(0.25)
        continue
    line = gpu.stdout.readline()
    if not line:
        gpu = None
        continue
    rows.append([float(x) for x in line.split(",")])
if gpu:
    gpu.kill()
if rows:
    for name, column in zip(
        ("GPU %", "GPU MHz", "GPU W", "VRAM MB"), zip(*rows, strict=True), strict=True
    ):
        mean = statistics.mean(column)
        print(f"{name}: mean {mean:.1f}, min {min(column):.0f}, max {max(column):.0f}")
print(f"CPU cores used by the game: {(cpu() - spent) / (time.time() - start):.2f}")
