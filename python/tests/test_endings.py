"""What must hold when things end at a bad moment: cancelled, timed out, unloaded, another save."""

from __future__ import annotations

import json
import time

import pytest

import spf
from spf import _agent_link, _undo, acting, api, guard, player, runtime_loop
from spf._backend import get_backend, get_current_owner, module_owner_context
from spf._owner import release_all
from spf.events import bus
from spf.tasks import sleep, task_runner, together
from spf.timers import scheduler
from spf.types import EventContext, PapyrusFuture


def ticks(seconds: float = 0.6) -> None:
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        runtime_loop.tick([], [], time.monotonic())
        time.sleep(0.005)


def keys_down() -> set[int]:
    down: set[int] = set()
    for name, args in get_backend().mock.mutations if hasattr(get_backend(), "mock") else []:
        if name == "player_hold_key":
            (down.add if args[1] else down.discard)(args[0])
    for name, args in getattr(get_backend(), "mutations", []):
        if name == "player_hold_key":
            (down.add if args[1] else down.discard)(args[0])
    return down


# -- Tasks -----------------------------------------------------------------------------------


def test_cancelled_task_ends_as_its_own_module():
    seen = []

    async def work():
        try:
            await sleep(9)
        finally:
            seen.append(get_current_owner())

    task_runner.spawn(work(), owner="mod").cancel()
    assert seen == ["mod"]


def test_task_that_cancels_itself_still_ends_properly():
    seen, box = [], {}

    async def work():
        try:
            await sleep(0.01)
            box["me"].cancel()
            seen.append("goes on to its next await")
            await sleep(0.01)
            seen.append("never")
        finally:
            seen.append("end")

    box["me"] = task_runner.spawn(work(), owner="mod", session_bound=False)
    ticks()
    assert box["me"].done and seen == ["goes on to its next await", "end"]
    assert not task_runner.count()


def test_wait_in_an_end_does_not_skip_the_outer_ends():
    seen = []

    class Slow:
        async def __aenter__(self):
            return self

        async def __aexit__(self, *_):
            seen.append("inner")
            await sleep(0.3)

    async def work():
        try:
            async with Slow():
                await sleep(9)
        finally:
            seen.append("outer")

    task_runner.spawn(work(), owner="mod").cancel()
    assert seen == ["inner", "outer"]


def test_load_does_not_wake_tasks_that_wait_for_papyrus():
    seen = []
    fut = PapyrusFuture("c1", "Script", "Func")
    api._pending_papyrus_futures["c1"] = fut

    async def work():
        try:
            await fut
        except RuntimeError:
            seen.append("woken")

    task = task_runner.spawn(work(), owner="mod")
    runtime_loop.tick([{"name": "game_pre_load", "payload": {}}], [], time.monotonic())
    assert task.done and fut.done and not seen


def test_bad_callback_does_not_stop_the_others():
    seen = []
    for i in range(3):
        fut = PapyrusFuture(str(i), "Script", "Func")
        api._pending_papyrus_futures[str(i)] = fut
        fut.add_done_callback(lambda _, i=i: seen.append(i) if i else 1 / 0)
    with module_owner_context("gone"):
        fut.add_done_callback(lambda _: seen.append("of a module that is gone"))
    api.forget_papyrus_callbacks("gone")
    api.clear_pending_papyrus_futures()
    assert seen == [1, 2]


def test_together_tells_when_a_part_was_lost():
    out = []

    async def lost():
        raise guard.ScriptTimeout

    async def work():
        try:
            await together(sleep_a_little(), lost())
        except RuntimeError as exc:
            out.append(str(exc))

    async def sleep_a_little():
        await sleep(0.01)

    task_runner.spawn(work(), session_bound=False)
    ticks()
    assert out and "did not end" in out[0]


# -- Events ----------------------------------------------------------------------------------


def test_handler_taken_away_meanwhile_is_not_called():
    seen = []
    second = 0

    def first(_ev):
        seen.append(1)
        bus.unsubscribe(second)

    bus.subscribe("x", first, priority=1)
    second = bus.subscribe("x", lambda _: seen.append(2))
    bus.dispatch(EventContext.from_dict({"name": "x"}))
    assert seen == [1]


def test_once_is_once_even_from_inside():
    seen = []

    def handler(ev):
        seen.append(1)
        if len(seen) < 5:
            bus.dispatch(ev)

    bus.subscribe("x", handler, once=True)
    bus.dispatch(EventContext.from_dict({"name": "x"}))
    assert seen == [1] and not bus.subscriber_count("x")


# -- Keys and the view -----------------------------------------------------------------------


def test_key_goes_up_when_the_last_hand_lets_go():
    with player.holding("forward"):
        with player.holding("forward"):
            pass
        assert keys_down() == {17}
    assert not keys_down()


def test_overlapping_focus_lets_go_at_the_end():
    a, b = player.focus(0x501), player.focus(0x502)
    a.__enter__()
    b.__enter__()
    a.__exit__(None, None, None)
    assert player.looking_at() == 0x502
    b.__exit__(None, None, None)
    assert player.looking_at() == 0


def test_unloaded_module_holds_nothing():
    with module_owner_context("mod"):
        hold = player.holding("forward")
        hold.__enter__()
        player.keep_looking(0x501)
        spf.set_god_mode(True)
        spf.set_dont_move(0x501)
        player.set_game_speed(0.3)
        acting._loans[0x501] = acting._Loan("mod", 0)
    release_all("mod")
    assert not keys_down() and not player.looking_at() and not acting._loans
    done = [m for m in get_backend().mutations if m[0] in ("god", "set_god_mode", "god_mode")]
    assert done[-1][1] in ((False,), False)
    assert ("player_game_speed", (1.0,)) in get_backend().mutations
    assert not _undo._undo


def test_another_save_ends_what_belongs_to_the_player_only():
    seen = []
    _undo.remember(("speed",), lambda: seen.append("speed"))
    _undo.remember(("dont move", 0xFF000801), lambda: seen.append("somebody else now"))
    _undo.remember(("game setting", "f"), lambda: seen.append("setting"), session=False)
    _undo.end_session()
    assert seen == ["speed"]
    _undo.undo_for("")
    assert seen == ["speed", "setting"]


# -- The assistant ---------------------------------------------------------------------------


@pytest.fixture
def link(tmp_path):
    get_backend().paths["agent_dir"] = str(tmp_path / "ai")
    get_backend().session["in_game"] = True
    _agent_link.start()
    yield _agent_link.get_link()
    _agent_link.stop()


def control(**payload) -> None:
    _agent_link.handle(
        EventContext.from_dict({"name": "_spf_agent", "source": "ui", "payload": payload})
    )


def put(link, call_id, tool, **args) -> None:
    call = {"id": call_id, "key": "k", "client": "x", "tool": tool, "args": args, "wait": 45}
    (link.folder / "in" / f"{call_id}.json").write_text(json.dumps(call), encoding="utf-8")


def test_stop_during_the_question_asks_anew(link):
    put(link, "a1", "spf_status")
    ticks()
    assert link._asking
    control(action="stop")
    assert not link._asking
    ticks()
    assert link._asking


def test_link_survives_a_time_limit(link, monkeypatch):
    def slow():
        raise guard.ScriptTimeout

    monkeypatch.setattr(link, "heartbeat", slow)
    ticks(0.3)
    monkeypatch.undo()
    put(link, "z1", "_ping")
    ticks(0.6)
    assert (link.folder / "out" / "z1.json").exists()


def test_nothing_goes_on_after_the_access_is_taken_away(link):
    link.access.come("k", "x")
    client = link.access.id_of("k")
    link.access.decide(client, True)
    spf._probe = []
    put(link, "a1", "spf_run_python", code="spf.every(0.02, lambda: spf._probe.append(1))")
    ticks()
    assert spf._probe
    control(action="deny", id=client)
    count = len(spf._probe)
    ticks()
    assert len(spf._probe) == count
    del spf._probe


def test_call_that_waited_does_not_run_when_turned_off(link):
    put(link, "a1", "spf_run_python", code="print('ran')")
    ticks()
    control(action="option", name="enabled", value=False)
    control(action="allow", id=link.access.id_of("k"))
    ticks()
    answer = json.loads((link.folder / "out" / "a1.json").read_text(encoding="utf-8"))
    assert "turned the assistant off" in answer["text"]


@pytest.mark.parametrize("text", ["{}", '{"options": {}, "clients": {"a": 1}}', "[]"])
def test_spoilt_list_of_programs_is_begun_anew(tmp_path, text):
    folder = tmp_path / "ai"
    folder.mkdir()
    (folder / "clients.json").write_text(text, encoding="utf-8")
    get_backend().paths["agent_dir"] = str(folder)
    _agent_link.start()
    assert _agent_link.get_link() is not None
    _agent_link.stop()
    assert not scheduler.count() if hasattr(scheduler, "count") else True
