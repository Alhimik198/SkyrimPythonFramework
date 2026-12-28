"""The outside of a live test: process, Mod Organizer 2, builds, logs, crashes. No packages.

    game_ctl.py status                       is it running, newest logs, crash logs, MO2
    game_ctl.py start                        start through MO2 (its window may stay open)
    game_ctl.py wait [--loaded] [-t 180]     until SPF is up (or until a save is loaded)
    game_ctl.py kill                         stop a game stuck in the main menu or hung
    game_ctl.py mods [WORDS]                 mods with their state (+ on, - off)
    game_ctl.py enable|disable MOD           edits modlist.txt with a backup and refreshes MO2
    game_ctl.py install MOD FILE... [--to SKSE/Plugins]   copy a build with a backup, prints md5
    game_ctl.py restore BACKUP               put a backup made by install back
    game_ctl.py ini FILE [SECTION] KEY VALUE change one key, keep the rest, with a backup
    game_ctl.py log NAME [-n 40] [-g REGEX]  tail of a log beside skse64.log
    game_ctl.py crash [N]                    the N-th newest crash log in short (1)
    game_ctl.py saves [WORDS]                newest saves, names ready for spf.load_game

Settings: local.json in the folder of the skill (see local.example.json) or SKYRIM_TEST_CONFIG.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
EXE = "SkyrimSE.exe"


def config() -> dict:
    path = Path(os.environ.get("SKYRIM_TEST_CONFIG", HERE / "local.json"))
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}


def skse_folder() -> Path:
    given = config().get("skse_logs")
    if given:
        return Path(given)
    import winreg

    key = r"Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders"
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key) as folders:
        docs = Path(os.path.expandvars(winreg.QueryValueEx(folders, "Personal")[0]))
    return docs / "My Games" / "Skyrim Special Edition" / "SKSE"


def mo2() -> Path:
    given = config().get("mo2")
    if not given:
        raise SystemExit('Set "mo2" in local.json: the folder with ModOrganizer.exe')
    return Path(given)


def modlist() -> Path:
    return mo2() / "profiles" / config().get("profile", "Default") / "modlist.txt"


def mods_folder() -> Path:
    return Path(config().get("mods") or mo2() / "mods")


def backups() -> Path:
    folder = Path(config().get("backups") or mo2() / "SPF_backups")
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def pid_of(name: str) -> int:
    out = subprocess.run(
        ["tasklist", "/fi", f"imagename eq {name}", "/fo", "csv", "/nh"], capture_output=True
    ).stdout.decode("ascii", "ignore")
    found = re.search(r'^"[^"]+","(\d+)"', out, re.M)
    return int(found[1]) if found else 0


def game_pid() -> int:
    return pid_of(EXE)


def closed() -> None:
    if game_pid():
        raise SystemExit("The game is running: close it first (its files are locked)")


def stamp() -> str:
    return time.strftime("%Y%m%d_%H%M%S")


def age(path: Path) -> str:
    s = int(time.time() - path.stat().st_mtime)
    return f"{s} s" if s < 120 else f"{s // 60} min" if s < 7200 else f"{s // 3600} h"


def md5(path: Path) -> str:
    return hashlib.md5(path.read_bytes()).hexdigest()


def crash_logs() -> list[Path]:
    folder = skse_folder()
    found = [*folder.glob("crash-*.log"), *(folder / "Crashlogs").glob("*.log")]
    return sorted(found, key=lambda p: p.stat().st_mtime, reverse=True)


def spf_log() -> Path:
    return skse_folder() / "SkyrimPythonFramework.log"


def spf_state() -> str:
    """'' = not up yet, 'up' = main menu, 'loaded' = a save is loaded. Each start: a new log."""
    with contextlib.suppress(OSError):
        text = spf_log().read_text(encoding="utf-8", errors="ignore")
        if "PostLoadGame ->" in text:
            return "loaded"
        if "bootstrap completed" in text:
            return "up"
    return ""


def status(_a) -> None:
    pid = game_pid()
    print(f"game: {'running, pid ' + str(pid) if pid else 'closed'}")
    if pid and spf_log().is_file():
        print(f"SPF: {spf_state() or 'not up yet'}, last line of its log {age(spf_log())} ago")
    if config().get("mo2"):
        print(f"MO2: {'open' if pid_of('ModOrganizer.exe') else 'closed'} ({mo2()})")
    logs = sorted(skse_folder().glob("*.log"), key=lambda p: p.stat().st_mtime, reverse=True)
    print("newest logs: " + ", ".join(f"{p.name} ({age(p)})" for p in logs[:6]))
    crash = crash_logs()
    print("newest crash: " + (f"{crash[0].name}, {age(crash[0])} ago" if crash else "none"))


def start(_a) -> None:
    closed()
    exe = config().get("executable", "SKSE")
    (backups() / ".started").write_text(str(time.time()))
    # Mod Organizer drops the command while it refreshes its lists (right after enable or disable)
    for _try in range(3):
        subprocess.Popen(
            [str(mo2() / "ModOrganizer.exe"), f"moshortcut://:{exe}"],
            cwd=mo2(),
            creationflags=0x00000208,  # its own group, no console
        )
        until = time.time() + 25
        while time.time() < until:
            if game_pid():
                print("started; now: game_ctl.py wait")
                return
            time.sleep(1)
    raise SystemExit("Mod Organizer did not start the game in 3 tries: look at its window")


def wait(a) -> None:
    mark = backups() / ".started"
    since = float(mark.read_text()) if mark.is_file() else 0
    want, end, seen = "loaded" if a.loaded else "up", time.time() + a.time, False
    while time.time() < end:
        running = bool(game_pid())
        if seen and not running:
            raise SystemExit("the game has closed: see game_ctl.py crash")
        seen = seen or running
        log = spf_log()
        # An old log of the run before looks ready at once: only a fresh one counts.
        if running and log.is_file() and log.stat().st_mtime > since:
            now = spf_state()
            if now == want or now == "loaded":
                print(now)
                return
        time.sleep(1)
    raise SystemExit(f"not {want} in {a.time} s")


def kill(_a) -> None:
    pid = game_pid()
    if pid:
        subprocess.run(["taskkill", "/f", "/pid", str(pid)], check=True)


def mods(a) -> None:
    for line in modlist().read_text(encoding="utf-8").splitlines():
        if line[:1] in "+-" and all(w.lower() in line.lower() for w in a.words):
            print(line)


def switch(name: str, on: bool) -> None:
    path = modlist()
    raw = path.read_bytes()
    old, new = (b"-", b"+") if on else (b"+", b"-")
    lines = raw.split(b"\n")
    for i, line in enumerate(lines):
        if line.rstrip(b"\r")[1:] == name.encode("utf-8") and line[:1] in (b"+", b"-"):
            if line[:1] == new:
                print("already so")
                return
            shutil.copy2(path, backups() / f"modlist.txt.{stamp()}")
            lines[i] = new + line[1:]
            path.write_bytes(b"\n".join(lines))
            break
    else:
        raise SystemExit(
            f'no mod with exactly this name: {name}. A folder made just now: "ModOrganizer.exe refresh" first'
        )
    if pid_of("ModOrganizer.exe"):
        subprocess.run([str(mo2() / "ModOrganizer.exe"), "refresh"], cwd=mo2(), timeout=60)
    print(f"{new.decode()}{name}" + ("; counts from the next start" if game_pid() else ""))


def install(a) -> None:
    mod = mods_folder() / a.mod
    if not mod.is_dir():
        raise SystemExit(f"no such mod folder: {mod}")
    files = [Path(f) for f in a.files]
    if missing := [str(f) for f in files if not f.is_file()]:
        raise SystemExit("no such file: " + ", ".join(missing))
    if any(f.suffix.lower() in (".dll", ".exe", ".bsa") for f in files):
        closed()
    if any(f.name.lower() == "meta.ini" for f in files):
        raise SystemExit("meta.ini belongs to MO2")
    target = mod / a.to
    keep = backups() / f"{re.sub(r'[^\w.-]+', '_', a.mod)}_{stamp()}"
    first, n = keep, 2
    while keep.exists():  # two installs in one second
        keep, n = first.with_name(f"{first.name}_{n}"), n + 1
    keep.mkdir()
    done = {"target": str(target), "replaced": [], "added": []}
    target.mkdir(parents=True, exist_ok=True)
    for f in files:
        there = target / f.name
        if there.is_file():
            shutil.copy2(there, keep / f.name)
            done["replaced"].append(f.name)
        else:
            done["added"].append(f.name)
    (keep / "backup.json").write_text(json.dumps(done, indent=2), encoding="utf-8")
    for f in files:
        shutil.copy2(f, target / f.name)
        same = md5(f) == md5(target / f.name)
        print(f"{f.name} {md5(f)} {'installed' if same else 'COPY DIFFERS'}")
    print(f"backup: {keep.name}")


def restore(a) -> None:
    keep = Path(a.backup) if Path(a.backup).is_dir() else backups() / a.backup
    done = json.loads((keep / "backup.json").read_text(encoding="utf-8"))
    closed()
    for name in done["replaced"]:
        shutil.copy2(keep / name, Path(done["target"]) / name)
        print("restored", name)
    if done["added"]:
        print("were new and stay (delete them yourself if needed):", ", ".join(done["added"]))


def ini(a) -> None:
    path, *rest = a.args
    if len(rest) not in (2, 3):
        raise SystemExit("ini FILE [SECTION] KEY VALUE")
    section, key, value = rest if len(rest) == 3 else (None, *rest)
    raw = Path(path).read_bytes()
    bom = raw.startswith(b"\xef\xbb\xbf")
    code = "utf-8-sig" if bom else "utf-8"
    try:
        text = raw.decode(code)
    except UnicodeDecodeError:
        code, text = "latin-1", raw.decode("latin-1")  # any byte survives the round trip
    lines, inside, hits = text.split("\n"), section is None, []
    for i, line in enumerate(lines):
        if m := re.match(r"\s*\[(.+?)\]", line):
            inside = section is None or m[1].lower() == section.lower()
        elif inside and (
            m := re.match(rf"(\s*{re.escape(key)}\s*=\s*)([^;\r]*?)(\s*(;.*)?\r?)$", line, re.I)
        ):
            hits.append((i, m))
    if len(hits) != 1:
        raise SystemExit(
            f"{key} found {len(hits)} times: nothing changed"
            + ("" if section else "; name the section")
        )
    i, m = hits[0]
    shutil.copy2(path, backups() / f"{Path(path).name}.{stamp()}")
    lines[i] = m[1] + value + m[3]
    Path(path).write_bytes("\n".join(lines).encode(code))
    print(f"{key}: {m[2]} -> {value}")


def log(a) -> None:
    path = Path(a.name)
    if not path.is_file():
        path = skse_folder() / (a.name if a.name.endswith(".log") else a.name + ".log")
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    if a.grep:
        lines = [x for x in lines if re.search(a.grep, x, re.I)]
    print(f"{path.name}, written {age(path)} ago, {len(lines)} lines")
    print("\n".join(x[:300] for x in lines[-a.lines :]))


def crash(a) -> None:
    logs = crash_logs()
    if len(logs) < a.number:
        raise SystemExit("no such crash log")
    path = logs[a.number - 1]
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    print(f"{path} ({age(path)} ago)")
    print("\n".join(x[:200] for x in lines[:8]))
    for i, line in enumerate(lines):
        if re.search(r"call ?stack", line, re.I):
            print("\n".join(x[:200] for x in lines[i : i + 22]))
            break
    if a.dll:
        hits = [x.strip()[:200] for x in lines if a.dll.lower() in x.lower()]
        print(f"{a.dll}: {len(hits)} lines", *hits[:12], sep="\n")


def saves(a) -> None:
    folder = Path(config().get("saves") or modlist().parent / "saves")
    if not folder.is_dir():
        folder = skse_folder().parent / "Saves"
    found = sorted(folder.glob("*.ess"), key=lambda p: p.stat().st_mtime, reverse=True)
    found = [p for p in found if all(w.lower() in p.stem.lower() for w in a.words)]
    for p in found[:12]:
        print(f"{p.stem}   ({age(p)} ago)")


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    for name, run in (("status", status), ("start", start), ("kill", kill)):
        sub.add_parser(name).set_defaults(run=run)
    p = sub.add_parser("wait")
    p.add_argument("--loaded", action="store_true")
    p.add_argument("-t", "--time", type=float, default=180)
    p.set_defaults(run=wait)
    for name, run in (("mods", mods), ("saves", saves)):
        p = sub.add_parser(name)
        p.add_argument("words", nargs="*")
        p.set_defaults(run=run)
    for name in ("enable", "disable"):
        p = sub.add_parser(name)
        p.add_argument("mod")
        p.set_defaults(run=lambda a, on=name == "enable": switch(a.mod, on))
    p = sub.add_parser("install")
    p.add_argument("mod")
    p.add_argument("files", nargs="+")
    p.add_argument("--to", default="SKSE/Plugins")
    p.set_defaults(run=install)
    p = sub.add_parser("restore")
    p.add_argument("backup")
    p.set_defaults(run=restore)
    p = sub.add_parser("ini")
    p.add_argument("args", nargs="+")
    p.set_defaults(run=ini)
    p = sub.add_parser("log")
    p.add_argument("name")
    p.add_argument("-n", "--lines", type=int, default=40)
    p.add_argument("-g", "--grep")
    p.set_defaults(run=log)
    p = sub.add_parser("crash")
    p.add_argument("number", nargs="?", type=int, default=1)
    p.add_argument("--dll", help="also show the lines that name this plugin")
    p.set_defaults(run=crash)
    a = ap.parse_args()
    a.run(a)


if __name__ == "__main__":
    main()
