from spf.types import RefDetailsSnapshot


def test_a_load_door_tells_where_one_arrives() -> None:
    there = {"x": 1.0, "y": 2.0, "z": 3.0}
    door = RefDetailsSnapshot.from_dict({"leads_to_form_id": 5, "leads_to_pos": there})
    assert door.leads_to_pos is not None and door.leads_to_pos.z == 3.0
    plain = RefDetailsSnapshot.from_dict({"leads_to_form_id": 0, "leads_to_pos": there})
    assert plain.leads_to_pos is None
