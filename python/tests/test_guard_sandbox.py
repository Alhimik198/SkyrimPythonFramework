"""Tests for spf.guard (watchdog accounting, quarantine) and spf.sandbox (trust levels)."""

from __future__ import annotations

import json

import pytest

from spf import guard, runtime_loop, sandbox


@pytest.fixture(autouse=True)
def _clean():
    guard.reset_stats()
    yield
    runtime_loop.shutdown()
    sandbox.uninstall()
    guard.reset_stats()


def _write_module(root, mod_id, body, trust=None):
    d = root / mod_id
    d.mkdir(parents=True)
    manifest = {"id": mod_id, "name": mod_id, "version": "1.0.0", "entry": "main.py"}
    if trust:
        manifest["trust_level"] = trust
    (d / "spf_module.json").write_text(json.dumps(manifest), encoding="utf-8")
    (d / "main.py").write_text(body, encoding="utf-8")
    return d


def _tick(events, now=1.0):
    runtime_loop.tick(json.dumps(events), [], now)


def test_run_isolates_errors_and_resets_streak():
    calls = []
    assert guard.run(lambda: 1 / 0, "ctx", "m") is None
    assert guard.run(lambda: calls.append(1) or 5, "ctx", "m") == 5
    snap = {s["owner"]: s for s in guard.stats_snapshot()}["m"]
    assert snap["calls"] == 2 and snap["errors"] == 1
    assert guard.pending_quarantine() == {}


def test_timeouts_and_error_streak_queue_quarantine():
    def boom():
        raise guard.ScriptTimeout()

    for _ in range(3):
        assert guard.run(boom, "slow", "slowmod") is None
    for _ in range(10):
        guard.run(lambda: 1 / 0, "bad", "badmod")
    pending = guard.pending_quarantine()
    assert "timeout" in pending["slowmod"] and "consecutive" in pending["badmod"]


def test_failing_module_is_quarantined_and_unsubscribed(isolated_spf_runtime, tmp_path):
    scripts = tmp_path / "s1"
    _write_module(
        scripts, "crashy", "import spf\n@spf.on('ping')\ndef h(ev):\n    raise ValueError('x')\n"
    )
    runtime_loop.bootstrap(str(scripts))
    from spf.events import bus

    assert bus.subscriber_count("ping") == 1
    _tick([{"name": "ping", "source": "t", "payload": {}}] * 10)
    states = {s["id"]: s for s in runtime_loop._manager.summarize_states()}
    assert states["crashy"]["quarantined"] is True
    assert "Quarantined" in states["crashy"]["last_error"]
    assert states["crashy"]["errors"] == 10
    assert bus.subscriber_count("ping") == 0


def test_sandbox_blocks_by_trust_level(isolated_spf_runtime, tmp_path):
    scripts = tmp_path / "s2"
    _write_module(scripts, "plain", "import ctypes\n")
    _write_module(scripts, "power", "import ctypes\n", trust="trusted")
    _write_module(
        scripts,
        "lazy",
        "import spf\n@spf.on('go')\ndef h(ev):\n    import subprocess  # noqa\n",
    )
    _write_module(scripts, "net", "import socket\n", trust="restricted")
    _write_module(scripts, "sneaky", "import ctypes\n", trust="trusted")
    isolated_spf_runtime.config["trusted_modules"] = "power"
    runtime_loop.bootstrap(str(scripts))
    states = {s["id"]: s for s in runtime_loop._manager.summarize_states()}
    assert states["plain"]["quarantined"] and "SPF sandbox" in states["plain"]["last_error"]
    assert not states["power"]["quarantined"] and states["power"]["trust_level"] == "trusted"
    assert states["net"]["quarantined"]
    # claiming "trusted" without being listed in trusted_modules does not grant it
    assert states["sneaky"]["quarantined"] and states["sneaky"]["trust_level"] == "standard"
    assert not states["lazy"]["quarantined"]
    _tick([{"name": "go", "source": "t", "payload": {}}])
    assert any(
        "SPF sandbox" in s["last_error"] for s in guard.stats_snapshot() if s["owner"] == "lazy"
    )
    # framework / stdlib imports stay unaffected
    import json as _json  # noqa: F401


def test_default_trust_trusted_disables_guard(isolated_spf_runtime):
    isolated_spf_runtime.config["default_trust_level"] = "trusted"
    assert sandbox.effective_trust("standard") == "trusted"
    isolated_spf_runtime.config["default_trust_level"] = "standard"
    assert sandbox.effective_trust("bogus") == "standard"


def test_sandbox_blocks_os_system_and_import_globals_bypass(isolated_spf_runtime, tmp_path):
    scripts = tmp_path / "s3"
    _write_module(scripts, "osys", "import os\nos.system('echo hi')\n")
    _write_module(scripts, "bypass", "__import__('subprocess', {})\n")
    runtime_loop.bootstrap(str(scripts))
    states = {s["id"]: s for s in runtime_loop._manager.summarize_states()}
    assert states["osys"]["quarantined"] and "os.system" in states["osys"]["last_error"]
    assert states["bypass"]["quarantined"] and "SPF sandbox" in states["bypass"]["last_error"]
