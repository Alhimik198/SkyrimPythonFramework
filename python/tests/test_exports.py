"""Tests for spf.exports (Papyrus -> Python CallPython with return values)."""

from __future__ import annotations

import spf
from spf import exports, tasks
from spf._backend import module_owner_context


def _call(name, args, cid="pc:1"):
    exports.handle_call({"call_id": cid, "function": name, "args": args})


def test_sync_export_returns_value(isolated_spf_runtime):
    with module_owner_context("mymod"):

        @spf.papyrus_callable()
        def bonus(level, boss):
            return level * (2.5 if boss else 1.0)

    _call("MyMod.Bonus", [4, True])
    assert isolated_spf_runtime.python_call_results[-1] == ("pc:1", True, 10.0)
    assert exports.clear_owner("mymod") == 1
    _call("mymod.bonus", [1, False], "pc:2")
    assert isolated_spf_runtime.python_call_results[-1] == ("pc:2", False, None)


def test_failing_and_async_exports(isolated_spf_runtime):
    @spf.papyrus_callable("Boom")
    def boom():
        raise ValueError("x")

    @spf.papyrus_callable("Later")
    async def later(x):
        await tasks.sleep(0.5)
        return {"form_id": x}

    _call("boom", [], "pc:3")
    assert isolated_spf_runtime.python_call_results[-1] == ("pc:3", False, None)
    _call("later", [20], "pc:4")
    assert all(r[0] != "pc:4" for r in isolated_spf_runtime.python_call_results)
    from spf.timers import scheduler

    scheduler.tick(1e9)
    assert ("pc:4", True, {"form_id": 20}) in isolated_spf_runtime.python_call_results


def test_form_like_results_serialize_to_form_id():
    from spf.exports import _to_json_default

    class Snap:
        form_id = 0x14

    assert _to_json_default(Snap()) == {"form_id": 0x14}


def test_respond_replaces_non_finite_floats() -> None:
    import json

    from spf import exports

    out = exports._finite({"a": float("nan"), "b": [1.5, float("inf")], "c": "x"})
    assert out == {"a": None, "b": [1.5, None], "c": "x"}
    json.dumps(out, allow_nan=False)


def test_guard_run_sets_owner_context() -> None:
    from spf import guard
    from spf._backend import get_current_owner

    seen = []
    guard.run(lambda: seen.append(get_current_owner()), "ctx", owner="mod_x")
    assert seen == ["mod_x"]


def test_nested_failure_keeps_error_streak() -> None:
    from spf import guard

    guard.reset_stats("mod_y")

    def outer() -> None:
        guard.run(lambda: 1 / 0, "inner", owner="mod_y")

    guard.run(outer, "outer", owner="mod_y")
    snap = {s["owner"]: s for s in guard.stats_snapshot()}
    assert snap["mod_y"]["errors"] == 1
    assert guard._owner_stats("mod_y").error_streak == 1
