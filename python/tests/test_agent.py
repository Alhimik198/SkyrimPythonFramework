"""The AI assistant: access, calls, its actions, and the MCP server in front of them."""

from __future__ import annotations

import base64
import importlib.util
import json
import os
import subprocess
import sys
import threading
import time
import zipfile
from pathlib import Path

import pytest

from spf import _agent_link, _agent_menu, _agent_senses, _agent_tools, runtime_loop
from spf._agent_link import OWNER, Reply
from spf._backend import get_backend
from spf.timers import scheduler
from spf.types import EventContext

ROOT = Path(__file__).resolve().parents[2]
SERVER = ROOT / "ai" / "server.py"


def run(seconds: float = 0.0, until=None) -> None:
    """Let the runtime live for a while."""
    end = time.monotonic() + (seconds or 5.0)
    while time.monotonic() < end:
        runtime_loop.tick([], [], time.monotonic())
        if until is not None and until():
            return
        time.sleep(0.005)
    assert until is None, "it did not come to this"


@pytest.fixture
def link(tmp_path):
    backend = get_backend()
    backend.paths["agent_dir"] = str(tmp_path / "ai")
    backend.session["in_game"] = True
    _agent_link.start()
    yield _agent_link.get_link()
    _agent_link.stop()


class Caller:
    def __init__(self, link, key="k1", client="claude-code") -> None:
        self.link, self.key, self.client, self.n = link, key, client, 0

    def send(self, tool, wait=45.0, **args) -> str:
        self.n += 1
        call_id = f"{self.key}x{self.n}"
        call = {"id": call_id, "key": self.key, "client": self.client, "tool": tool}
        path = self.link.folder / "in" / f"{call_id}.json"
        path.write_text(json.dumps({**call, "args": args, "wait": wait}), encoding="utf-8")
        return call_id

    def answer(self, call_id):
        path = self.link.folder / "out" / f"{call_id}.json"
        run(until=path.exists)
        data = json.loads(path.read_text(encoding="utf-8"))
        path.unlink()
        return data

    def __call__(self, tool, **args):
        return self.answer(self.send(tool, **args))


def control(**payload) -> None:
    event = {"name": "_spf_agent", "source": "ui", "payload": payload}
    assert _agent_link.handle(EventContext.from_dict(event))


@pytest.fixture
def caller(link):
    link.access.come("k1", "claude-code")
    link.access.decide(link.access.id_of("k1"), True)
    return Caller(link)


# -- Access ----------------------------------------------------------------------------------


def test_new_program_waits_for_one_click(link, monkeypatch):
    asked = []

    async def ask(text, options, *, cancel=None):
        asked.append(text)
        assert options[cancel] == "Not now" and cancel == 0  # what closes windows presses 0
        return 1

    monkeypatch.setattr("spf.question.ask", ask)
    call = Caller(link)
    assert call("spf_run_python", code="1 + 1")["text"].startswith("2")
    assert len(asked) == 1 and "Claude Code wants to play" in asked[0]
    assert call("spf_run_python", code="2 + 2")["ok"]
    assert len(asked) == 1


def test_speaks_the_language_of_the_menu(link):
    assert _agent_link.doing("spf_go") == "walks to"
    get_backend().menu_language = "de"  # no German words here: English, not Russian
    assert _agent_link.doing("spf_go") == "walks to"
    get_backend().menu_language = "ru"
    assert _agent_link.doing("spf_go") == "идёт:"


def test_allowed_once_is_allowed_after_a_restart(link, caller):
    _agent_link.stop()
    _agent_link.start()
    again = Caller(_agent_link.get_link())
    assert again("spf_run_python", code="3")["text"].startswith("3")
    raw = (link.folder / "clients.json").read_text(encoding="utf-8")
    assert '"k1"' not in raw  # the key itself is not written down


def test_not_now_lasts_until_the_next_start(link, monkeypatch):
    async def ask(*_, **__):
        return 0

    monkeypatch.setattr("spf.question.ask", ask)
    call = Caller(link)
    assert "Not now" in call("spf_status")["text"]
    assert "not allowed" in call("spf_status")["text"]
    _agent_link.stop()
    _agent_link.start()
    assert not _agent_link.get_link().access.clients


def test_control_center_decides_too(link, monkeypatch):
    get_backend().session["in_game"] = False  # in the main menu no question can be shown
    call = Caller(link)
    waiting = call.send("spf_run_python", code="7")
    run(until=lambda: link.access.waiting())
    control(action="allow", id=link.access.id_of("k1"))
    assert call.answer(waiting)["text"].startswith("7")
    control(action="deny", id=link.access.id_of("k1"))
    assert "not allowed" in call("spf_status")["text"]


def test_switched_off(link, caller):
    control(action="option", name="enabled", value=False)
    assert "turned the assistant off" in caller("spf_status")["text"]


# -- Calls -----------------------------------------------------------------------------------


def test_python_keeps_names_and_tells_errors(caller):
    assert caller("spf_run_python", code="a = 5\nprint('hi', a)")["text"].startswith("hi 5")
    assert caller("spf_run_python", code="await spf.sleep(0)\na * 2")["text"].startswith("10")
    wrong = caller("spf_run_python", code="print('before')\n1 / 0")
    assert not wrong["ok"]
    assert "before" in wrong["text"] and "ZeroDivisionError" in wrong["text"]
    assert "module_globals" not in wrong["text"]


def test_bad_calls_do_not_stop_the_link(link, caller):
    (link.folder / "in" / "junk.json").write_text("{", encoding="utf-8")
    assert not caller("spf_nothing")["ok"]
    assert "Bad arguments" in caller("spf_go")["text"]
    assert caller("_ping")["text"] == "pong"


def test_long_action_answers_and_is_waited_for(link, caller):
    first = caller.send("spf_run_python", wait=0.1, code="await spf.sleep(0.6)\n'end'")
    assert "Still running" in caller.answer(first)["text"]
    assert "'end'" in caller("spf_wait", job=first)["text"]
    assert "'end'" in caller("spf_wait", job=first)["text"]  # still there after its end


@pytest.fixture
def walking(monkeypatch):
    """A walk that never ends."""
    freed = []

    async def walk(link, args):
        try:
            await _agent_tools.sleep(60)
        finally:
            freed.append(args.get("target"))
        return Reply("came")

    monkeypatch.setitem(_agent_tools.ACTIONS, "spf_go", walk)
    return freed


def test_new_action_replaces_the_old_one(link, caller, walking):
    first = caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    second = caller.send("spf_go", target="b")
    assert "replaced" in caller.answer(first)["text"]
    assert walking == ["a"]
    assert "Stopped 1" in caller("spf_stop")["text"]
    assert not caller.answer(second)["ok"]


def test_only_one_program_moves_the_player(link, caller, walking):
    link.access.come("k2", "codex-mcp-client")
    link.access.decide(link.access.id_of("k2"), True)
    caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    assert "Busy: Claude Code" in Caller(link, "k2", "codex")("spf_go", target="b")["text"]


def test_player_takes_the_keys(link, caller, walking):
    call_id = caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    run(0.1)
    get_backend().own_move_ago = 0.0
    assert "took the movement keys" in caller.answer(call_id)["text"]


def test_stop_button_and_revoking(link, caller, walking):
    call_id = caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    control(action="stop")
    assert "pressed Stop" in caller.answer(call_id)["text"]
    call_id = caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    control(action="deny", id=link.access.id_of("k1"))
    assert "took the access away" in caller.answer(call_id)["text"]


def test_state_for_the_control_center(link, caller):
    caller("spf_run_python", code="1")
    run(0.1)
    state = json.loads(get_backend().agent_state)
    assert state["clients"][0]["title"] == "Claude Code"
    assert state["journal"][-1]["tool"] == "spf_run_python"
    assert state["done"] == 1


def test_no_save_loaded(caller):
    get_backend().session["in_game"] = False
    assert "No save is loaded" in caller("spf_look")["text"]


def test_folder_missing_means_no_assistant():
    get_backend().paths.pop("agent_dir", None)
    _agent_link.start()
    assert _agent_link.get_link() is None
    assert not [t for t in scheduler._timers.values() if t.owner == OWNER]


def test_targets(caller):
    _agent_tools._World.marks = {3: 0x700}
    assert _agent_tools._target("3") == 0x700
    assert _agent_tools._target("0x1A") == 0x1A
    assert _agent_tools._target("1, 2.5, -3").z == -3
    with pytest.raises(ValueError, match="no number 9"):
        _agent_tools._target(9)


# -- The menu and scripts --------------------------------------------------------------------

SCRIPT = """
import spf
page = spf.McmPage("greet_page", title="Greeting")
page.checkbox("loud", "Loud", False, on_change=lambda v: spf.log_info(f"loud {v}"))
page.slider_int("times", "Times", 2, min_val=1, max_val=5)
page.update()
"""


@pytest.fixture
def scripts(caller, tmp_path):
    get_backend().paths["agent_dir"] = ""
    runtime_loop.bootstrap(str(tmp_path / "scripts"), str(tmp_path))
    get_backend().paths["agent_dir"] = str(tmp_path / "ai")
    _agent_link.start()
    caller.link = _agent_link.get_link()
    yield caller
    runtime_loop.shutdown()


def test_write_a_script_and_work_its_settings(scripts, tmp_path):
    made = scripts("spf_script", what="create", script="greet", name="Hello", text=SCRIPT)
    assert made["ok"], made["text"]
    assert "greet [on]" in scripts("spf_menu", what="scripts")["text"]
    listed = scripts("spf_menu", what="settings")["text"]
    assert '"loud" = False' in listed and "from 1 to 5" in listed
    assert (
        "True" in scripts("spf_menu", what="set", page="greet", setting="loud", value="on")["text"]
    )
    assert "= 5" in scripts("spf_menu", what="set", page="greet", setting="times", value=99)["text"]
    assert "loud True" in scripts("spf_menu", what="log", script="greet")["text"]
    assert "[off]" in scripts("spf_menu", what="disable", script="Hello")["text"]
    assert "[on]" in scripts("spf_menu", what="enable", script="greet")["text"]


def test_broken_script_is_not_written(scripts, tmp_path):
    scripts("spf_script", what="create", script="greet", text="x = 1\n")
    wrong = scripts("spf_script", what="write", script="greet", text="x = (")
    assert not wrong["ok"] and "SyntaxError" in wrong["text"]
    path = tmp_path / "scripts" / "greet" / "main.py"
    assert path.read_text(encoding="utf-8") == "x = 1\n"
    assert scripts("spf_script", what="replace", script="greet", find="1", text="2")["ok"]
    assert path.read_text(encoding="utf-8") == "x = 2\n"
    outside = scripts("spf_script", what="write", script="greet", file="../x.py", text="")
    assert not outside["ok"]
    assert not scripts("spf_script", what="create", script="greet", text="")["ok"]


def test_shows_a_tab(scripts, monkeypatch):
    async def picture(labels=None):
        return "x.jpg"

    monkeypatch.setattr(_agent_tools, "_picture", picture)
    shown = scripts("spf_menu", what="show", tab="ai")
    assert shown["image"] == "x.jpg" and "tab ai" in shown["text"]
    assert get_backend().control_center == (True, "ai")
    scripts("spf_menu", what="hide")
    assert get_backend().control_center[0] is False
    assert not scripts("spf_menu", what="show", tab="nonsense")["ok"]


# -- The server ------------------------------------------------------------------------------


def server_module():
    spec = importlib.util.spec_from_file_location("spf_ai_server", SERVER)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_descriptions_fit_the_actions():
    tools = json.loads((ROOT / "ai" / "tools.json").read_text(encoding="utf-8"))["tools"]
    assert {t["name"] for t in tools} == set(_agent_tools.ACTIONS) | {"spf_help"}
    menu = next(t for t in tools if t["name"] == "spf_menu")["inputSchema"]["properties"]
    assert set(menu["tab"]["enum"]) == set(_agent_menu.TABS)
    for tool in tools:
        schema = tool["inputSchema"]
        assert set(schema["required"]) <= set(schema["properties"])


class Mcp:
    """An AI program on the other end of the pipe."""

    def __init__(self, folder: Path) -> None:
        env = {**os.environ, "SPF_AI_DIR": str(folder)}
        pipe = subprocess.PIPE
        command = [sys.executable, str(SERVER)]
        self.process = subprocess.Popen(command, stdin=pipe, stdout=pipe, env=env)
        self.answers: dict = {}
        self._reader = threading.Thread(target=self._read, daemon=True)
        self._reader.start()

    def _read(self) -> None:
        for line in self.process.stdout:
            data = json.loads(line)
            self.answers[data["id"]] = data

    def send(self, **message) -> None:
        self.process.stdin.write((json.dumps({"jsonrpc": "2.0", **message}) + "\n").encode())
        self.process.stdin.flush()

    def ask(self, request_id, method, **params):
        self.send(id=request_id, method=method, params=params)
        run(until=lambda: request_id in self.answers)
        return self.answers.pop(request_id)

    def close(self) -> int:
        self.process.stdin.close()
        return self.process.wait(5)


@pytest.fixture
def mcp(tmp_path):
    folder = tmp_path / "ai"
    folder.mkdir(exist_ok=True)
    program = Mcp(folder)
    yield program
    assert program.close() == 0


def test_older_programs_shake_hands(mcp):
    info = {"name": "claude-code", "version": "1"}
    hello = mcp.ask(1, "initialize", protocolVersion="2025-06-18", clientInfo=info)["result"]
    assert hello["protocolVersion"] == "2025-06-18" and "spf_look" in hello["instructions"]
    assert "resultType" not in hello
    mcp.send(method="notifications/initialized")
    assert len(mcp.ask(2, "tools/list")["result"]["tools"]) == 24
    assert mcp.ask(3, "ping")["result"] == {}
    assert mcp.ask(4, "resources/list")["error"]["code"] == -32601
    unknown = mcp.ask(5, "initialize", protocolVersion="1999-01-01")["result"]
    assert unknown["protocolVersion"] == "2025-11-25"
    gone = mcp.ask(6, "tools/call", name="spf_look", arguments={})["result"]
    assert gone["isError"] and "not running" in gone["content"][0]["text"]
    found = mcp.ask(7, "tools/call", name="spf_help", arguments={"query": "timer every"})
    assert "every(" in found["result"]["content"][0]["text"]


def meta(version="2026-07-28"):
    prefix = "io.modelcontextprotocol/"
    return {f"{prefix}protocolVersion": version, f"{prefix}clientInfo": {"name": "codex"}}


def test_newest_programs_do_not(mcp):
    found = mcp.ask("a", "server/discover", _meta=meta())["result"]
    assert found["supportedVersions"] == ["2026-07-28"] and found["resultType"] == "complete"
    wrong = mcp.ask("b", "tools/list", _meta=meta("2030-01-01"))["error"]
    assert wrong["code"] == -32022 and wrong["data"]["supported"] == ["2026-07-28"]
    assert mcp.ask("c", "tools/list", _meta=meta())["result"]["ttlMs"] > 0


def test_from_program_to_game_and_back(link, mcp, tmp_path, monkeypatch):
    picture = tmp_path / "p.jpg"
    picture.write_bytes(b"jpeg")

    async def look(link, args):
        return Reply("вижу Хульду", image=str(picture))

    monkeypatch.setitem(_agent_tools.ACTIONS, "spf_look", look)

    async def ask(*_, **__):
        return 1

    monkeypatch.setattr("spf.question.ask", ask)
    run(0.05)
    seen = mcp.ask(1, "tools/call", name="spf_look", arguments={}, _meta=meta())["result"]
    text, image = seen["content"]
    assert text["text"] == "вижу Хульду"
    assert base64.b64decode(image["data"]) == b"jpeg" and image["mimeType"] == "image/jpeg"
    assert [c["title"] for c in link.access.clients.values()] == ["codex"]


def test_cancelled_call_lets_the_keys_go(link, mcp, walking, monkeypatch):
    async def ask(*_, **__):
        return 1

    monkeypatch.setattr("spf.question.ask", ask)
    run(0.05)
    call = {"name": "spf_go", "arguments": {"target": "a"}, "_meta": meta()}
    mcp.send(id=1, method="tools/call", params=call)
    run(until=lambda: link.jobs)
    mcp.send(method="notifications/cancelled", params={"requestId": 1})
    run(until=lambda: walking)
    run(0.2)
    assert 1 not in mcp.answers


def test_connects_cursor_and_keeps_its_settings(tmp_path, monkeypatch):
    server = server_module()
    path = tmp_path / ".cursor" / "mcp.json"
    path.parent.mkdir()
    path.write_text('{"mcpServers": {"other": {"command": "x"}}}', encoding="utf-8")
    monkeypatch.setattr(server, "_cursor_settings", lambda: path)
    assert "connected" in server.connect("cursor")
    data = json.loads(path.read_text(encoding="utf-8"))["mcpServers"]
    assert set(data) == {"other", "skyrim"} and data["skyrim"]["args"][0].endswith("server.py")
    server.connect("cursor", False)
    assert set(json.loads(path.read_text(encoding="utf-8"))["mcpServers"]) == {"other"}
    path.write_text("{broken", encoding="utf-8")
    assert "Nothing was changed" in server.connect("cursor")
    assert path.read_text(encoding="utf-8") == "{broken"


def test_manual_does_not_take_code_for_headings():
    server = server_module()
    found = server._sections("# One\ntext\n```python\n# not a heading\n```\n## Two\nmore")
    assert [title for title, _ in found] == ["One", "Two"]


def test_new_script_goes_to_the_players_own(scripts, tmp_path, monkeypatch):
    from spf import _self_reload

    manager = runtime_loop.get_module_manager()
    own, theirs = tmp_path / "PyScr" / "PythonScripts", tmp_path / "SPF" / "PythonScripts"
    own.mkdir(parents=True)
    theirs.mkdir(parents=True)
    scripts("spf_script", what="create", script="one", text="x = 1\n")
    scripts("spf_script", what="create", script="two", text="x = 1\n")
    manager._real_parents.update(one=theirs, two=own)
    monkeypatch.setattr(_self_reload, "_folder", tmp_path / "SPF" / "SKSE" / "lib" / "spf")
    assert manager.place_for_new() == own
    made = scripts("spf_script", what="create", script="three", text="x = 1\n")
    assert made["ok"] and (own / "three" / "main.py").is_file()
    assert scripts("spf_script", what="delete", script="three")["ok"]
    assert not (own / "three").exists()


def test_listens_to_the_world_only_while_somebody_asks(link, caller):
    caller("spf_status")
    assert _agent_senses.News.watch is not None
    link._last_call -= 1000.0
    run(0.1)
    assert _agent_senses.News.watch is None
    assert caller("spf_status")["ok"]
    assert _agent_senses.News.watch is not None


def test_a_loading_screen_is_not_a_closed_game(tmp_path, monkeypatch):
    server = server_module()
    status = tmp_path / "status.json"
    status.write_text(json.dumps({"pid": os.getpid(), "state": "game"}), encoding="utf-8")
    os.utime(status, (time.time() - 60, time.time() - 60))
    monkeypatch.setattr(server, "link_folder", lambda: tmp_path)

    assert server._program(os.getpid()) and not server._program(0)
    assert not server.game_loads(tmp_path)  # another program has the number of the game now
    assert server.Game("a").call("spf_status", {}, patience=0.5)["text"] == server.NOT_RUNNING

    monkeypatch.setattr(server, "_program", lambda pid: "skyrimse.exe")
    assert server.Game("a").call("spf_status", {}, patience=0.5)["text"] == server.BUSY
    assert not list((tmp_path / "in").glob("*.json"))  # it does not run later by surprise


def test_skills_are_installed_updated_and_kept(tmp_path, monkeypatch) -> None:
    server = server_module()
    home, mod = tmp_path / "home", tmp_path / "spf" / "skills"
    (home / ".claude").mkdir(parents=True)
    (home / ".cursor").mkdir()
    (home / ".codex").mkdir()
    for name in server.SKILL_NAMES:
        (mod / name).mkdir(parents=True)
        (mod / name / "SKILL.md").write_text("one", encoding="utf-8")
    monkeypatch.setattr(server.Path, "home", lambda: home)
    monkeypatch.setattr(server, "_find_program", lambda name: None)
    monkeypatch.setattr(server, "SKILLS", mod)
    monkeypatch.delenv("CLAUDE_CONFIG_DIR", raising=False)
    monkeypatch.delenv("CODEX_HOME", raising=False)
    claude = home / ".claude" / "skills"
    assert set(server.skill_folders()) == {"claude-code", "codex"}  # Cursor reads those of Claude
    assert server.skills_in(claude) == "none"
    assert "Claude Code, Codex" in server.install_skills()
    assert server.skills_in(claude) == server.skills_in(home / ".agents" / "skills") == "current"

    mine = claude / "skyrim-mod-testing"
    (mine / "local.json").write_text("mine", encoding="utf-8")
    assert server.skills_in(claude) == "current"
    (mine / "SKILL.md").write_text("changed by the player", encoding="utf-8")
    other = claude / "another-skill"
    other.mkdir()
    assert server.skills_in(claude) == "old"
    assert "earlier ones" in server.install_skills()
    assert (mine / "SKILL.md").read_text(encoding="utf-8") == "one"
    assert (mine / "local.json").read_text(encoding="utf-8") == "mine"
    assert other.is_dir()
    (kept,) = (mod.parent / "skills_backup").rglob("SKILL.md")
    assert kept.read_text(encoding="utf-8") == "changed by the player"

    with zipfile.ZipFile(server.zip_skill()) as bundle:
        assert bundle.namelist() == ["skyrim-control/SKILL.md"]
