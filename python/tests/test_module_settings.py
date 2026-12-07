from __future__ import annotations

import json

from spf import runtime_loop
from spf.events import bus


def _make(scripts, mod_id: str, *, enabled: bool, category: str = "") -> None:
    d = scripts / mod_id
    d.mkdir(parents=True)
    manifest = {"id": mod_id, "entry": "main.py", "enabled": enabled}
    if category:
        manifest["category"] = category
    (d / "spf_module.json").write_text(json.dumps(manifest), encoding="utf-8")
    (d / "main.py").write_text(
        f'import spf\n@spf.on("ping_{mod_id}")\ndef h(_e): pass\n', encoding="utf-8"
    )


def _event(name: str, payload: dict) -> str:
    return json.dumps(
        [{"name": name, "source": "ui", "timestamp_ms": 1, "session_gen": 1, "payload": payload}]
    )


def test_toggle_and_categories_persist(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "scripts"
    _make(scripts, "alpha", enabled=False, category="Тесты")
    _make(scripts, "beta", enabled=True)

    runtime_loop.bootstrap(str(scripts))
    mgr = runtime_loop.get_module_manager()
    assert mgr is not None
    assert bus.subscriber_count("ping_alpha") == 0
    assert bus.subscriber_count("ping_beta") == 1
    assert "Тесты" in mgr.settings.categories  # manifest category registered

    # Enable alpha, disable beta from the Control Center.
    runtime_loop.tick(_event("_spf_module_enable", {"module_id": "alpha", "enable": True}), [], 1.0)
    runtime_loop.tick(_event("_spf_module_enable", {"module_id": "beta", "enable": False}), [], 2.0)
    assert bus.subscriber_count("ping_alpha") == 1
    assert bus.subscriber_count("ping_beta") == 0

    runtime_loop.tick(_event("_spf_category", {"action": "add", "name": "Мои"}), [], 3.0)
    runtime_loop.tick(
        _event("_spf_module_category", {"module_id": "beta", "category": "Мои"}), [], 4.0
    )
    states = {s["id"]: s for s in mgr.summarize_states()}
    assert states["alpha"]["category"] == "Тесты" and states["alpha"]["active"] is True
    assert states["beta"]["category"] == "Мои" and states["beta"]["active"] is False

    runtime_loop.tick(
        _event("_spf_category", {"action": "rename", "name": "Мои", "new_name": "Свои"}), [], 5.0
    )
    assert {s["id"]: s for s in mgr.summarize_states()}["beta"]["category"] == "Свои"
    runtime_loop.shutdown()

    # A fresh start keeps the user's choices (manifest says the opposite).
    saved = json.loads((tmp_path / "module_settings.json").read_text(encoding="utf-8"))
    assert saved["modules"]["alpha"]["enabled"] is True
    runtime_loop.bootstrap(str(scripts))
    assert bus.subscriber_count("ping_alpha") == 1
    assert bus.subscriber_count("ping_beta") == 0
    runtime_loop.shutdown()
