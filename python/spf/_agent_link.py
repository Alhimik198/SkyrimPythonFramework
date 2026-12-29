"""The AI assistant: programs outside the game play and work in it through here.

An AI program (Claude, Codex, Cursor...) starts `ai/server.py`, which speaks MCP with it and passes
the calls on through a folder next to the SKSE logs. Files, no port: nothing to open in a firewall,
and it works the same with any mod manager.

    in/<id>.json     {"id", "key", "client", "tool", "args", "wait"}: a call, deleted when taken
    out/<id>.json    {"id", "ok", "text", "image"}: its answer, deleted by the server
    status.json      {"pid", "version", "state"}; its time tells that the game is alive

What the calls do is in `_agent_tools` and `_agent_menu`, who may call in `_agent_access`.
"""

from __future__ import annotations

import contextlib
import json
import math
import os
import time
import traceback
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from spf import _voice_programs
from spf._agent_access import Access
from spf._agent_chat import Chat
from spf._backend import get_backend
from spf._owner import release_all
from spf.tasks import AsyncTask, task_runner
from spf.timers import scheduler
from spf.types import EventContext

OWNER = "spf_ai"
"""Owner of everything that agents start: tasks, timers, subscriptions, windows."""

_IDLE, _BUSY = 0.25, 0.05  # seconds between two looks into the folder
_ANSWER_BY = 45.0  # Codex gives a tool 60 s: what lasts longer answers "still running"
_ASK_FOR = 40.0  # how long a call waits for the player to allow its program
_KEEP = 300.0  # seconds an answer waits for its program
_PATIENCE = 3.0  # the player has written: a longer action goes on alone, the AI reads first
_ASLEEP = 180.0  # after so long without a call the assistant only looks for the next one


_OFF = "The player has turned the assistant off (Control Center, AI Assistant tab)."


@dataclass(slots=True)
class Reply:
    """What an action tells the AI."""

    text: str
    ok: bool = True
    image: str = ""


@dataclass(slots=True)
class Job:
    """A call that runs. `alone`: it moves the player, so there may be only one."""

    id: str
    client: dict[str, Any]
    tool: str
    args: dict[str, Any]
    alone: bool
    answer_by: float
    start: float = field(default_factory=time.monotonic)
    task: AsyncTask | None = None
    reply: Reply | None = None
    answered: bool = False
    stopped: str = ""  # why it was cut short
    woken: bool = False  # a wait that ended because the player wrote

    @property
    def seconds(self) -> float:
        return time.monotonic() - self.start


class Link:
    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self._in, self._out = folder / "in", folder / "out"
        for path in (self._in, self._out):
            path.mkdir(parents=True, exist_ok=True)
            for old in path.iterdir():  # never run what was left from an earlier game
                with contextlib.suppress(OSError):
                    old.unlink()
        self.access = Access(folder)
        self.chat = Chat()
        self.jobs: dict[str, Job] = {}
        self.finished: deque[Job] = deque(maxlen=8)
        self._waiting: list[tuple[dict[str, Any], dict[str, Any], float]] = []
        self.journal: deque[dict[str, Any]] = deque(maxlen=100)
        self.done = self.failed = 0
        self._last_call = float("-inf")
        self._last_client = ""
        self._awake = False
        self._status = ""
        self._beat = float("-inf")
        self._published = ""
        self._asking = False
        self._hud: Any = None
        self._hud_text = ""

    # -- Files ---------------------------------------------------------------------------------

    def _write(self, path: Path, data: dict[str, Any]) -> None:
        part = path.with_suffix(".part")
        try:
            part.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
            os.replace(part, path)
        except OSError as exc:
            get_backend().log_warn(f"[ai] cannot write {path.name}: {exc}")

    def answer(self, call_id: str, reply: Reply) -> None:
        data = {"id": call_id, "ok": reply.ok, "text": reply.text, "image": reply.image}
        self._write(self._out / f"{call_id}.json", data)

    def _reply(self, job: Job, reply: Reply) -> None:
        """The answer to a call, once, with what the player has written meanwhile."""
        job.answered = True
        text = self.chat.take(job.client) + reply.text
        self.answer(job.id, Reply(text, reply.ok, reply.image))

    def _sweep(self) -> None:
        """Answers that nobody has come for: their program is gone."""
        for path in self._out.iterdir():
            with contextlib.suppress(OSError):
                if time.time() - path.stat().st_mtime > _KEEP:
                    path.unlink()

    def heartbeat(self) -> None:
        now = time.monotonic()
        backend = get_backend()
        state = "game" if backend.get_session_info().get("in_game") else "menu"
        status = json.dumps(
            {"pid": os.getpid(), "version": _version(), "state": state, "protocol": 1}
        )
        path = self.folder / "status.json"
        if status != self._status:
            self._status = status
            self._write(path, json.loads(status))
        elif now - self._beat >= 2.0:
            self._beat = now
            with contextlib.suppress(OSError):
                os.utime(path)
                self._sweep()

    # -- Calls ---------------------------------------------------------------------------------

    def poll(self) -> None:
        """Take new calls, look after the running ones. Returns to itself by a timer."""
        try:
            self._work()
        except Exception:  # noqa: BLE001 - the assistant must not stop for one bad file
            get_backend().log_error(f"[ai] {traceback.format_exc()}")
        finally:  # also after a time limit of the watchdog, which is no Exception
            busy = self.jobs or time.monotonic() - self._last_call < 20.0
            pause = _BUSY if busy else _IDLE
            scheduler.after(pause, self.poll, owner=OWNER, pause_in_menus=False)

    def _work(self) -> None:
        self.heartbeat()
        for path in sorted(self._in.glob("*.json"))[:16]:
            self._take(path)
        self._let_in()
        self.chat.collect(self.access.options["enabled"])
        self._look_after()
        self._publish()
        quiet = time.monotonic() - self._last_call
        if quiet > _ASLEEP and self._awake and not self.jobs:
            from spf import _agent_tools

            self._awake = False
            _agent_tools.forget()  # listening to the world costs time: not while nobody asks

    def _take(self, path: Path) -> None:
        try:
            call = json.loads(path.read_text(encoding="utf-8"))
            path.unlink()
            call_id = str(call["id"])
            if not (call_id.isascii() and call_id.isalnum() and len(call_id) <= 40):
                raise ValueError("bad id")
            wait = float(call.get("wait", _ANSWER_BY))
            str(call["key"]).encode()
            call = {
                "id": call_id,
                "key": str(call["key"]),
                "client": str(call.get("client", "")),
                "tool": str(call["tool"]),
                "args": dict(call.get("args") or {}),
                "wait": wait if math.isfinite(wait) else _ANSWER_BY,
            }
        except PermissionError:
            return  # still being written: next time
        except (OSError, ValueError, KeyError, TypeError) as exc:
            get_backend().log_warn(f"[ai] bad call ignored: {exc}")
            with contextlib.suppress(OSError):
                path.unlink()
            return
        if call["tool"] == "_ping":  # "Test the connection": tells nothing and does nothing
            return self.answer(call_id, Reply("pong"))
        if not call["key"]:
            return self.answer(call_id, Reply("The call has no key.", False))
        if not self.access.options["enabled"]:
            return self.answer(call_id, Reply(_OFF, False))
        known = self.access.id_of(call["key"]) in self.access.clients
        client = self.access.come(call["key"], call["client"])
        if client["access"] == "allowed":
            return self._run(call, client)
        if call["tool"] == "_cancel":
            return None
        if not known:
            get_backend().log_info(f"[ai] {client['title']} asks for access")
        if client["access"] != "pending":
            text = (
                "The player has not allowed this program. Ask them to press Allow in the game: "
                "Control Center (Shift+F5), AI Assistant tab. Do not retry before that."
            )
            return self.answer(call_id, Reply(text, False))
        self._waiting.append((call, client, time.monotonic() + _ASK_FOR))

    def _let_in(self) -> None:
        """Calls of programs that the player has not decided about yet."""
        now, still = time.monotonic(), []
        if not self.access.options["enabled"]:  # turned off while they were waiting
            for call, _, _ in self._waiting:
                self.answer(call["id"], Reply(_OFF, False))
            self._waiting = []
            return
        for call, client, end in self._waiting:
            if client["access"] == "allowed":
                self._run(call, client)
            elif client["access"] != "pending":
                self.answer(call["id"], Reply("The player pressed 'Not now'.", False))
            elif now >= end:
                text = (
                    "Waiting for the player's permission: they must press Allow in the game. The "
                    "question is shown when a save is loaded and no menu is open; it is also in "
                    "Control Center (Shift+F5), AI Assistant tab. Tell them, then call again."
                )
                self.answer(call["id"], Reply(text, False))
            else:
                still.append((call, client, end))
        self._waiting = still
        if self.access.waiting() and not self._asking:
            self._asking = True
            task = task_runner.spawn(self._ask(), owner=OWNER, name="ai.ask", session_bound=False)
            task.add_done_callback(
                lambda _: scheduler.after(  # not at once: a failure must not repeat every frame
                    2.0, lambda: setattr(self, "_asking", False), owner=OWNER, pause_in_menus=False
                )
            )

    async def _ask(self) -> None:
        from spf._player_ui import _LOADING, get_ui
        from spf.question import ask
        from spf.tasks import sleep

        for client in self.access.waiting():
            while client["access"] == "pending":
                ui = get_ui() if get_backend().get_session_info().get("in_game") else None
                if ui is not None and not ui.is_paused and not ui.is_open(_LOADING):
                    break
                await sleep(1.0, pause_in_menus=False)
            if client["access"] != "pending":
                continue  # decided in the Control Center meanwhile
            text = _say(
                f"{client['title']} wants to play and work in your game.\n\n"
                "Allow it? You will not be asked again.",
                f"{client['title']} хочет управлять вашей игрой.\n\n"
                "Разрешить? Больше спрашивать не будем.",
            )
            # "Not now" first: whatever closes windows presses the first button.
            options = [_say("Not now", "Не сейчас"), _say("Allow", "Разрешить")]
            button = await ask(text, options, cancel=0)
            if button == 1:
                self.access.decide(client["id"], True)
            elif button is not None and client["access"] == "pending":
                self.access.later(client)

    def _run(self, call: dict[str, Any], client: dict[str, Any]) -> None:
        from spf._agent_senses import attend
        from spf._agent_tools import ACTIONS, ALONE

        self._last_call, self._last_client, self._awake = time.monotonic(), client["title"], True
        tool, args = call["tool"], call["args"]
        if tool == "_cancel":  # the AI program gave up on a call
            job = self.jobs.get(str(args.get("id")))
            if job is not None and job.client is client:
                job.answered = True
                self.stop(job, "cancelled")
            return
        attend()
        action = ACTIONS.get(tool)
        if action is None:
            return self.answer(call["id"], Reply(f"No such action: {tool}", False))
        alone = tool in ALONE
        note = ""
        for other in [j for j in self.jobs.values() if alone and j.alone]:
            if other.client is not client:
                text = f"Busy: {other.client['title']} controls the player now ({other.tool})."
                return self.answer(call["id"], Reply(text, False))
            self.stop(other, "replaced by a new action")
            note = f"(stopped the previous action: {other.tool})\n"
        wait = min(max(call["wait"], 0.0), _ANSWER_BY)
        job = Job(call["id"], client, tool, args, alone, time.monotonic() + wait)
        self.jobs[job.id] = job

        async def work() -> Reply:
            try:
                reply = await action(self, args)
            except ValueError as exc:
                return Reply(f"{str(exc)[:1500]}.", False)
            except (KeyError, TypeError) as exc:
                hint = "Read the description of the action."
                return Reply(f"Bad arguments: {type(exc).__name__}: {exc}. {hint}", False)
            except Exception:  # noqa: BLE001
                return Reply(traceback.format_exc(limit=-4), False)
            reply.text = note + reply.text
            return reply

        job.task = task_runner.spawn(work(), owner=OWNER, name=f"ai.{tool}", session_bound=False)
        job.task.add_done_callback(lambda task: self._ended(job, task))

    def _ended(self, job: Job, task: AsyncTask) -> None:
        self.jobs.pop(job.id, None)
        if isinstance(task.result, Reply):
            job.reply = task.result
        elif job.woken:
            job.reply = Reply("The wait ended early: the player has written.")
        else:
            job.reply = Reply(f"Stopped: {job.stopped or task.error}.", False)
        self.done += 1
        self.failed += not job.reply.ok
        self.finished.append(job)
        self.journal.append(
            {
                "time": time.strftime("%H:%M:%S"),
                "client": job.client["title"],
                "tool": job.tool,
                "args": _brief(job.args),
                "ok": job.reply.ok,
                "answer": " ".join(job.reply.text.split())[:120],
                "full": job.reply.text[:1500],
                "seconds": round(job.seconds, 1),
            }
        )
        if not job.answered:
            self._reply(job, job.reply)

    def stop(self, job: Job, why: str) -> None:
        job.stopped = why
        if job.task is not None:
            job.task.cancel()

    def stop_all(self, why: str, but: str = "") -> int:
        """Cut everything short, also what the actions have left running."""
        jobs = [j for j in self.jobs.values() if j.id != but]
        for job in jobs:
            self.stop(job, why)
        return len(jobs)

    def end_all(self, why: str) -> None:
        """Give the game back: stop the actions and all they have left behind."""
        from spf import _agent_tools

        self.stop_all(why)
        _agent_tools.forget()
        release_all(OWNER)
        self._asking = False  # the question went with the tasks: it is asked anew
        scheduler.after(_BUSY, self.poll, owner=OWNER, pause_in_menus=False)

    def _look_after(self) -> None:
        from spf._agent_senses import News
        from spf._agent_tools import HEEDFUL

        now = time.monotonic()
        ago = float(get_backend().player_own_move_ago())
        for job in list(self.jobs.values()):
            taken = 0.0 <= ago < min(0.6, job.seconds)
            if job.alone and taken and self.access.options["interrupt"]:
                self.stop(job, "the player took the movement keys. Ask before you go on")
            elif (
                job.tool in HEEDFUL
                and not job.args.get("heedless")
                and job.args.get("job") is None
                and (why := News.alarm(job.start))
            ):
                self.stop(job, why)
            elif not job.answered and job.tool == "spf_wait" and self.chat.waits_for(job.client):
                job.woken = True
                self.stop(job, "the player has written")
            elif not job.answered and (
                now >= job.answer_by
                or (job.seconds > _PATIENCE and self.chat.waits_for(job.client) > 1.0)
            ):
                text = (
                    f"Still running after {job.seconds:.0f} s: {job.tool} {_brief(job.args)}. "
                    f'spf_wait with job "{job.id}" waits for its end, spf_stop stops it.'
                )
                self._reply(job, Reply(text))

    # -- What the player sees ------------------------------------------------------------------

    def state(self) -> dict[str, Any]:
        now = None
        job = next((j for j in reversed(self.jobs.values()) if j.tool != "spf_wait"), None)
        if job is not None:
            text = f"{doing(job.tool)} {_brief(job.args)}"
            seconds = round(job.seconds)
            now = {"client": job.client["title"], "text": text, "seconds": seconds}
        return {
            **self.access.options,
            "voice_name": self.access.voice_name,
            "voice_volume": self.access.voice_volume,
            "voices": [{"id": v.id, "name": v.name} for v in _voice_programs.found()],
            "voice_state": _voice_programs.program.state(),
            "now": now,
            "last_client": self._last_client,
            "last_ago": min(round(time.monotonic() - self._last_call), 9999)
            if self._last_client
            else 9999,
            "clients": list(self.access.clients.values()),
            "journal": list(self.journal),
            "chat_lines": self.chat.state(),
            "done": self.done,
            "failed": self.failed,
        }

    def _publish(self) -> None:
        state = self.state()
        if state["last_ago"] >= 60:  # the tab shows the first minute only: no new text every second
            state["last_ago"] = 9999
        text = json.dumps(state, ensure_ascii=False)
        if text != self._published:
            self._published = text
            get_backend().publish_agent_state(text)
        self._show_sign(state)

    def _show_sign(self, state: dict[str, Any]) -> None:
        from spf.ui import HudPanel

        now, text = state["now"], ""
        if state["hud"] and state["enabled"]:
            if now is not None:
                text = f"{now['client']}: {now['text']}"
            elif state["last_ago"] < 15:
                text = f"{state['last_client']}: " + _say("thinks", "думает")
        if text == self._hud_text:
            return
        self._hud_text = text
        if self._hud is None:
            self._hud = HudPanel(
                "spf_ai_sign", owner=OWNER, x=0.5, y=0.015, pivot_x=0.5, hide_when_paused=False
            )
        self._hud.clear_widgets()
        if text:
            self._hud.colored_text(text[:90], color=(1.0, 0.8, 0.35, 1.0))
            self._hud.show()
        else:
            self._hud.hide()

    # -- The Control Center --------------------------------------------------------------------

    def on_control(self, event: EventContext) -> None:
        """Buttons of the AI Assistant tab."""
        at = event.payload
        action, client = str(at.get("action", "")), str(at.get("id", ""))
        if action == "stop":
            self.chat.stopped()
            self.end_all("the player pressed Stop")
        elif action in ("allow", "deny"):
            self.access.decide(client, action == "allow")
        elif action == "forget":
            self.access.forget(client)
        elif action == "option":
            name, value = str(at.get("name", "")), bool(at.get("value"))
            self.access.set_option(name, value)
            if name in ("enabled", "voice") and not value:
                _voice_programs.program.stop()
            if name == "enabled" and not value:
                self.end_all("the player turned the assistant off")
        elif action == "voice":
            self._set_voice(str(at.get("name", "")), at.get("value"))
        if action in ("deny", "forget"):
            self.end_all("the player took the access away")
        allowed = {c["id"] for c in self.access.clients.values() if c["access"] == "allowed"}
        for job in list(self.jobs.values()):
            if job.client["id"] not in allowed:
                self.stop(job, "the player took the access away")

    def _set_voice(self, name: str, value: Any) -> None:
        if name == "try":
            text = _say("This is how I sound.", "Вот так я звучу.")
            task_runner.spawn(self.speak(text, "AI"), owner=OWNER, name="ai.voice")
        elif name == "voice_name":
            self.access.voice_name = str(value)
            chosen = _voice_programs.pick(self.access.voice_name)
            if chosen is None:
                _voice_programs.program.stop()
            else:  # a large model: let it load before the first line
                _voice_programs.program.warm(chosen)
        elif name == "voice_volume":
            self.access.voice_volume = min(max(int(value), 0), 100)
        self.access.save()

    async def speak(self, text: str, who: str, aloud: bool = True, **how: Any) -> bool:
        """A line with the voice that the player has chosen."""
        from spf.narrator import narrate

        voice = (self.access.voice_name or True) if aloud else False
        volume = self.access.voice_volume / 100
        return await narrate(text, who, voice=voice, volume=volume, **how)


_link: Link | None = None


def _version() -> str:
    from spf import __version__

    return str(__version__)


_LONG = ("code", "text", "find", "steps")


def _brief(args: dict[str, Any]) -> str:
    parts = []
    for key, value in args.items():
        if key in ("target", "npc"):
            parts.append(str(value))
        elif key not in _LONG:
            parts.append(f"{key}={value}")
        elif len(str(value)) < 40:
            parts.append(str(value))
    return " ".join(" ".join(parts).split())[:100]


_DOING = {
    "spf_look": ("looks around", "осматривается"),
    "spf_status": ("looks around", "осматривается"),
    "spf_film": ("watches", "присматривается:"),
    "spf_inspect": ("inspects", "изучает:"),
    "spf_build_find": ("looks for things", "ищет предметы:"),
    "spf_build_place": ("builds", "строит:"),
    "spf_build_change": ("rebuilds", "переставляет:"),
    "spf_build_done": ("checks the work", "проверяет работу:"),
    "spf_go": ("walks to", "идёт:"),
    "spf_use": ("uses", "использует:"),
    "spf_talk": ("talks", "разговаривает:"),
    "spf_fight": ("fights", "сражается:"),
    "spf_npc": ("directs", "управляет NPC:"),
    "spf_items": ("sorts items", "разбирает вещи:"),
    "spf_menu": ("works in the SPF menu", "работает в меню SPF:"),
    "spf_script": ("works on a script", "пишет скрипт:"),
    "spf_run_python": ("runs code", "выполняет код:"),
}


def doing(tool: str) -> str:
    return _say(*_DOING.get(tool, (tool.removeprefix("spf_"),) * 2))


def _say(english: str, russian: str) -> str:
    """In the language of the Control Center. All but Russian get English."""
    return russian if get_backend().control_center_state()[2] == "ru" else english


def get_link() -> Link | None:
    return _link


def start() -> None:
    """Called at every start of the runtime."""
    global _link
    _link = None
    folder = str(get_backend().get_paths().get("agent_dir") or "")
    if not folder:
        return
    try:
        _link = Link(Path(folder))
    except Exception as exc:  # noqa: BLE001 - scripts must run without the assistant too
        get_backend().log_error(f"[ai] the assistant is off: {exc}")
        return
    _link.poll()
    get_backend().log_info(f"[ai] waiting for programs in {folder}")


def stop() -> None:
    global _link
    if _link is not None:
        _link.end_all("SPF was reloaded. Call again")
        _link.access.save()
        scheduler.clear_owner(OWNER)
    _link = None


def handle(event: EventContext) -> bool:
    if event.name != "_spf_agent":
        return False
    if _link is not None:
        _link.on_control(event)
    return True
