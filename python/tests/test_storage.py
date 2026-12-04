from __future__ import annotations

import spf


def test_save_and_global_storage_roundtrip(isolated_spf_runtime) -> None:
    save = spf.get_save_storage("my_mod")
    glob = spf.get_global_storage("my_mod")

    assert save.scope == "save:my_mod"
    assert glob.scope == "global:my_mod"

    assert save.get("missing", "fallback") == "fallback"

    payload = {"level": 12, "perks": ["Alchemy", "Smithing"], "active": True}
    assert save.set("profile", payload) is True
    assert save.get("profile") == payload
    assert glob.get("profile") is None

    assert glob.set("settings", {"ui": False, "scale": 1.25}) is True
    assert glob.save_global() is True
    assert save.keys() == ["profile"]
    assert glob.keys() == ["settings"]

    assert save.delete("profile") is True
    assert save.keys() == []


def test_corrupted_json_falls_back_cleanly(isolated_spf_runtime) -> None:
    isolated_spf_runtime.storage["save:bad"] = {"broken": "{not valid json"}
    store = spf.get_save_storage("bad")
    assert store.get("broken", {"default": 1}) == {"default": 1}


def test_storage_schema_migrations(isolated_spf_runtime) -> None:
    del isolated_spf_runtime
    store = spf.get_global_storage("mig_mod")
    store.set("legacy_name", "Dragonborn")

    steps_run: list[int] = []

    def v1(s: spf.ScopedStorage) -> None:
        steps_run.append(1)
        s.set("player_name", s.get("legacy_name", "Unknown"))
        s.delete("legacy_name")

    def v2(s: spf.ScopedStorage) -> None:
        steps_run.append(2)
        s.set("rank", 5)

    assert store.migrate(2, {1: v1, 2: v2}) == 2
    assert steps_run == [1, 2]
    assert store.get_schema_version() == 2
    assert store.get("player_name") == "Dragonborn"
    assert store.get("rank") == 5
    # Re-running migrate at same version must be a no-op
    assert store.migrate(2, {1: v1, 2: v2}) == 2
    assert steps_run == [1, 2]
