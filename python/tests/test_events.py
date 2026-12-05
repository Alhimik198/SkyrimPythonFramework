from __future__ import annotations

import spf
from spf._backend import module_owner_context
from spf.events import bus
from spf.types import EventContext


def _ev(name: str = "actor_hit", payload: dict | None = None) -> EventContext:
    return EventContext(
        name=name,
        source="SKSE",
        timestamp_ms=1000,
        session_gen=1,
        payload=payload or {},
    )


def test_event_priority_and_fifo_ordering() -> None:
    calls: list[str] = []

    @spf.on("actor_hit", priority=1)
    def low_first(_e: EventContext) -> None:
        calls.append("low_first")

    @spf.on("actor_hit", priority=10)
    def high(_e: EventContext) -> None:
        calls.append("high")

    @spf.on("actor_hit", priority=1)
    def low_second(_e: EventContext) -> None:
        calls.append("low_second")

    executed = bus.dispatch(_ev("actor_hit"))
    assert executed == 3
    assert calls == ["high", "low_first", "low_second"]


def test_event_once_predicate_throttle_and_history() -> None:
    seen: list[int] = []

    @spf.on("equip", once=True)
    def once_handler(ev: EventContext) -> None:
        seen.append(int(ev.payload.get("step", 0)))

    def filtered_handler(ev: EventContext) -> None:
        seen.append(100 + int(ev.payload.get("step", 0)))

    sub_id = bus.subscribe(
        "equip",
        filtered_handler,
        predicate=lambda e: int(e.payload.get("step", 0)) >= 2,
        throttle_sec=5.0,
    )

    bus.dispatch(_ev("equip", {"step": 1}), now=10.0)
    bus.dispatch(_ev("equip", {"step": 2}), now=11.0)
    bus.dispatch(_ev("equip", {"step": 3}), now=12.0)  # throttled
    bus.dispatch(_ev("equip", {"step": 4}), now=17.0)  # throttle expired
    assert seen == [1, 102, 104]

    stats = bus.handler_stats()
    assert len(stats) == 1 and stats[0]["calls"] == 2
    assert len(bus.recent_events(10)) == 4

    assert spf.off(sub_id) == 1
    assert bus.subscriber_count("equip") == 0


def test_event_owner_cleanup_and_exception_isolation(isolated_spf_runtime) -> None:
    calls: list[str] = []

    with module_owner_context("mod_a"):

        @spf.on("actor_death")
        def broken(_e: EventContext) -> None:
            raise RuntimeError("boom in mod_a")

    with module_owner_context("mod_b"):

        @spf.on("actor_death")
        def healthy(_e: EventContext) -> None:
            calls.append("healthy_ok")

    bus.dispatch(_ev("actor_death"))
    assert calls == ["healthy_ok"]
    assert any(d["category"] == "PythonError" for d in isolated_spf_runtime.diagnostics)

    removed = bus.clear_owner("mod_a")
    assert removed == 1
    assert bus.subscriber_count("actor_death") == 1


def test_on_hotkey_decorator(isolated_spf_runtime) -> None:
    hits: list[str] = []

    @spf.on_hotkey("F6", shift=True, throttle_sec=0.0)
    def on_shift_f6(ev: EventContext) -> None:
        hits.append(str(ev.payload.get("key", "")))

    assert (0x75, True, False, False) in isolated_spf_runtime.registered_hotkeys

    # Plain F6 without Shift must be ignored
    bus.dispatch(
        _ev("key_down", {"vk": 0x75, "key": "F6", "shift": False, "ctrl": False, "alt": False})
    )
    assert hits == []

    # Shift+F6 matches
    bus.dispatch(
        _ev("key_down", {"vk": 0x75, "key": "F6", "shift": True, "ctrl": False, "alt": False})
    )
    assert hits == ["F6"]


def test_on_mod_event_decorator_and_subscription_sync(isolated_spf_runtime) -> None:
    received: list[tuple[str, float, int]] = []

    @spf.on_mod_event("MyCustomModEvent")
    def on_custom(ev: EventContext) -> None:
        received.append(
            (
                str(ev.payload.get("str_arg", "")),
                float(ev.payload.get("num_arg", 0.0)),
                int(ev.payload.get("sender_form_id", 0)),
            )
        )

    assert "mod_event" in isolated_spf_runtime.subscribed_events

    bus.dispatch(
        _ev(
            "mod_event",
            {"event_name": "OtherEvent", "str_arg": "ignore", "num_arg": 1.0, "sender_form_id": 0},
        )
    )
    assert received == []

    bus.dispatch(
        _ev(
            "mod_event",
            {
                "event_name": "mycustommodevent",
                "str_arg": "hello",
                "num_arg": 2.5,
                "sender_form_id": 0x14,
            },
        )
    )
    assert received == [("hello", 2.5, 0x14)]


def test_list_registered_hotkeys_with_owner(isolated_spf_runtime) -> None:
    with module_owner_context("test_mod"):

        @spf.on_hotkey("F9", shift=True)
        def _hk(_ev: EventContext) -> None:
            pass

    bindings = spf.list_registered_hotkeys()
    assert len(bindings) == 1
    assert bindings[0].combo == "Shift+F9"
    assert bindings[0].owner == "test_mod"
    assert bindings[0].vk == 0x78 and bindings[0].shift is True
