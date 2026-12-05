from spf import runtime_loop
from spf.timers import TimerScheduler, scheduler


def test_seconds_until_next_none_when_empty():
    s = TimerScheduler(clock=lambda: 0.0)
    assert s.seconds_until_next(0.0) is None


def test_seconds_until_next_reports_earliest():
    s = TimerScheduler(clock=lambda: 10.0)
    s.after(2.0, lambda: None)
    s.after(0.5, lambda: None)
    assert abs(s.seconds_until_next(10.0) - 0.5) < 1e-9


def test_paused_skips_menu_paused_timers():
    s = TimerScheduler(clock=lambda: 0.0)
    s.after(0.1, lambda: None, pause_in_menus=True)
    assert s.seconds_until_next(0.0, paused=True) is None


def test_tick_accepts_list_and_returns_wait():
    scheduler.clear_all()
    wait = runtime_loop.tick([], [], 100.0)
    assert wait == runtime_loop.IDLE_WAIT_SEC
    scheduler.after(0.01, lambda: None, now=100.0)
    wait = runtime_loop.tick([{"name": "x", "payload": {}}], [], 100.0)
    assert 0.0 <= wait <= 0.011
    scheduler.clear_all()
