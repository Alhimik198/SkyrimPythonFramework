"""spf.ask: a question to the player and its answer."""

from __future__ import annotations

import pytest

import spf
from spf.events import bus
from spf.timers import scheduler
from spf.types import EventContext

BOX = {
    "paused": True,
    "menus": ["MessageBoxMenu"],
    "message": "Well?",
    "buttons": ["Yes", "No"],
    "talking_to": 0,
    "speaking": False,
    "topics": [],
    "subtitles": [],
}


@pytest.fixture
def clock(isolated_spf_runtime, monkeypatch):
    now = [0.0]
    monkeypatch.setattr("time.monotonic", lambda: now[0])
    monkeypatch.setattr(scheduler, "_clock", lambda: now[0])

    def run(seconds: float) -> None:
        for _ in range(round(seconds / 0.05)):
            now[0] += 0.05
            scheduler.tick(now[0])

    return isolated_spf_runtime, run


def _asked(mock) -> tuple:
    return next(args for op, args in mock.mutations if op == "ask_question")


def _start(**options) -> list:
    answers: list = []

    async def scene() -> None:
        answers.append(await spf.ask("Well?", ["Yes", "No"], **options))

    spf.spawn_task(scene())
    return answers


def test_answer(clock) -> None:
    mock, run = clock
    mock.ui_state = BOX
    answers = _start(cancel=1)
    question, text, buttons, cancel = _asked(mock)
    assert (text, buttons, cancel) == ("Well?", ["Yes", "No"], 1)
    run(10.0)
    assert answers == []
    for other in (question + 1, question):
        payload = {"question_id": other, "button": 1}
        bus.dispatch(EventContext("question_answered", "native", 0, 0, payload))
    assert answers == [1]


def test_the_box_is_gone_without_an_answer(clock) -> None:
    mock, run = clock
    mock.ui_state = {**BOX, "message": None}
    answers = _start()
    run(5.0)
    assert answers == [None]


def test_wrong_options() -> None:
    for options, cancel in (([], None), (["a"] * 11, None), (["a"], 1)):
        with pytest.raises(ValueError):
            spf.ask("Well?", options, cancel=cancel).send(None)
