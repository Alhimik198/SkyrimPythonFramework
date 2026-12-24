from __future__ import annotations

import json

from spf import runtime_loop
from spf.events import bus
from spf.hot_reload import ModuleManager
from spf.timers import scheduler


def test_hot_reload_rollback_and_dependency_cascade(tmp_path, isolated_spf_runtime) -> None:
    scripts_dir = tmp_path / "scripts"
    base_dir = scripts_dir / "base_mod"
    dep_dir = scripts_dir / "child_mod"
    base_dir.mkdir(parents=True)
    dep_dir.mkdir(parents=True)

    (base_dir / "spf_module.json").write_text(
        json.dumps({"id": "base_mod", "entry": "main.py", "reloadable": True}),
        encoding="utf-8",
    )
    (dep_dir / "spf_module.json").write_text(
        json.dumps(
            {
                "id": "child_mod",
                "entry": "main.py",
                "reloadable": True,
                "dependencies": ["base_mod"],
            }
        ),
        encoding="utf-8",
    )

    base_py = base_dir / "main.py"
    dep_py = dep_dir / "main.py"
    base_py.write_text(
        'import spf\n@spf.on("ping")\ndef h(_e): spf.show_notification("base_v1")\n',
        encoding="utf-8",
    )
    dep_py.write_text(
        'import spf\n@spf.on("child_ping")\ndef c(_e): spf.show_notification("child_v1")\n',
        encoding="utf-8",
    )

    runtime_loop.bootstrap(str(scripts_dir))
    assert bus.subscriber_count("ping") == 1
    assert bus.subscriber_count("child_ping") == 1

    # Broken syntax on base_mod must roll back (keep base_v1 handler alive!)
    base_py.write_text("def broken(:\n    pass\n", encoding="utf-8")
    runtime_loop.tick("[]", ["base_mod/main.py"], 10.0)

    mgr = runtime_loop.get_module_manager()
    state = mgr.modules["base_mod"] if mgr is not None else None
    assert state is not None and state.quarantined is False and state.py_module is not None
    assert "SyntaxError" in (state.last_error or "")
    assert bus.subscriber_count("ping") == 1

    # Valid edit to base_mod reloads BOTH base_mod and dependent child_mod cleanly
    base_py.write_text(
        'import spf\n@spf.on("ping")\ndef h(_e): spf.show_notification("base_v2")\n',
        encoding="utf-8",
    )
    ev_batch = json.dumps(
        [{"name": "ping", "source": "ui", "timestamp_ms": 1, "session_gen": 1, "payload": {}}]
    )
    runtime_loop.tick(
        ev_batch,
        ["base_mod/main.py"],
        11.0,
    )
    assert isolated_spf_runtime.mutations[-1] == ("show_notification", ("base_v2",))
    assert mgr.modules["child_mod"].load_count >= 2
    assert scheduler.count() == 0
    runtime_loop.shutdown()


def test_manifest_enable_disable_owner_cleanup_and_invalid_json(
    tmp_path, isolated_spf_runtime
) -> None:
    scripts_dir = tmp_path / "scripts"
    mod_dir = scripts_dir / "toggle_mod"
    mod_dir.mkdir(parents=True)
    manifest_file = mod_dir / "spf_module.json"
    entry_file = mod_dir / "main.py"

    manifest_file.write_text(
        json.dumps({"id": "toggle_mod", "entry": "main.py", "enabled": True, "reloadable": True}),
        encoding="utf-8",
    )
    entry_file.write_text(
        (
            "import spf\n"
            '@spf.on("actor_hit")\n'
            "def on_hit(_e): pass\n"
            '@spf.on_hotkey("F6", shift=True)\n'
            "def on_key(_e): pass\n"
            'spf.add_damage_rule("mod_ward", target_player_only=True, multiplier=0.5)\n'
        ),
        encoding="utf-8",
    )

    runtime_loop.bootstrap(str(scripts_dir))
    assert "actor_hit" in isolated_spf_runtime.subscribed_events
    assert (0x75, True, False, False) in isolated_spf_runtime.registered_hotkeys
    assert any(
        r["id"] == "mod_ward" and r["owner"] == "toggle_mod"
        for r in isolated_spf_runtime.combat_rules
    )

    # Disabling via spf_module.json unloads module, clears hotkeys/rules, and syncs UI
    manifest_file.write_text(
        json.dumps({"id": "toggle_mod", "entry": "main.py", "enabled": False, "reloadable": True}),
        encoding="utf-8",
    )
    runtime_loop.tick("[]", ["toggle_mod/spf_module.json"], 12.0)

    mgr = runtime_loop.get_module_manager()
    assert mgr is not None
    assert "actor_hit" not in isolated_spf_runtime.subscribed_events
    assert (0x75, True, False, False) not in isolated_spf_runtime.registered_hotkeys
    assert isolated_spf_runtime.combat_rules == []
    states = json.loads(isolated_spf_runtime.published_modules_json)
    assert any(s["id"] == "toggle_mod" and s["enabled"] is False for s in states)

    # Corrupted spf_module.json must not crash tick()
    manifest_file.write_text("{ broken json", encoding="utf-8")
    runtime_loop.tick("[]", ["toggle_mod/spf_module.json"], 13.0)
    assert any(d["category"] == "ModuleLoader" for d in isolated_spf_runtime.diagnostics)

    # Re-enabling via spf_module.json loads the module cleanly again
    manifest_file.write_text(
        json.dumps({"id": "toggle_mod", "entry": "main.py", "enabled": True, "reloadable": True}),
        encoding="utf-8",
    )
    runtime_loop.tick("[]", ["toggle_mod/spf_module.json"], 14.0)
    assert "actor_hit" in isolated_spf_runtime.subscribed_events
    assert (0x75, True, False, False) in isolated_spf_runtime.registered_hotkeys
    states = json.loads(isolated_spf_runtime.published_modules_json)
    assert any(s["id"] == "toggle_mod" and s["enabled"] is True for s in states)
    runtime_loop.shutdown()


def test_relative_helper_imports_are_private_and_reload(tmp_path, isolated_spf_runtime) -> None:
    scripts_dir = tmp_path / "scripts"
    for mod_id, word in (("mod_a", "alpha"), ("mod_b", "beta")):
        d = scripts_dir / mod_id
        (d / "sub").mkdir(parents=True)
        (d / "spf_module.json").write_text(
            json.dumps({"id": mod_id, "entry": "main.py"}), encoding="utf-8"
        )
        # Same helper file name in both modules: must not collide.
        (d / "utils.py").write_text(f'WORD = "{word}"\n', encoding="utf-8")
        (d / "sub" / "__init__.py").write_text("", encoding="utf-8")
        (d / "sub" / "deep.py").write_text(
            "from ..utils import WORD\nDEEP = WORD + '!'\n", encoding="utf-8"
        )
        (d / "main.py").write_text(
            "import spf\n"
            "from . import utils\n"
            "from .sub.deep import DEEP\n"
            f'@spf.on("ping_{mod_id}")\n'
            "def h(_e): spf.show_notification(utils.WORD + DEEP)\n",
            encoding="utf-8",
        )

    runtime_loop.bootstrap(str(scripts_dir))

    def ping(mod_id: str) -> tuple:
        ev = json.dumps(
            [
                {
                    "name": f"ping_{mod_id}",
                    "source": "t",
                    "timestamp_ms": 1,
                    "session_gen": 1,
                    "payload": {},
                }
            ]
        )
        runtime_loop.tick(ev, [], 20.0)
        return isolated_spf_runtime.mutations[-1]

    assert ping("mod_a") == ("show_notification", ("alphaalpha!",))
    assert ping("mod_b") == ("show_notification", ("betabeta!",))

    # Editing only the helper reloads the module with the new helper code.
    (scripts_dir / "mod_a" / "utils.py").write_text('WORD = "gamma"\n', encoding="utf-8")
    runtime_loop.tick("[]", ["mod_a/utils.py"], 21.0)
    assert ping("mod_a") == ("show_notification", ("gammagamma!",))
    assert ping("mod_b") == ("show_notification", ("betabeta!",))
    runtime_loop.shutdown()


def test_new_folder_that_mo2_does_not_show(tmp_path, isolated_spf_runtime) -> None:
    """Under MO2 `Data` is fixed at start; the real mod folder gets a new module later."""
    virtual, real = (
        tmp_path / "Data" / "PythonScripts",
        tmp_path / "mods" / "Mine" / "PythonScripts",
    )

    def write(root, mod_id: str, text: str) -> None:
        folder = root / mod_id
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "main.py").write_text(text, encoding="utf-8")
        (folder / "spf_module.json").write_text(
            json.dumps({"id": mod_id, "entry": "main.py"}), encoding="utf-8"
        )

    for root in (virtual, real):
        write(root, "old_mod", "X = 1\n")
    isolated_spf_runtime.resolve_real_path = lambda p: str(p).replace(str(virtual), str(real))
    manager = ModuleManager(virtual)
    assert manager.load_all() == 1 and manager.scan_real_folders() == []

    write(real, "new_mod", "X = 1\n")
    assert manager.scan_real_folders() == []  # may still be copied
    assert manager.scan_real_folders() == ["new_mod"]
    assert manager.scan_real_folders() == []
    write(real, "new_mod", "X = 22\n")
    assert manager.scan_real_folders() == []
    assert manager.scan_real_folders() == ["new_mod"]
    assert manager.modules["new_mod"].py_module.X == 22
