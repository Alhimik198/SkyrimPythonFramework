"""spf.show_subtitle: how long a line stays, and older cores."""

from __future__ import annotations

import spf


def test_time_to_read(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    assert spf.show_subtitle(0x501, "Hey!") and spf.show_subtitle(0x501, "a" * 70)
    assert spf.show_subtitle(0x501, "Hey!", 9.0) and not spf.show_subtitle(0x501, "")
    assert [args[2] for op, args in mock.mutations if op == "show_subtitle"] == [2.5, 6.0, 9.0]


def test_a_line_of_nobody(isolated_spf_runtime, monkeypatch) -> None:
    mock = isolated_spf_runtime
    assert spf.show_subtitle("Voice", "Who is there?", 4.0) and not spf.show_subtitle("Voice", "")
    assert ("show_subtitle_as", ("Voice", "Who is there?", 4.0)) in mock.mutations
    monkeypatch.setattr(type(mock), "show_subtitle_as", None)  # an older core
    assert spf.show_subtitle("Voice", "Hello")


def test_letters_of_a_panel(isolated_spf_runtime) -> None:
    assert spf.HudPanel("big", font_size=40).to_dict()["font_size"] == 40.0
    assert spf.HudPanel("usual").to_dict()["font_size"] == 0.0
