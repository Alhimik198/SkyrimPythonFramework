"""spf.extenders: long lists come in pages, as the window of UIExtensions holds 128 rows."""

from __future__ import annotations

import asyncio
from collections.abc import Sequence
from typing import Any

import pytest

from spf import extenders


@pytest.fixture
def shown(monkeypatch: pytest.MonkeyPatch) -> tuple[list[list[str]], list[int]]:
    """(what the player saw, what the player answers)"""
    seen: list[list[str]] = []
    answers: list[int] = []

    class Menu:
        def __init__(self) -> None:
            self.rows: list[str] = []

        async def AddEntryItem(self, text: str, *_: Any) -> None:
            self.rows.append(text)

        async def OpenMenu(self, *_: Any) -> None:
            seen.append(self.rows)

        async def GetResultInt(self) -> int:
            return answers.pop(0)

    async def menu(_name: str) -> Menu:
        return Menu()

    monkeypatch.setattr(extenders, "_menu", menu)
    return seen, answers


def pick(options: Sequence[str]) -> int | None:
    return asyncio.run(extenders.choose(options))


def test_a_short_list_is_shown_as_it_is(shown: tuple[list[list[str]], list[int]]) -> None:
    seen, answers = shown
    answers += [2, -1]
    assert pick(["a", "b;;c", "d"]) == 2
    assert seen == [["a", "b; ;c", "d"]]
    assert pick([str(i) for i in range(128)]) is None
    assert len(seen[1]) == 128
    assert pick([]) is None


def test_a_long_list_turns_its_pages(shown: tuple[list[list[str]], list[int]]) -> None:
    seen, answers = shown
    options = [str(i) for i in range(300)]
    answers += [126, 127, 0, 127, 5]  # on, on, back, on, a row of the last page
    assert pick(options) == 252 + 4
    assert all(len(rows) <= 128 for rows in seen)
    assert seen[0][-1] == ">>> 2/3" and seen[1][0] == "<<< 1/3" and seen[1][-1] == ">>> 3/3"
    assert seen[2][:2] == ["<<< 2/3", "252"] and seen[2][-1] == "299"
    assert options == [
        *seen[0][:-1],
        *seen[1][1:-1],
        *seen[2][1:],
    ]


def test_esc_on_any_page(shown: tuple[list[list[str]], list[int]]) -> None:
    _, answers = shown
    answers += [126, -1]
    assert pick([str(i) for i in range(200)]) is None
