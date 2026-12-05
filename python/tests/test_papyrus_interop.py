# ruff: noqa: E501
"""Tests for spf.papyrus: .psc parsing, default filling, proxies, VM introspection, codegen."""

from __future__ import annotations

import importlib.util
import json
import sys

import pytest

from spf import api, papyrus
from spf._backend import InMemoryBackend, reset_backend, set_backend

PSC = r"""
Scriptname PO3_SKSEFunctions Hidden
{ doc comment with Function Fake(int a) native global }
;Function Commented(int x) global native
Float Function GetActorValueModifier(Actor akActor, Int aiModifier, String asActorValue) global native
Function SetLinkedRef(ObjectReference akRef, ObjectReference akTarget, Keyword akKeyword = None) global native
Form[] Function GetAllForms(Int aiFormType, Keyword[] akKeywords = None) global native
String Function Join(String[] asParts, String asSep = ", ", Bool abTrim = true, Float afX = 1.5) global native
Int Function Member(Int a) native
Bool Property Ready Auto
"""


@pytest.fixture()
def backend(tmp_path):
    src = tmp_path / "Data" / "Scripts" / "Source"
    src.mkdir(parents=True)
    (src / "PO3_SKSEFunctions.psc").write_text(PSC, encoding="utf-8")
    be = InMemoryBackend()
    be.paths["data_root"] = str(tmp_path / "Data")
    set_backend(be)
    papyrus.clear_caches()
    yield be
    papyrus.clear_caches()
    api.clear_pending_papyrus_futures()
    reset_backend()


def test_parse_psc_signatures_and_defaults():
    scr = papyrus.parse_psc(PSC)
    assert scr.name == "PO3_SKSEFunctions"
    assert "fake" not in scr.functions and "commented" not in scr.functions
    gav = scr.get("GetActorValueModifier")
    assert gav and gav.is_global and gav.is_native and gav.return_type == "Float"
    assert [p.type for p in gav.params] == ["Actor", "Int", "String"]
    join = scr.get("join")
    assert join is not None
    assert [(p.name, p.default) for p in join.params[1:]] == [
        ("asSep", ", "),
        ("abTrim", True),
        ("afX", 1.5),
    ]
    assert scr.get("Member") and not scr.get("Member").is_global
    assert scr.properties == {"Ready": "Bool"}


def test_fill_defaults_and_errors():
    fn = papyrus.parse_psc(PSC).get("SetLinkedRef")
    assert fn.fill_defaults([1, 2]) == [1, 2, None]
    assert fn.fill_defaults([1], {"aktarget": 5}) == [1, 5, None]
    with pytest.raises(TypeError):
        fn.fill_defaults([])
    with pytest.raises(TypeError):
        fn.fill_defaults([1, 2, 3, 4])


def test_script_proxy_fills_defaults_from_source(backend):
    fut = papyrus.script("PO3_SKSEFunctions").Join(["a", "b"])
    kind, script, func, args_json, call_id = backend.papyrus_calls[-1]
    assert (kind, script, func) == ("static", "PO3_SKSEFunctions", "Join")
    assert json.loads(args_json) == [["a", "b"], ", ", True, 1.5]
    assert call_id == fut.call_id and not fut.done


def test_proxy_without_source_passes_through(backend):
    papyrus.script("Unknown").Foo(1, 2.0)
    assert json.loads(backend.papyrus_calls[-1][3]) == [1, 2.0]
    with pytest.raises(TypeError):
        papyrus.script("Unknown").Foo(x=1)


def test_object_proxy_calls_method(backend):
    papyrus.bind(0x14, "Actor").SetActorValue("Health", 100.0)
    assert backend.papyrus_calls[-1][:4] == ("method", 0x14, "Actor", "SetActorValue")


def test_describe_and_extensions_from_vm(backend):
    backend.papyrus_scripts["StorageUtil"] = {
        "name": "StorageUtil",
        "parent": None,
        "global_functions": [
            {
                "name": "SetIntValue",
                "return_type": "Int",
                "is_native": True,
                "params": [
                    {"name": "obj", "type": "Form"},
                    {"name": "key", "type": "String"},
                    {"name": "value", "type": "Int"},
                ],
            }
        ],
        "member_functions": [],
        "properties": [],
    }
    scr = papyrus.describe("storageutil")
    assert scr is not None and scr.get("setintvalue").params[2].type == "Int"
    assert papyrus.available_extensions() == {"PapyrusUtil": ["StorageUtil"]}
    assert papyrus.list_scripts() == ["StorageUtil"]


def test_generate_bindings_module_is_importable(backend, tmp_path):
    out = tmp_path / "gen"
    written = papyrus.generate_bindings(["PO3_SKSEFunctions"], out)
    path = written["PO3_SKSEFunctions"]
    spec = importlib.util.spec_from_file_location("po3_gen", path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["po3_gen"] = mod
    spec.loader.exec_module(mod)
    assert not hasattr(mod, "Member")  # member functions skipped by default
    mod.SetLinkedRef(1, 2)
    assert json.loads(backend.papyrus_calls[-1][3]) == [1, 2, None]


def test_papyrus_future_timeout_and_cancel(backend, monkeypatch):
    fut = api.call_papyrus_static("Debug", "Notification", "hi")
    seen = []
    fut.add_done_callback(lambda f: seen.append(f.error))
    assert api.expire_papyrus_futures(now=0.0) == 0
    assert api.expire_papyrus_futures(now=10**9) == 1
    assert fut.done and not fut.ok and "timed out" in seen[0]
    fut2 = api.call_papyrus_static("Debug", "Notification", "x")
    api.clear_pending_papyrus_futures("cancelled")
    assert fut2.done and fut2.error == "cancelled" and api.pending_papyrus_count() == 0


def test_repl_persistent_namespace_and_print(backend):
    from spf import runtime_loop

    runtime_loop._repl_ns.clear()
    runtime_loop._run_repl("x = 41")
    runtime_loop._run_repl("print(x + 1)")
    runtime_loop._run_repl("1/0")
    msgs = [d["message"] for d in backend.diagnostics]
    assert runtime_loop._repl_ns["x"] == 41
    assert any("42" in m for m in msgs)
    assert any("ZeroDivisionError" in m for m in msgs)


def test_on_event_syncs_native_filter_and_dispatches(backend):
    from spf.events import EventContext, bus

    synced = []
    backend.set_subscribed_events = lambda names: synced.append(list(names))
    got = []

    @papyrus.on_event("OnActorKilled", form_id=0x14)
    def handler(ev):
        got.append(ev.payload["args"])

    assert "papyrus:onactorkilled" in synced[-1]
    payload = {
        "event": "OnActorKilled",
        "form_id": 0x14,
        "args": [{"form_id": 1}, {"form_id": 0x14}],
    }
    bus.dispatch(
        EventContext.from_dict(
            {"name": "papyrus:onactorkilled", "source": "papyrus_vm", "payload": payload}
        )
    )
    bus.dispatch(
        EventContext.from_dict(
            {
                "name": "papyrus:onactorkilled",
                "source": "papyrus_vm",
                "payload": {**payload, "form_id": 7},
            }
        )
    )
    assert got == [[{"form_id": 1}, {"form_id": 0x14}]]


def test_papyrus_wildcard_listener_receives_events():
    from spf.events import EventBus
    from spf.types import EventContext

    bus = EventBus()
    seen = []
    bus.subscribe("papyrus:*", lambda ev: seen.append(ev.name))
    bus.dispatch(EventContext("papyrus:onhit", "papyrus_vm", 0, 0, {}))
    assert seen == ["papyrus:onhit"]


def test_parse_psc_keeps_strings_with_semicolons_and_cyrillic():
    from spf import papyrus

    src = 'Scriptname X Hidden\nFunction F(String a = "a;b{c}", String b = "Привет") Global Native ; c\n'
    sigs = papyrus.parse_psc(src)
    text = repr(sigs)
    assert "a;b{c}" in text and "Привет" in text
