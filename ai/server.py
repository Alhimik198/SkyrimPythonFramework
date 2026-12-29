"""MCP server of The Elder Python Scrolls: lets Claude, Codex, Cursor and others play Skyrim.

The AI program starts it and speaks MCP over stdin and stdout, in the newest revision (2026-07-28)
or in the older ones with a handshake. Each call goes on to the game as a file; see
`spf/_agent_link.py`. Only the standard library: it runs on the Python that comes with the mod.

    server.py                      the server
    server.py --check              is everything in place, in words
    server.py --run FILE [-t SEC]  run a Python file in the game, for developers ("-" = stdin)
    server.py --apps               AI programs on this computer, as JSON
    server.py --connect APP        add the server to a program: claude-code, codex, cursor
    server.py --disconnect APP
    server.py --make-extension     write skyrim-spf.mcpb for Claude Desktop
    server.py --install-skills     for every program here that reads skills from a folder
    server.py --zip-skill          skyrim-control as a zip for Claude Desktop; prints its path
    server.py --voice-setup [quick|best]   download Whisper for talking to the AI
    server.py --voice-check [FILE.wav]     does it work, is there a microphone
    server.py --voice-remove
"""

from __future__ import annotations

import base64
import contextlib
import json
import os
import re
import secrets
import shutil
import subprocess
import sys
import threading
import time
import uuid
import zipfile
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
NAME, VERSION = "skyrim", "1.0.0"
MODERN = ("2026-07-28",)
LEGACY = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")
META = "io.modelcontextprotocol/"
ALIVE = 8.0  # the game renews status.json every two seconds
PATIENCE = 60.0  # the game answers in 45 s at the latest

NOT_RUNNING = (
    "Skyrim is not running, or SPF is not in it. Ask the player to start the game through SKSE "
    "(with Mod Organizer or Vortex, as usual) and to load a save, then call again."
)
BUSY = (
    "Skyrim runs but does not answer: a long loading screen, or it has frozen. Wait and call "
    "again; do not start it a second time."
)


# -- The game --------------------------------------------------------------------------------


def _documents() -> list[Path]:
    """The Documents folder may be on another drive or in OneDrive."""
    found = []
    with contextlib.suppress(OSError, ImportError):
        import winreg

        key = r"Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders"
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key) as folders:
            found.append(Path(os.path.expandvars(winreg.QueryValueEx(folders, "Personal")[0])))
    return [*found, Path.home() / "Documents"]


def link_folder() -> Path | None:
    """The folder of requests: of the game that runs, else of the one that ran last."""
    if fixed := os.environ.get("SPF_AI_DIR"):
        return Path(fixed)
    found = [
        logs / "spf_ai"
        for documents in _documents()
        for logs in documents.glob("My Games/Skyrim*/SKSE")
        if (logs / "spf_ai").is_dir()
    ]
    return max(found, key=_beat, default=None)


def _beat(link: Path) -> float:
    try:
        return (link / "status.json").stat().st_mtime
    except OSError:
        return 0.0


def game_state(link: Path | None) -> dict[str, Any] | None:
    """What the game last said of itself, or None when it does not run."""
    if link is None or time.time() - _beat(link) > ALIVE:
        return None
    try:
        return dict(json.loads((link / "status.json").read_text(encoding="utf-8")))
    except (OSError, ValueError):
        return None


def _program(pid: int) -> str:
    """The file name of a running process in small letters, or ""."""
    import ctypes
    from ctypes import wintypes

    kernel = ctypes.WinDLL("kernel32")
    kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel.QueryFullProcessImageNameW.argtypes = [
        wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD),
    ]  # fmt: skip
    process = kernel.OpenProcess(0x1000 | 0x100000, False, pid)  # limited query, synchronize
    if not process:
        return ""
    try:
        if kernel.WaitForSingleObject(process, 0) == 0:  # it has ended, somebody holds its number
            return ""
        size = wintypes.DWORD(1024)
        name = ctypes.create_unicode_buffer(size.value)
        if not kernel.QueryFullProcessImageNameW(process, 0, name, ctypes.byref(size)):
            return ""
        return name.value.replace("\\", "/").rsplit("/", 1)[-1].casefold()
    finally:
        kernel.CloseHandle(process)


def game_loads(link: Path | None) -> bool:
    """The game is there but silent: a long loading screen holds the beat up."""
    if link is None:
        return False
    try:
        pid = int(json.loads((link / "status.json").read_text(encoding="utf-8"))["pid"])
        return _program(pid).startswith("skyrim")
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return False


_key_lock = threading.Lock()


def my_key(link: Path, client: str) -> str:
    """Tells the programs apart; the player allows it once. Two first calls at once get one key."""
    with _key_lock:
        return _my_key(link, client)


def _my_key(link: Path, client: str) -> str:
    name = re.sub(r"[^a-z0-9-]+", "-", client.casefold()).strip("-")[:40] or "ai"
    path = link / "keys" / f"{name}.txt"
    with contextlib.suppress(OSError):
        if key := path.read_text(encoding="ascii").strip():
            return key
    path.parent.mkdir(parents=True, exist_ok=True)
    key = secrets.token_hex(24)
    try:
        with path.open("x", encoding="ascii") as file:
            file.write(key)
    except FileExistsError:  # another server of the same program was faster, or it is empty
        time.sleep(0.05)
        if there := path.read_text(encoding="ascii").strip():
            return there
        path.write_text(key, encoding="ascii")
    return key


def _put(link: Path, call: dict[str, Any]) -> None:
    folder = link / "in"
    folder.mkdir(parents=True, exist_ok=True)
    part = folder / f"{call['id']}.part"
    part.write_text(json.dumps(call, ensure_ascii=False), encoding="utf-8")
    os.replace(part, folder / f"{call['id']}.json")


class Game:
    """Sends calls to the game and waits for their answers."""

    def __init__(self, client: str) -> None:
        self.client = client

    def call(
        self,
        tool: str,
        args: dict[str, Any],
        *,
        call_id: str = "",
        gone: threading.Event | None = None,
        patience: float = PATIENCE,
    ) -> dict[str, Any]:
        link = link_folder()
        if link is None or (game_state(link) is None and not game_loads(link)):
            return {"ok": False, "text": NOT_RUNNING}
        call_id = call_id or uuid.uuid4().hex[:12]
        key = my_key(link, self.client)
        call = {"id": call_id, "key": key, "client": self.client, "tool": tool, "args": args}
        _put(link, call)
        answer = link / "out" / f"{call_id}.json"
        end = time.monotonic() + patience
        while time.monotonic() < end:
            if gone is not None and gone.is_set():
                _put(link, {**call, "id": uuid.uuid4().hex[:12], "tool": "_cancel",
                            "args": {"id": call_id}})  # fmt: skip
                return {"ok": False, "text": "Cancelled."}
            if answer.exists():
                try:
                    data = dict(json.loads(answer.read_text(encoding="utf-8")))
                    answer.unlink()
                    return data
                except (OSError, ValueError):  # the game still holds it
                    time.sleep(0.02)
                    continue
            if game_state(link) is None:
                if game_loads(link):
                    time.sleep(0.3)
                    continue
                with contextlib.suppress(OSError):
                    (link / "in" / f"{call_id}.json").unlink()
                return {"ok": False, "text": "The game has closed or crashed meanwhile."}
            time.sleep(0.03)
        with contextlib.suppress(OSError):  # must not run later by surprise
            (link / "in" / f"{call_id}.json").unlink()
        if game_state(link) is None:
            return {"ok": False, "text": BUSY}
        return {"ok": False, "text": "No answer from the game in time. See spf_status."}


# -- The manual ------------------------------------------------------------------------------


def _sections(text: str) -> list[tuple[str, str]]:
    out: list[tuple[str, list[str]]] = []
    code = False
    for line in text.splitlines():
        code ^= line.lstrip().startswith("```")  # a comment in an example is no heading
        if not code and re.match(r"#{1,4} ", line):
            out.append((line.strip("# "), []))
        elif out:
            out[-1][1].append(line)
    return [(title, "\n".join(body).strip()) for title, body in out]


def search_manual(query: str, section: str = "") -> str:
    docs = HERE / "docs"
    if not (docs / "API_REFERENCE.md").is_file():
        docs = HERE.parent / "docs"  # run from the sources
    guide = (docs / "SCRIPTING_GUIDE_EN.md").read_text(encoding="utf-8")
    api = (docs / "API_REFERENCE.md").read_text(encoding="utf-8")
    chapters = _sections(guide)
    if section:
        low = section.casefold()
        for title, body in chapters:
            if low in title.casefold():
                return f"## {title}\n{body}"[:24000]
        return "No such section. Sections: " + "; ".join(title for title, _ in chapters)
    words = [w for w in re.findall(r"\w+", query.casefold()) if len(w) > 1]
    if not words:
        return "Sections of the guide: " + "; ".join(title for title, _ in chapters)

    def score(title: str, body: str) -> float:
        low, head = body.casefold(), title.casefold()
        return sum((w in low) + 3 * (w in head) for w in words)

    lines = [line for line in api.splitlines() if line.lstrip().startswith("- ")]
    lines = sorted(lines, key=lambda line: -score(line.split("(")[0], line))[:20]
    lines = [line.strip()[:400] for line in lines if score("", line) >= max(1, len(words) / 2)]
    best = sorted(chapters, key=lambda c: -score(*c) / (1 + len(c[1]) / 40000))[:3]
    out = ["Functions:", *lines, "", "From the guide (read more with `section`):"]
    for title, body in best:
        places = [m for m in re.split(r"\n\s*\n", body) if score("", m) > 0]
        places.sort(key=lambda m: -score("", m))
        out += [f"## {title}", *(p[:1200] for p in places[:3])]
    return "\n".join(out)[:16000]


# -- MCP -------------------------------------------------------------------------------------


class Server:
    def __init__(self) -> None:
        data = json.loads((HERE / "tools.json").read_text(encoding="utf-8"))
        self.tools: list[dict[str, Any]] = data["tools"]
        self.instructions: str = data["instructions"]
        self._names = {t["name"] for t in self.tools}
        self._lock = threading.Lock()
        self._running: dict[Any, tuple[str, threading.Event]] = {}
        self._client = "AI"

    def send(self, message: dict[str, Any]) -> None:
        data = json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False) + "\n"
        with self._lock:
            sys.stdout.buffer.write(data.encode("utf-8"))
            sys.stdout.buffer.flush()

    def serve(self) -> None:
        for line in sys.stdin.buffer:
            if not line.strip():
                continue
            try:
                message = json.loads(line)
            except ValueError:
                self.send({"id": None, "error": {"code": -32700, "message": "Parse error"}})
                continue
            for one in message if isinstance(message, list) else [message]:
                if isinstance(one, dict):
                    self.handle(one)
        for _, gone in list(self._running.values()):  # the program has closed: let go of the keys
            gone.set()
        time.sleep(0.15)

    def handle(self, message: dict[str, Any]) -> None:
        method, request_id = message.get("method"), message.get("id")
        params = message.get("params") or {}
        if method is None:
            return
        if request_id is None:
            running = self._running.get(params.get("requestId"))
            if method == "notifications/cancelled" and running is not None:
                running[1].set()
            return
        meta = params.get("_meta") or {}
        version = meta.get(META + "protocolVersion")
        if version is not None and version not in MODERN:
            error = {"supported": [*MODERN], "requested": version}
            text = "Unsupported protocol version"
            self.send({"id": request_id, "error": {"code": -32022, "message": text, "data": error}})
            return
        info = params.get("clientInfo") or meta.get(META + "clientInfo") or {}
        if info.get("name"):
            self._client = str(info["name"])
        capabilities = {"tools": {}}
        identity = {"name": NAME, "title": "Skyrim (SPF)", "version": VERSION}
        modern = version is not None
        if method == "initialize":
            asked = params.get("protocolVersion")
            self._reply(request_id, False, {
                "protocolVersion": asked if asked in LEGACY else LEGACY[0],
                "capabilities": capabilities,
                "serverInfo": identity,
                "instructions": self.instructions,
            })  # fmt: skip
        elif method == "server/discover":
            self._reply(request_id, True, {
                "supportedVersions": [*MODERN],
                "capabilities": capabilities,
                "instructions": self.instructions,
                "ttlMs": 3600000,
                "cacheScope": "public",
                "_meta": {META + "serverInfo": identity},
            })  # fmt: skip
        elif method == "ping":
            self._reply(request_id, modern, {})
        elif method == "tools/list":
            extra = {"ttlMs": 3600000, "cacheScope": "public"} if modern else {}
            self._reply(request_id, modern, {"tools": self.tools, **extra})
        elif method == "tools/call":
            if params.get("name") not in self._names:
                text = f"Unknown tool: {params.get('name')}"
                self.send({"id": request_id, "error": {"code": -32602, "message": text}})
                return
            gone = threading.Event()
            self._running[request_id] = (str(params["name"]), gone)
            work = (request_id, modern, params["name"], params.get("arguments") or {}, gone)
            threading.Thread(target=self._call, args=work, daemon=True).start()
        else:
            text = f"Method not found: {method}"
            self.send({"id": request_id, "error": {"code": -32601, "message": text}})

    def _reply(self, request_id: Any, modern: bool, result: dict[str, Any]) -> None:
        kind = {"resultType": "complete"} if modern else {}
        self.send({"id": request_id, "result": {**kind, **result}})

    def _call(self, request_id: Any, modern: bool, name: str, args: Any, gone: Any) -> None:
        try:
            if name == "spf_help":
                text = search_manual(str(args.get("query", "")), str(args.get("section", "")))
                answer = {"ok": True, "text": text}
            else:
                answer = Game(self._client).call(name, dict(args), gone=gone)
            content: list[dict[str, Any]] = [{"type": "text", "text": answer["text"] or "Done."}]
            if image := answer.get("image"):
                with contextlib.suppress(OSError):
                    data = base64.b64encode(Path(image).read_bytes()).decode("ascii")
                    content.append({"type": "image", "data": data, "mimeType": "image/jpeg"})
        except Exception as exc:  # noqa: BLE001 - every request must get its answer
            answer = {"ok": False}
            content = [{"type": "text", "text": f"{type(exc).__name__}: {exc}"}]
        self._running.pop(request_id, None)
        if not gone.is_set():
            self._reply(request_id, modern, {"content": content, "isError": not answer["ok"]})


# -- For the player: connecting programs -----------------------------------------------------

APPS = {
    "claude-code": "Claude Code",
    "claude-desktop": "Claude Desktop",
    "codex": "Codex",
    "cursor": "Cursor",
}
SKILLS = HERE.parent / "skills"  # the game puts them there, from the folder of the mod
SKILL_NAMES = ("skyrim-control", "skyrim-mod-testing")
OWN_FILES = ("local.json", "local.md")  # of the player: an update keeps them
COMMAND = [str(HERE / "python" / "python.exe"), str(HERE / "server.py")]


def _find_program(name: str) -> str | None:
    """Also where the installers put it: the game may know an older PATH."""
    home, roaming = Path.home(), Path(os.environ.get("APPDATA", ""))
    for folder in (home / ".local" / "bin", roaming / "npm", home / "AppData/Local/Programs"):
        for end in (".exe", ".cmd"):
            if (folder / (name + end)).is_file():
                return str(folder / (name + end))
    return shutil.which(name)


def _run(*args: str) -> tuple[bool, str]:
    try:
        done = subprocess.run(
            args, capture_output=True, encoding="utf-8", errors="replace", timeout=60, check=False,
            stdin=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )  # fmt: skip
    except (OSError, subprocess.SubprocessError) as exc:
        return False, str(exc)
    return done.returncode == 0, (done.stdout + done.stderr).strip()


def _claude_settings() -> Path:
    folder = os.environ.get("CLAUDE_CONFIG_DIR")
    return Path(folder) / ".claude.json" if folder else Path.home() / ".claude.json"


def _codex_settings() -> Path:
    return Path(os.environ.get("CODEX_HOME") or Path.home() / ".codex") / "config.toml"


def _cursor_settings() -> Path:
    return Path.home() / ".cursor" / "mcp.json"


def _servers_in(path: Path) -> dict[str, Any]:
    try:
        return dict(json.loads(path.read_text(encoding="utf-8-sig")).get("mcpServers") or {})
    except (OSError, ValueError, AttributeError):
        return {}


def apps() -> list[dict[str, Any]]:
    local, roaming = (Path(os.environ.get(n, "")) for n in ("LOCALAPPDATA", "APPDATA"))
    codex = ""
    with contextlib.suppress(OSError):
        codex = _codex_settings().read_text(encoding="utf-8")
    desktop = (local / "AnthropicClaude", roaming / "Claude", *local.glob("Packages/Claude_*"))
    known = {
        "claude-code": (_find_program("claude"), NAME in _servers_in(_claude_settings())),
        "claude-desktop": (any(p.is_dir() for p in desktop), False),
        "codex": (_find_program("codex"), f"[mcp_servers.{NAME}]" in codex),
        "cursor": (_cursor_settings().parent.is_dir(), NAME in _servers_in(_cursor_settings())),
    }
    places = skill_folders()
    return [
        {
            "id": i,
            "title": APPS[i],
            "found": bool(found),
            "connected": bool(there),
            "skills": skills_in(places[i]) if i in places else "",
        }
        for i, (found, there) in known.items()
    ]


def skill_folders() -> dict[str, Path]:
    """Where the programs of this computer look for skills. Claude Code is also a part of Claude
    Desktop, then without a program of its own."""
    home = Path.home()
    claude = Path(os.environ.get("CLAUDE_CONFIG_DIR") or home / ".claude")
    out = {}
    if claude.is_dir() or _find_program("claude"):
        out["claude-code"] = claude / "skills"
    if _codex_settings().parent.is_dir() or _find_program("codex"):
        out["codex"] = home / ".agents" / "skills"
    if (home / ".cursor").is_dir():
        out["cursor"] = home / ".cursor" / "skills"
        # Cursor reads those of Claude too: two copies would only be in each other's way.
        if "claude-code" in out and not (out["cursor"] / SKILL_NAMES[0]).is_dir():
            del out["cursor"]
    return out


def _skill_files(folder: Path) -> dict[str, bytes]:
    return {
        p.relative_to(folder).as_posix(): p.read_bytes()
        for p in folder.rglob("*")
        if p.is_file() and "__pycache__" not in p.parts and p.name not in OWN_FILES
    }


def skills_in(folder: Path) -> str:
    """none, old (or changed by the player) or current."""
    if not any((folder / name).is_dir() for name in SKILL_NAMES):
        return "none"
    try:
        same = all(_skill_files(folder / n) == _skill_files(SKILLS / n) for n in SKILL_NAMES)
    except OSError:
        same = False
    return "current" if same else "old"


def install_skills() -> str:
    if not all((SKILLS / name / "SKILL.md").is_file() for name in SKILL_NAMES):
        return "The skills are not there: start the game with SPF once more."
    done, kept = [], False
    backup = SKILLS.parent / "skills_backup" / time.strftime("%Y%m%d_%H%M%S")
    for app, folder in skill_folders().items():
        try:
            for name in SKILL_NAMES:
                there, part = folder / name, SKILLS.parent / f"{name}.part"
                shutil.rmtree(part, ignore_errors=True)
                shutil.copytree(
                    SKILLS / name, part, ignore=shutil.ignore_patterns("__pycache__", *OWN_FILES)
                )
                if there.exists():
                    for file in OWN_FILES:
                        if (there / file).is_file():
                            shutil.copy2(there / file, part / file)
                    if _skill_files(there) == _skill_files(part):
                        shutil.rmtree(part)
                        continue
                    (backup / app).mkdir(parents=True, exist_ok=True)
                    shutil.move(there, backup / app / name)
                    kept = True
                folder.mkdir(parents=True, exist_ok=True)
                shutil.move(part, there)
        except OSError as exc:
            return f"{APPS[app]}: the skills could not be installed ({exc})."
        done.append(APPS[app])
    if not done:
        return "No program that reads skills from a folder was found."
    text = f"The skills are installed for {', '.join(done)}. Start a new session there."
    return text + (f" The earlier ones are in {backup}." if kept else "")


def zip_skill() -> str:
    """Claude Desktop takes a skill as a zip, by hand. The other skill needs a terminal."""
    target = SKILLS.parent / f"{SKILL_NAMES[0]}.zip"
    part = target.with_suffix(".part")
    with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED) as bundle:
        for name, data in _skill_files(SKILLS / SKILL_NAMES[0]).items():
            bundle.writestr(f"{SKILL_NAMES[0]}/{name}", data)
    os.replace(part, target)
    return str(target)


def connect(app: str, on: bool = True) -> str:
    done = "connected. Restart it, load a save and write: look around in Skyrim"
    if not on:
        done = "disconnected"
    if app in ("claude-code", "codex"):
        program = _find_program(app.removesuffix("-code"))
        if program is None:
            return f"{APPS[app]} is not found on this computer."
        scope = ["--scope", "user"] if app == "claude-code" else []
        if on:
            _run(program, "mcp", "remove", NAME, *scope)  # an old one with another path
            ok, text = _run(program, "mcp", "add", *scope, NAME, "--", *COMMAND)
        else:
            ok, text = _run(program, "mcp", "remove", NAME, *scope)
        return f"{APPS[app]}: {done}." if ok else f"{APPS[app]}: {text[-400:]}"
    if app == "cursor":
        path = _cursor_settings()
        data: dict[str, Any] = {}
        if path.is_file():
            try:
                data = json.loads(path.read_text(encoding="utf-8-sig"))
                if data.get("mcpServers") is None:
                    data["mcpServers"] = {}
            except (ValueError, AttributeError) as exc:
                return f"Cursor: {path} is not valid JSON ({exc}). Nothing was changed."
            shutil.copy2(path, path.with_suffix(".json.spf-backup"))
        servers = data.setdefault("mcpServers", {})
        servers.pop(NAME, None)
        if on:
            servers[NAME] = {"type": "stdio", "command": COMMAND[0], "args": COMMAND[1:]}
        path.parent.mkdir(parents=True, exist_ok=True)
        part = path.with_suffix(".part")
        part.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        os.replace(part, path)
        return f"Cursor: {done}."
    return f"Unknown program: {app}"


def make_extension() -> str:
    """A bundle for Claude Desktop. It holds a copy of the server for the case that the mod's own
    folder is gone, but starts the one there: so a new version of the mod needs no new install."""
    manifest = {
        "manifest_version": "0.3",
        "name": "skyrim-spf",
        "display_name": "Skyrim (The Elder Python Scrolls)",
        "version": VERSION,
        "description": "See and play your running Skyrim, and write scripts for it.",
        "author": {"name": "The Elder Python Scrolls"},
        "server": {
            "type": "binary",
            "entry_point": "server/python/python.exe",
            "mcp_config": {
                "command": "${__dirname}/server/python/python.exe",
                "args": ["${__dirname}/server/start.py"],
            },
        },
        "tools": [
            {"name": t["name"], "description": t["description"].split(".")[0]}
            for t in json.loads((HERE / "tools.json").read_text(encoding="utf-8"))["tools"]
        ],
        "compatibility": {"platforms": ["win32"]},
    }
    start = (
        "import os, runpy\nfrom pathlib import Path\n"
        "here = Path(__file__).resolve().parent\n"
        "there = Path(os.environ.get('LOCALAPPDATA', '')) / 'TheElderPythonScrolls' / 'ai'\n"
        "folder = there if (there / 'server.py').is_file() else here\n"
        "runpy.run_path(str(folder / 'server.py'), run_name='__main__')\n"
    )
    target = HERE / "skyrim-spf.mcpb"
    part = target.with_suffix(".part")
    files = [p for p in HERE.rglob("*") if p.is_file() and "__pycache__" not in p.parts]
    files = [p for p in files if p.suffix not in (".mcpb", ".part")]
    newest = max(p.stat().st_mtime for p in files)
    if target.is_file() and target.stat().st_mtime >= newest:
        return "ok"
    with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED, compresslevel=3) as bundle:
        bundle.writestr("manifest.json", json.dumps(manifest, ensure_ascii=False, indent=2))
        bundle.writestr("server/start.py", start)
        for path in files:
            bundle.write(path, "server/" + path.relative_to(HERE).as_posix())
    os.replace(part, target)
    return "ok"


def check() -> str:
    link = link_folder()
    if link is None:
        return "SPF has never started on this computer: start the game with it once."
    state = game_state(link)
    if state is None:
        return "The files are in place. The game is not running or does not answer."
    began = time.monotonic()
    answer = Game("spf-check").call("_ping", {}, patience=5.0)
    took = time.monotonic() - began
    if not answer["ok"]:
        return f"The game runs but does not take requests: {answer['text']}"
    connected = [a["title"] for a in apps() if a["connected"]]
    where = "a save is loaded" if state.get("state") == "game" else "main menu: load a save"
    names = ", ".join(connected) or "none yet"
    return f"The connection works ({took:.1f} s, {where}). Connected programs: {names}."


def run_file(name: str, seconds: float) -> int:
    raw = sys.stdin.buffer.read() if name == "-" else Path(name).read_bytes()
    code = raw.decode("utf-8-sig")
    game = Game("spf-developer")
    call_id = uuid.uuid4().hex[:12]
    answer = game.call("spf_run_python", {"code": code}, call_id=call_id)
    end = time.monotonic() + seconds
    while answer["text"].startswith("Still running") and time.monotonic() < end:
        answer = game.call("spf_wait", {"job": call_id})
    print(answer["text"])
    return 0 if answer["ok"] else 1


def main(args: list[str]) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    if not args:
        Server().serve()
        return 0
    if args[0] == "--run" and len(args) > 1:
        seconds = float(args[args.index("-t") + 1]) if "-t" in args else 300.0
        return run_file(args[1], seconds)
    if args[0] in ("--connect", "--disconnect") and len(args) > 1:
        print(connect(args[1], args[0] == "--connect"))
    elif args[0] == "--apps":
        print(json.dumps(apps()))
    elif args[0] == "--make-extension":
        print(make_extension())
    elif args[0] == "--install-skills":
        print(install_skills())
    elif args[0] == "--zip-skill":
        print(zip_skill())
    elif args[0] == "--check":
        print(check())
    elif args[0] in ("--voice-setup", "--voice-check", "--voice-remove"):
        sys.path.insert(0, str(Path(__file__).resolve().parent))  # the small Python leaves it out
        import voice_setup

        return voice_setup.main(args[0], args[1:])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
