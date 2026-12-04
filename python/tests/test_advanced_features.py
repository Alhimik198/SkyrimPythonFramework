from __future__ import annotations

import json

import spf
from spf.api import resolve_papyrus_future
from spf.behaviors import behavior_manager
from spf.events import bus
from spf.hot_reload import ModuleManager
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.types import EventContext
from spf.ui import ui_manager


def test_async_await_sleep_events_and_papyrus(isolated_spf_runtime) -> None:
    scheduler.tick(10.0, paused=False)
    log: list[object] = []

    @spf.async_task(owner="mod_async")
    async def workflow() -> str:
        val = await spf.call_papyrus_static("Utility", "RandomInt", 1, 10)
        log.append(("papyrus", val))
        await spf.sleep(1.0, pause_in_menus=True)
        log.append("slept")
        ev = await spf.wait_for_event("custom_signal", timeout=2.0)
        log.append(("event", ev.payload if ev else None))
        return "done"

    task = workflow()
    assert not task.done
    assert len(isolated_spf_runtime.papyrus_calls) == 1
    call_id = isolated_spf_runtime.papyrus_calls[0][4]
    resolve_papyrus_future({"call_id": call_id, "ok": True, "value": 9})

    # While paused in menu, pause_in_menus=True sleep must not advance.
    scheduler.tick(12.0, paused=True)
    scheduler.tick(12.5, paused=False)
    assert log == [("papyrus", 9)]

    scheduler.tick(13.5, paused=False)
    assert log == [("papyrus", 9), "slept"]

    bus.dispatch(
        EventContext.from_dict(
            {"name": "custom_signal", "source": "python", "payload": {"k": 42}}
        )
    )
    assert task.done and task.result == "done"
    assert log[-1] == ("event", {"k": 42})


def test_async_event_handler_and_cancellation(isolated_spf_runtime) -> None:
    del isolated_spf_runtime
    steps: list[str] = []

    @spf.on("hit_ping", owner="mod_owner_a")
    async def on_hit(ev: EventContext) -> None:
        steps.append(f"start:{ev.payload.get('v')}")
        await spf.sleep(5.0, pause_in_menus=False)
        steps.append("never_reached")

    bus.dispatch(EventContext.from_dict({"name": "hit_ping", "source": "py", "payload": {"v": 1}}))
    assert steps == ["start:1"]
    assert task_runner.count() == 1

    cancelled = task_runner.clear_owner("mod_owner_a")
    assert cancelled == 1
    assert task_runner.count() == 0
    scheduler.tick(100.0, paused=False)
    assert steps == ["start:1"]


def test_call_papyrus_chunked_bypasses_128_limit(isolated_spf_runtime) -> None:
    results_holder: list[list[object]] = []

    @spf.async_task(owner="chunk_test")
    async def send_big_list() -> None:
        items = list(range(300))
        res = await spf.call_papyrus_chunked(
            "BatchScript",
            "ProcessInts",
            items,
            element_type="Int",
        )
        results_holder.append(res)

    send_big_list()
    # Chunk 1 (0..127)
    assert len(isolated_spf_runtime.papyrus_calls) == 1
    c1 = isolated_spf_runtime.papyrus_calls[0]
    assert len(json.loads(c1[3])[0]["values"]) == 128
    resolve_papyrus_future({"call_id": c1[4], "ok": True, "value": 128})

    # Chunk 2 (128..255)
    assert len(isolated_spf_runtime.papyrus_calls) == 2
    c2 = isolated_spf_runtime.papyrus_calls[1]
    assert len(json.loads(c2[3])[0]["values"]) == 128
    resolve_papyrus_future({"call_id": c2[4], "ok": True, "value": 128})

    # Chunk 3 (256..299)
    assert len(isolated_spf_runtime.papyrus_calls) == 3
    c3 = isolated_spf_runtime.papyrus_calls[2]
    assert len(json.loads(c3[3])[0]["values"]) == 44
    resolve_papyrus_future({"call_id": c3[4], "ok": True, "value": 44})

    assert results_holder == [[128, 128, 44]]


def test_form_behavior_virtual_attachment_and_persistence(isolated_spf_runtime) -> None:
    scheduler.tick(0.0, paused=False)
    isolated_spf_runtime.forms[0x4444] = {
        "valid": True,
        "form_id": 0x4444,
        "local_form_id": 0x4444,
        "plugin_name": "Skyrim.esm",
        "stable_key": "Skyrim.esm|0x00004444",
        "form_type": 41,
        "editor_id": "BoundBlade",
        "name": "Bound Blade",
    }
    isolated_spf_runtime.forms_by_editor_id["BoundBlade"] = isolated_spf_runtime.forms[0x4444]
    isolated_spf_runtime.form_details[0x4444] = {
        **isolated_spf_runtime.forms[0x4444],
        "keywords": ["WeapTypeSword", "MagicRelic"],
    }

    events_seen: list[tuple[str, int]] = []

    @spf.bind_behavior(
        behavior_id="relic_blade",
        keywords=("MagicRelic",),
        tick_interval=1.0,
        owner="relic_mod",
    )
    class RelicBehavior(spf.FormBehavior):
        def on_attach(self) -> None:
            events_seen.append(("attach", self.form_id))

        def on_equip(self, actor_id: int, equipped: bool, event: EventContext) -> None:
            del event
            if equipped:
                cnt = int(self.state.get("equips", 0)) + 1
                self.state.set("equips", cnt)
                events_seen.append(("equip", actor_id))

        def on_tick(self) -> None:
            events_seen.append(("tick", self.form_id))

    # Only actor_equip was overridden (plus on_attach/on_tick), NOT actor_hit/actor_death.
    assert bus.active_event_names() == ["actor_equip"]

    bus.dispatch(
        EventContext.from_dict(
            {
                "name": "actor_equip",
                "source": "native",
                "payload": {"actor_id": 0x14, "base_id": 0x4444, "equipped": True},
            }
        )
    )
    assert events_seen == [("attach", 0x4444), ("equip", 0x14)]

    scheduler.tick(1.0, paused=False)
    scheduler.tick(2.1, paused=False)
    assert events_seen[-1] == ("tick", 0x4444)

    # Simulate hot reload / cache reset: persistent state remains intact for same stable_key.
    behavior_manager.clear_owner("relic_mod")
    assert behavior_manager.registration_count() == 0

    equips_after_reload: list[int] = []

    @spf.bind_behavior(
        behavior_id="relic_blade",
        editor_ids=("BoundBlade",),
        owner="relic_mod",
    )
    class RelicBehaviorV2(spf.FormBehavior):
        def on_equip(self, actor_id: int, equipped: bool, event: EventContext) -> None:
            del actor_id, event
            if equipped:
                equips_after_reload.append(int(self.state.get("equips", 0)) + 1)

    bus.dispatch(
        EventContext.from_dict(
            {
                "name": "actor_equip",
                "source": "native",
                "payload": {"actor_id": 0x14, "base_id": 0x4444, "equipped": True},
            }
        )
    )
    assert equips_after_reload == [2]


def test_ui_hud_mcm_storage_and_hot_reload_cleanup(tmp_path, isolated_spf_runtime) -> None:
    scripts = tmp_path / "ui_scripts"
    mod_dir = scripts / "ui_mod"
    mod_dir.mkdir(parents=True)
    (mod_dir / "spf_module.json").write_text(
        json.dumps({"id": "ui_mod", "name": "UI Mod", "version": "1.0.0"}),
        encoding="utf-8",
    )
    (mod_dir / "main.py").write_text(
        """
import spf

store = spf.get_save_storage()
hud = spf.HudPanel("demo_hud").text("Ready", widget_id="status")
mcm = (
    spf.McmPage("demo_mcm", title="Demo Settings")
    .bind_storage(store)
    .checkbox("enabled", "Enabled", False)
    .slider_int("count", "Count", 3, 1, 10)
    .combo("mode", "Mode", ["Fast", "Safe"], 0)
)
hud.update()
mcm.update()
""",
        encoding="utf-8",
    )

    mgr = ModuleManager(scripts)
    assert mgr.load_all() == 1
    assert len(ui_manager.list_surfaces()) == 2

    bus.dispatch(
        EventContext.from_dict(
            {
                "name": "ui_action",
                "source": "ui",
                "payload": {
                    "surface_id": "demo_mcm",
                    "widget_id": "count",
                    "kind": "slider_int",
                    "value": 8,
                },
            }
        )
    )
    bus.dispatch(
        EventContext.from_dict(
            {
                "name": "ui_action",
                "source": "ui",
                "payload": {
                    "surface_id": "demo_mcm",
                    "widget_id": "enabled",
                    "kind": "checkbox",
                    "value": True,
                },
            }
        )
    )

    # Reload module and verify previous surfaces were cleared and recreated cleanly.
    assert mgr.reload_module("ui_mod") is True
    assert len(ui_manager.list_surfaces()) == 2
    mcm_spec = isolated_spf_runtime.ui_surfaces["demo_mcm"]
    by_id = {w["id"]: w for w in mcm_spec["widgets"]}
    assert by_id["enabled"]["bool_val"] is True
    assert by_id["count"]["int_val"] == 8

    # Closing standalone window updates visible flag.
    win = spf.UiWindow("pop_win", title="Popup", owner="ui_mod").button("ok", "OK")
    assert win.update() is True
    assert win.visible is True
    bus.dispatch(
        EventContext.from_dict(
            {"name": "ui_window_closed", "source": "ui", "payload": {"surface_id": "pop_win"}}
        )
    )
    assert win.visible is False

    mgr.shutdown()
    assert ui_manager.list_surfaces() == []
