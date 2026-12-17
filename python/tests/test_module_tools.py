"""Control Center module tools: activity log, delete, rollback of a failing saved version."""

from __future__ import annotations

import json

from spf import module_log, runtime_loop


def _module(scripts_dir, mod_id: str, code: str):
    d = scripts_dir / mod_id
    d.mkdir(parents=True, exist_ok=True)
    (d / "spf_module.json").write_text(json.dumps({"id": mod_id, "entry": "main.py"}), "utf-8")
    (d / "main.py").write_text(code, "utf-8")
    return d


def _ev(name: str, payload: dict) -> str:
    return json.dumps(
        [
            {
                "name": name,
                "source": "native",
                "timestamp_ms": 1,
                "session_gen": 1,
                "payload": payload,
            }
        ]
    )


def test_module_log_collects_logs_events_and_errors(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "scripts"
    _module(
        scripts,
        "chatty",
        "import spf\n"
        "@spf.on('ping')\n"
        "def h(e):\n"
        "    spf.log_info('hello ' + str(e.payload.get('who')))\n"
        "    if e.payload.get('boom'):\n"
        "        raise ValueError('kaboom')\n",
    )
    runtime_loop.bootstrap(str(scripts))
    runtime_loop.tick(_ev("ping", {"who": "Lydia", "ref_id": 0x000A2C94}), [], 1.0)
    runtime_loop.tick(_ev("ping", {"boom": True}), [], 2.0)

    lines = isolated_spf_runtime.module_logs["chatty"]
    kinds = [k for k, _ in lines]
    assert kinds[0] == "system" and "loaded" in lines[0][1]
    assert ("info", "hello Lydia") in lines
    events = [t for k, t in lines if k == "event"]
    assert events and events[0].startswith("ping") and "ref_id=0x000A2C94" in events[0]
    assert any(k == "error" and "kaboom" in t for k, t in lines)
    runtime_loop.shutdown()


def test_event_preview_is_compact() -> None:
    text = module_log.event_preview(
        "projectile_impact", {"pos": {"x": 1.25, "y": 2, "z": 3}, "session_gen": 4, "n": 5}
    )
    assert text == "projectile_impact  pos=(1.2, 2, 3) n=5"


def test_saved_version_that_fails_to_start_rolls_back(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "scripts"
    d = _module(
        scripts,
        "stable",
        "import spf\n@spf.on('ping')\ndef h(_e): spf.show_notification('v1')\n",
    )
    runtime_loop.bootstrap(str(scripts))
    # Half-written save: valid syntax, but fails while the module starts.
    (d / "main.py").write_text("import spf\nundefined_name_here()\n", "utf-8")
    runtime_loop.tick("[]", ["stable/main.py"], 1.0)

    mgr = runtime_loop.get_module_manager()
    assert mgr is not None
    st = mgr.modules["stable"]
    assert st.py_module is not None and not st.quarantined
    assert "previous version keeps running" in (st.last_error or "")
    runtime_loop.tick(_ev("ping", {}), [], 2.0)
    assert isolated_spf_runtime.mutations[-1] == ("show_notification", ("v1",))

    # The finished save applies normally and clears the error.
    (d / "main.py").write_text(
        "import spf\n@spf.on('ping')\ndef h(_e): spf.show_notification('v2')\n", "utf-8"
    )
    runtime_loop.tick(_ev("ping", {}), ["stable/main.py"], 3.0)
    assert isolated_spf_runtime.mutations[-1] == ("show_notification", ("v2",))
    assert not mgr.modules["stable"].last_error
    runtime_loop.shutdown()


def test_delete_module_unloads_and_removes_folder(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "scripts"
    d = _module(scripts, "doomed", "import spf\n@spf.on('ping')\ndef h(_e): pass\n")
    _module(scripts, "keeper", "x = 1\n")
    runtime_loop.bootstrap(str(scripts))
    mgr = runtime_loop.get_module_manager()
    assert mgr is not None

    runtime_loop.tick(_ev("_spf_module_delete", {"module_id": "doomed"}), [], 1.0)
    assert not d.exists()
    assert "doomed" not in mgr.modules and "keeper" in mgr.modules
    assert isolated_spf_runtime.recycled == [str(d)]
    states = json.loads(isolated_spf_runtime.published_modules_json)
    assert [s["id"] for s in states] == ["keeper"]
    # A late file event for the deleted folder must not resurrect it.
    runtime_loop.tick("[]", ["doomed/main.py"], 2.0)
    assert "doomed" not in mgr.modules
    runtime_loop.shutdown()


def test_delete_refuses_unknown_module(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "scripts"
    _module(scripts, "keeper", "x = 1\n")
    runtime_loop.bootstrap(str(scripts))
    mgr = runtime_loop.get_module_manager()
    assert mgr is not None
    ok, _ = mgr.delete_module("nope")
    assert not ok and (scripts / "keeper").is_dir()
    runtime_loop.shutdown()
