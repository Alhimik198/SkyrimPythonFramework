from __future__ import annotations

from spf import runtime_loop
from spf._backend import module_owner_context
from spf.timers import TimerScheduler, after, every, scheduler


def test_one_shot_and_repeating_timers(isolated_spf_runtime) -> None:
    now = 100.0
    sched = TimerScheduler(clock=lambda: now)
    hits: list[str] = []

    sched.after(2.5, lambda: hits.append("once"))
    rep_id = sched.every(1.0, lambda: hits.append("repeat"))

    assert sched.tick(100.5) == 0
    assert hits == []

    assert sched.tick(101.0) == 1
    assert hits == ["repeat"]

    assert sched.tick(102.5) == 2
    assert hits == ["repeat", "repeat", "once"]
    assert sched.count() == 1

    assert sched.cancel(rep_id) is True
    assert sched.count() == 0


def test_timer_owner_cleanup_and_error_isolation(isolated_spf_runtime) -> None:
    now = 10.0
    sched = TimerScheduler(clock=lambda: now)
    ran: list[str] = []

    with module_owner_context("alpha"):
        sched.every(1.0, lambda: (_ for _ in ()).throw(ValueError("bad timer")))

    with module_owner_context("beta"):
        sched.after(1.0, lambda: ran.append("beta_ok"))

    fired = sched.tick(11.5)
    assert fired == 2
    assert ran == ["beta_ok"]
    assert any(d["category"] == "PythonError" for d in isolated_spf_runtime.diagnostics)

    removed = sched.clear_owner("alpha")
    assert removed == 1
    assert sched.count() == 0


def test_timer_pause_in_menus_behavior(tmp_path, isolated_spf_runtime) -> None:
    now = 0.0
    sched = TimerScheduler(clock=lambda: now)
    hits: list[str] = []

    sched.after(5.0, lambda: hits.append("game_once"), pause_in_menus=True)
    sched.after(5.0, lambda: hits.append("real_once"), pause_in_menus=False)

    sched.tick(2.0, paused=False)
    assert hits == []

    # Advance 4 seconds while paused in menus: real timer fires at 6.0, gameplay stays at 2.0
    sched.tick(6.0, paused=True)
    assert hits == ["real_once"]

    # Unpause and advance 2.5 more gameplay seconds (total gameplay = 4.5): still not due
    sched.tick(8.5, paused=False)
    assert hits == ["real_once"]

    # Advance 0.5 more gameplay seconds (total gameplay = 5.0): gameplay timer fires now
    sched.tick(9.0, paused=False)
    assert hits == ["real_once", "game_once"]

    # Also verify global runtime_loop.tick forwarding game_paused
    runtime_loop.bootstrap(str(tmp_path / "scripts"))
    loop_hits: list[str] = []
    runtime_loop.tick("[]", [], 100.0, False, False)
    after(2.0, lambda: loop_hits.append("loop_game"), pause_in_menus=True)
    every(2.0, lambda: loop_hits.append("loop_real"), pause_in_menus=False)

    runtime_loop.tick("[]", [], 102.0, False, True)
    assert loop_hits == ["loop_real"]
    runtime_loop.tick("[]", [], 104.0, False, False)
    assert loop_hits == ["loop_real", "loop_game", "loop_real"]
    assert scheduler.count() == 1
    runtime_loop.shutdown()
