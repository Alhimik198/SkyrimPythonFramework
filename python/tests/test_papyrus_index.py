"""The index of native Papyrus functions: reading sources, choosing mods, searching."""

from __future__ import annotations

from pathlib import Path

import pytest
from tools import gen_papyrus_index as idx

SOURCE = """Scriptname Lantern extends Form Hidden

;-----------
;LIGHTS
;-----------

; Lights the lantern
; and keeps it burning.
Bool Function Kindle(ObjectReference akRef, float afHours = 2.0, string asOil = "whale; best") \\
    global native

;/ Tells how much oil is left.
   Zero when it is dry.
/;
int Function GetOil(ObjectReference akRef) global native
int Function GetMaxOil(ObjectReference akRef) global native ; never changes

Function Dim()  native
{Makes the light
weaker}

Function Snuff() native

; Function Ghost() global native
Function Helper() global
    Snuff() ; not a declaration
EndFunction
"""


def entries() -> dict[str, idx.Entry]:
    return {e.name: e for e in idx.index_source(SOURCE, "Lantern Mod")}


def test_only_natives_with_their_signature_and_call() -> None:
    found = entries()
    assert list(found) == ["Kindle", "GetOil", "GetMaxOil", "Dim", "Snuff"]
    kindle = found["Kindle"]
    assert kindle.signature == (
        'Bool Kindle(ObjectReference akRef, float afHours = 2.0, string asOil = "whale; best")'
    )
    assert kindle.is_global and kindle.call == 'spf.papyrus.script("Lantern").Kindle'
    assert not found["Dim"].is_global
    assert found["Dim"].call == 'spf.papyrus.bind(form, "Lantern").Dim'


def test_comments_go_to_their_function() -> None:
    comments = {name: e.comment for name, e in entries().items()}
    assert comments == {
        "Kindle": "Lights the lantern and keeps it burning.",
        "GetOil": "Tells how much oil is left. Zero when it is dry.",
        "GetMaxOil": "never changes",
        "Dim": "Makes the light weaker",
        "Snuff": "",
    }


def test_one_comment_above_a_row_of_functions() -> None:
    row = "; Sets it\nFunction A() native\nFunction B() native\n\nFunction C() native\n"
    assert idx.comments_of(row) == {"a": "Sets it", "b": "Sets it", "c": ""}


def test_find_words_in_names_first_then_in_comments() -> None:
    assert [e.name for e in idx.find(entries().values(), "OIL")] == ["GetOil", "GetMaxOil"]
    assert [e.name for e in idx.find(entries().values(), "light")] == ["Dim", "Kindle"]
    assert [e.name for e in idx.find(entries().values(), "light weaker")] == ["Dim"]
    assert idx.find(entries().values(), "oil", script="Other") == []


CLOSE = """Scriptname Folk
Actor[] Function FindNearbyActors(float afRadius) global native
Function PutAwayWeapon(Actor akActor) global native
Function SetExpressionModifier(int aiPart, float afForce) global native
Function SetDoorOpen(ObjectReference akDoor) global native
"""


@pytest.mark.parametrize(
    ("query", "best"),
    [
        ("closest npc", "FindNearbyActors"),
        ("найти ближайшего персонажа", "FindNearbyActors"),
        ("смена выражения лица", "SetExpressionModifier"),
        ("открыть дверь", "SetDoorOpen"),
        ("weapons", "PutAwayWeapon"),
    ],
)
def test_close_by_meaning(query: str, best: str) -> None:
    folk = idx.index_source(CLOSE, "Folk Mod")
    assert idx.close(folk, query)[0].name == best


def test_close_finds_nothing_for_strange_words() -> None:
    folk = idx.index_source(CLOSE, "Folk Mod")
    assert idx.close(folk, "qwerty") == []
    assert idx.close(folk, "open door", script="Other") == []


@pytest.fixture
def mo2(tmp_path: Path) -> Path:
    (tmp_path / "profiles" / "Default").mkdir(parents=True)
    (tmp_path / "profiles" / "Default" / "modlist.txt").write_text(
        "# by MO2\n+Winner\n+Tools_separator\n+Loser\n-Off\n+Gone\n", encoding="utf-8"
    )

    def put(where: str, name: str, body: str) -> None:
        folder = tmp_path / "mods" / where
        folder.mkdir(parents=True, exist_ok=True)
        (folder / name).write_text(f"Scriptname {Path(name).stem}\n{body}", encoding="utf-8")

    put("Winner/Source/Scripts", "Shared.psc", "Function New() global native\n")
    put("Loser/scripts/source", "shared.psc", "Function Old() global native\n")
    put("Loser/scripts/source", "Own.psc", "Function Mine() global native\n")
    put("Loser/scripts/source", "Lib_DomainExample.psc", "Function Sample() global native\n")
    put("Off/scripts/source", "Hidden.psc", "Function No() global native\n")
    return tmp_path


def test_enabled_mods_only_and_the_higher_one_wins(mo2: Path) -> None:
    assert idx.enabled_mods(mo2) == ["Winner", "Loser", "Gone"]
    assert {(e.mod, e.script, e.name) for e in idx.build_index(mo2)} == {
        ("Winner", "Shared", "New"),
        ("Loser", "Own", "Mine"),
    }


def test_command_line_builds_then_searches(
    mo2: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    index = str(tmp_path / "index.json")
    with pytest.raises(SystemExit):
        idx.main(["--index", index, "--find", "mine"])
    assert idx.main(["--index", index, "--mo2", str(mo2)]) == 0
    capsys.readouterr()
    assert idx.main(["--index", index, "--find", "mine"]) == 0
    assert 'spf.papyrus.script("Own").Mine' in capsys.readouterr().out
    idx.main(["--index", index, "--find", "nowhere"])
    assert "nothing found" in capsys.readouterr().out
