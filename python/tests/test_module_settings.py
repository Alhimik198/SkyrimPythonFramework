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


def test_legacy_russian_categories_are_migrated(tmp_path):
    import json

    from spf.module_settings import ModuleSettings

    path = tmp_path / "module_settings.json"
    path.write_text(
        json.dumps(
            {
                "categories": ["Геймплей", "Mine"],
                "modules": {"a": {"category": "Тесты и отладка"}, "b": {"category": "Геймплей"}},
            }
        ),
        encoding="utf-8",
    )
    st = ModuleSettings(path)
    assert st.categories == ["Gameplay", "Mine"]
    assert st.modules["b"]["category"] == "Gameplay"
    assert json.loads(path.read_text(encoding="utf-8"))["categories"][0] == "Gameplay"


def test_hotkey_remap_applies_to_on_hotkey(tmp_path):
    from spf import events, module_settings
    from spf._backend import get_backend
    from spf.module_settings import ModuleSettings, combo_key, parse_combo_key

    assert parse_combo_key(combo_key(0x76, True, False, True)) == (0x76, True, False, True)
    assert parse_combo_key("x:S") is None

    st = ModuleSettings(tmp_path / "module_settings.json")
    orig, new = combo_key(0x76, True, False, False), combo_key(0x77, False, True, False)
    st.set_hotkey("mod_hk", orig, new)
    old = module_settings.active_settings
    module_settings.active_settings = st
    try:
        events.on_hotkey("F7", shift=True, owner="mod_hk")(lambda ev: None)
        regs = events.module_hotkeys("mod_hk")
        assert regs and regs[0]["vk"] == 0x77 and regs[0]["ctrl"] and regs[0]["remapped"]
        assert regs[0]["orig"] == "118:S"
        assert (0x77, False, True, False, "mod_hk") in get_backend().registered_hotkey_owners
    finally:
        module_settings.active_settings = old
        events.forget_hotkeys("mod_hk")
        events.bus.clear_owner("mod_hk")
        get_backend().clear_hotkeys_for_owner("mod_hk")

    st.set_hotkey("mod_hk", "118:S", None)
    assert "hotkeys" not in st.modules["mod_hk"]


def test_legacy_manifest_category_maps_to_english(tmp_path):
    from spf.module_settings import ModuleSettings
    from spf.types import ModuleManifest

    st = ModuleSettings(tmp_path / "module_settings.json")
    man = ModuleManifest.from_dict({"id": "m", "category": "Геймплей"})
    st.apply(man)
    assert "Геймплей" not in st.categories
    assert st.category_of(man) == "Gameplay"


def _settings(tmp_path):
    from spf.module_settings import ModuleSettings

    return ModuleSettings(tmp_path / "module_settings.json")


def _suggesting(mod_id: str, category: str):
    from spf.types import ModuleManifest

    return ModuleManifest.from_dict({"id": mod_id, "category": category})


def test_a_renamed_category_stays_renamed(tmp_path):
    st, old = _settings(tmp_path), _suggesting("old", "Immersion")
    st.apply(old)
    assert st.rename_category("Immersion", "Живой мир")
    assert st.category_of(old) == "Живой мир"
    st, fresh = _settings(tmp_path), _suggesting("fresh", "Immersion")
    for man in (old, fresh):
        st.apply(man)
        assert st.category_of(man) == "Живой мир"
    assert "Immersion" not in st.categories

    st.rename_category("Живой мир", "Жизнь")  # one more name in between changes nothing
    assert st.category_of(old) == "Жизнь"
    st.rename_category("Жизнь", "Immersion")
    assert st.category_of(old) == "Immersion"
    st.rename_category("Immersion", "Жизнь")
    assert st.category_of(old) == "Жизнь"

    st.add_category("Immersion")  # a new one of the user takes nobody away
    assert st.category_of(old) == "Жизнь"
    st.remove_category("Immersion")
    assert _settings(tmp_path).category_of(old) == "Жизнь"


def test_a_removed_category_stays_removed_until_the_user_wants_it(tmp_path):
    st, man = _settings(tmp_path), _suggesting("m", "Immersion")
    st.apply(man)
    st.rename_category("Immersion", "Life")
    st.remove_category("Life")
    st = _settings(tmp_path)
    st.apply(man)
    assert st.category_of(man) == "" and "Immersion" not in st.categories
    st.add_category("Immersion")
    assert _settings(tmp_path).category_of(man) == "Immersion"


def test_a_russian_name_that_the_user_gave_is_kept(tmp_path):
    st, man = _settings(tmp_path), _suggesting("m", "Gameplay")
    st.rename_category("Gameplay", "Геймплей")
    st = _settings(tmp_path)
    st.apply(man)
    assert st.category_of(man) == "Геймплей" and "Gameplay" not in st.categories
