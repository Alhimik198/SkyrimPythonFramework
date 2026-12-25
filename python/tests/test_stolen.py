"""Things of others: seen in the bag and given back."""

from __future__ import annotations

import spf

HOLDA, INN = 0x1A66D, 0x9E1B4


def _thing(form: int, owner: int, worn: bool = False) -> dict:
    return dict(form_id=form, name=f"T{form}", count=1, worn=worn, value=5, owner_form_id=owner)


def test_only_things_of_the_owner_go(isolated_spf_runtime) -> None:
    mock = isolated_spf_runtime
    mock.stolen_items[spf.PLAYER_FORM_ID] = [
        _thing(1, HOLDA, worn=True),
        _thing(2, INN),
        _thing(3, HOLDA),
    ]
    went = spf.give_back_stolen(HOLDA, 0x501)
    assert went is not None and [(i.form_id, i.worn) for i in went] == [(1, True), (3, False)]
    left = spf.get_stolen_items()
    assert left is not None and [i.owner_form_id for i in left] == [INN]
