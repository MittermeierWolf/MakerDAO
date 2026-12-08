"""Actor slot classification and area template mapping."""

from __future__ import annotations

from types import SimpleNamespace

from dao_port.actor_binding import area_template_map, classify_actor
from dao_port.appearance import Appearance


def test_role_slots_need_no_asset() -> None:
    assert classify_actor("MASTER", "tools_null") == ("MASTER", None)
    assert classify_actor("PLAYER", "tools_null") == ("PLAYER", None)
    assert classify_actor("Primary Camera", "tools_null") == ("PRIMARY CAMERA", None)
    assert classify_actor("HENCHMAN 3", "tools_null") == ("HENCHMAN 3", None)


def test_prefixed_slot_names_an_object_tag() -> None:
    assert classify_actor("HENCH:gen00fl_dog", "tools_null") == ("HENCH", "gen00fl_dog")


def test_bare_object_tag_is_not_a_role() -> None:
    assert classify_actor("urn200cr_cultist_patrol_1", "urn200cr_cultist_patrol_1") == (
        None,
        "urn200cr_cultist_patrol_1",
    )
    assert classify_actor("gen00fl_dog", "gen00fl_dog") == (None, "gen00fl_dog")


def test_area_template_map_keeps_tags_with_templates() -> None:
    objects = SimpleNamespace(
        objects=[
            SimpleNamespace(tag="urn200cr_ambush", template_resref="urn000cr_cultist_reaver_5"),
            SimpleNamespace(tag="no_template", template_resref=None),
            SimpleNamespace(tag=None, template_resref="x"),
        ]
    )
    assert area_template_map(objects) == {"urn200cr_ambush": "urn000cr_cultist_reaver_5"}


def test_appearance_mesh_names_are_numbered() -> None:
    appearance = Appearance(type_id=35, name="Dog, Party Member", model="C_DOGa")
    assert appearance.mesh_names() == (
        "C_DOGa_0.mmh",
        "C_DOGa_1.mmh",
        "C_DOGa_2.mmh",
        "C_DOGa_3.mmh",
    )
