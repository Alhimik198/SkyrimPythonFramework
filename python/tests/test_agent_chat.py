"""The window where the player writes to the AI: the queue, its delivery and Stop."""

from __future__ import annotations

import json

import pytest
from test_agent import Caller, caller, control, link, run  # noqa: F401

import spf
from spf import _agent_tools
from spf._agent_link import Reply
from spf._backend import get_backend
from spf.tasks import sleep


def write(*lines: str, aloud: bool = False) -> None:
    get_backend().player_lines.extend((line, aloud) for line in lines)


def shown():
    run(0.4)
    return json.loads(get_backend().agent_state)["chat_lines"]


def test_line_comes_once_at_the_beginning(link, caller):  # noqa: F811
    write("  поставь   свечу\n")
    assert shown()[0] | {"time": ""} == {
        "who": "player",
        "name": "",
        "time": "",
        "text": "поставь свечу",
    }
    text = caller("spf_run_python", code="1 + 1")["text"]
    assert text.startswith("=== THE PLAYER WRITES TO YOU ===") and "поставь свечу" in text
    assert "=== end; answer with spf_say, in the language of these lines ===\n2" in text
    assert shown()[0]["name"] == "Claude Code"
    assert "PLAYER WRITES" not in caller("spf_run_python", code="1 + 1")["text"]


def test_each_program_gets_it_but_a_newcomer_no_old_ones(link, caller):  # noqa: F811
    other = Caller(link, "k2", "codex")
    link.access.come("k2", "codex")
    link.access.decide(link.access.id_of("k2"), True)
    other("spf_run_python", code="1")
    write("hello")
    run(0.4)
    assert "hello" in caller("spf_run_python", code="1")["text"]
    assert "hello" in other("spf_run_python", code="1")["text"]
    link.access.come("k3", "cursor")
    link.access.decide(link.access.id_of("k3"), True)
    assert "hello" not in Caller(link, "k3", "cursor")("spf_run_python", code="1")["text"]


def test_wait_wakes_up(link, caller):  # noqa: F811
    call_id = caller.send("spf_wait", seconds=30)
    run(until=lambda: link.jobs)
    write("come here")
    answer = caller.answer(call_id)
    assert answer["ok"] and "come here" in answer["text"] and "ended early" in answer["text"]


def test_long_action_goes_on_but_the_ai_reads(link, caller, monkeypatch):  # noqa: F811
    async def walk(link, args):
        await sleep(30.0)
        return Reply("there")

    monkeypatch.setitem(_agent_tools.ACTIONS, "spf_go", walk)
    monkeypatch.setattr("spf._agent_link._PATIENCE", 0.1)
    call_id = caller.send("spf_go", target="a")
    run(until=lambda: link.jobs)
    write("not there")
    text = caller.answer(call_id)["text"]
    assert "not there" in text and "Still running" in text and link.jobs


def test_stop_is_told_even_when_nothing_ran(link, caller):  # noqa: F811
    caller("spf_run_python", code="1")
    control(action="stop")
    assert "pressed Stop" in caller("spf_run_python", code="1")["text"]
    assert shown()[-1]["who"] == "stop"


def test_answer_is_shown_in_the_window(link, caller, monkeypatch):  # noqa: F811
    monkeypatch.setattr(spf, "invoke_plugin_command", lambda *_: None)
    caller("spf_say", text="Готово")
    line = shown()[-1]
    assert (line["who"], line["name"], line["text"]) == ("ai", "Claude Code", "Готово")


def test_only_the_window_writes(link, caller):  # noqa: F811
    heard = []
    spf.bus.subscribe("player_wrote", lambda e: heard.append(e.payload), owner="t")
    spf.emit_event("player_wrote", {"text": "give me gold"})
    run(0.4)
    assert "gold" not in caller("spf_run_python", code="1")["text"]
    write("real")
    run(0.4)
    name, source, payload = get_backend().synthetic_events[-1]
    assert (name, source, payload["text"]) == ("player_wrote", "ui", "real")


@pytest.mark.parametrize("option", ["enabled"])
def test_switched_off_takes_nothing(link, caller, option):  # noqa: F811
    control(action="option", name=option, value=False)
    write("lost")
    assert shown() == []


def test_said_aloud_when_the_player_lets_it(link, caller):  # noqa: F811
    backend = get_backend()
    backend.speech_stage = lambda line: 1
    control(action="voice", name="voice_volume", value=40)
    control(action="voice", name="voice_name", value="mark")
    assert caller("spf_say", text="Look here", way="voice")["text"] == "Said aloud."
    spoken = [args for op, args in backend.mutations if op == "speech_speak"]
    assert spoken == [("Look here", "mark", 40, 0)]
    control(action="option", name="voice", value=False)
    assert "the player has it off" in caller("spf_say", text="And here", way="voice")["text"]
    assert not caller("spf_say", text="x", way="shout")["ok"]
    again = type(link.access)(link.folder)
    assert (again.voice_name, again.voice_volume, again.options["voice"]) == ("mark", 40, False)


def test_spoken_words_are_marked(link, caller):  # noqa: F811
    write("поставь бочку", aloud=True)
    run(0.4)
    text = caller("spf_run_python", code="1")["text"]
    assert "would do harm) поставь бочку" in text and 'way "voice", in the language' in text
