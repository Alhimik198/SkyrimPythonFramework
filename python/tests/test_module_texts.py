"""Translations that scripts bring along, and settings back to their defaults."""

from __future__ import annotations

import json
import os

import spf
from spf import runtime_loop
from spf._backend import get_backend, module_owner_context
from spf.types import EventContext


def _script(folder, code: str) -> None:
    folder.mkdir(parents=True)
    manifest = {"id": "greet", "name": "Greeting", "version": "1", "entry": "main.py"}
    (folder / "spf_module.json").write_text(json.dumps(manifest), encoding="utf-8")
    (folder / "main.py").write_text(code, encoding="utf-8")


def test_texts_follow_the_language_of_the_menu(tmp_path):
    folder = tmp_path / "scripts" / "greet"
    _script(folder, "x = 1\n")
    (folder / "lang").mkdir()
    path = folder / "lang" / "ru.json"
    path.write_text('{"Greeting": "Привет", "Empty": ""}', encoding="utf-8")
    runtime_loop.bootstrap(str(tmp_path / "scripts"), str(tmp_path))
    try:
        assert get_backend().module_texts == "{}"
        assert spf.tr("Greeting", "greet") == "Greeting"
        get_backend().menu_language = "ru"
        runtime_loop._publish_state_snapshot()
        assert json.loads(get_backend().module_texts) == {"greet": {"Greeting": "Привет"}}
        with module_owner_context("greet"):
            assert spf.tr("Greeting") == "Привет"
            assert spf.tr("Empty") == "Empty"
        assert spf.tr("Greeting", "other") == "Greeting"

        path.write_text("{broken", encoding="utf-8")
        os.utime(path, (1, 1))
        runtime_loop._publish_state_snapshot()
        assert spf.tr("Greeting", "greet") == "Greeting"
        get_backend().menu_language = "de"  # no such file: English
        runtime_loop._publish_state_snapshot()
        assert get_backend().module_texts == "{}"
    finally:
        runtime_loop.shutdown()


def test_back_to_defaults_as_if_by_hand():
    heard = []
    store = spf.get_global_storage("greet")
    store.set("times", 4)
    page = (
        spf.McmPage("page", title="Page", owner="greet")
        .bind_storage(store)
        .slider_int("times", "Times", 2, 1, 5, on_change=heard.append)
        .checkbox("on", "On", True, on_change=heard.append)
        .button("go", "Go", on_click=lambda _: heard.append("pressed"))
    )
    assert page.get_widget_value("times") == 4
    event = {"name": "_spf_page_reset", "source": "ui", "payload": {"surface_id": "page"}}
    assert runtime_loop._handle_control_event(EventContext.from_dict(event))
    assert page.get_widget_value("times") == 2
    assert store.get("times") == 2
    assert heard == [2]  # what was at its default already is left alone
