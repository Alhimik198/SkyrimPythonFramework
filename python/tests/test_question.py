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
    run(0.2)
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


LONG = [f"A dish with a long name {i}" for i in range(4)]


def _ask_long(mock) -> list:
    answers: list = []

    async def scene() -> None:
        answers.append(await spf.ask("Well?", [*LONG, "Nothing"], cancel=4))

    mock.ui_state = BOX
    spf.spawn_task(scene())
    return answers


def test_many_options_stand_in_a_column(clock) -> None:
    mock, run = clock
    root = "_root.MessageMenu."
    values = {"MessageButtons.length": 5.0, "Background_mc._height": 186.0, "Divider._y": 2.0}
    values |= {"ButtonContainer._x": -400.0, "ButtonContainer._width": 800.0}
    for i in range(5):
        button = f"ButtonContainer.Button{i}."
        values |= {f"{button}_x": 50.0 + 200 * i, f"{button}_width": 100.0}
        values[f"{button}_height"] = 40.0
    mock.menu_values.update({root + name: value for name, value in values.items()})
    answers = _ask_long(mock)
    run(0.5)
    spots = [
        tuple(mock.menu_values[f"{root}ButtonContainer.Button{i}.{axis}"] for axis in ("_x", "_y"))
        for i in range(5)
    ]
    assert spots == [(50.0, 30.0 * i) for i in range(5)]
    assert mock.menu_values[root + "ButtonContainer._x"] == -50.0
    assert len([op for op, _ in mock.mutations if op == "ask_question"]) == 1
    payload = {"question_id": _asked(mock)[0], "button": 2}
    bus.dispatch(EventContext("question_answered", "native", 0, 0, payload))
    run(0.2)
    assert answers == [2]


def test_other_windows_get_a_numbered_list(clock) -> None:
    mock, run = clock
    _ask_long(mock)
    run(4.0)
    asked = [args for op, args in mock.mutations if op == "ask_question"]
    _question, text, buttons, _cancel = asked[-1]
    assert len(asked) == 2 and buttons == ["1", "2", "3", "4", "Nothing"]
    assert text.splitlines()[0] == "Well?" and text.endswith(f"4. {LONG[3]}")
