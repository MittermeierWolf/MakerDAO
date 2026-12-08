"""Cutscene-to-area inference from placed-object tags."""

from __future__ import annotations

from dao_port.cut_area import candidate_areas, infer_area, object_tags


def test_object_tags_strips_prefixes_and_case() -> None:
    assert object_tags(["HENCH:gen00fl_dog", "MASTER", "Camera 2", "urn200cr_x"]) == [
        "gen00fl_dog",
        "urn200cr_x",
    ]


def test_object_tags_rejects_free_form_names() -> None:
    assert object_tags(["final", "behind", "VFX 1", "14782"]) == []


def test_infer_area_ranks_by_shared_tags() -> None:
    index = {
        "urn200cr_patrol": frozenset({"urn220ar_mountain_top.are", "urn210ar_lair.are"}),
        "urn200cr_reaver": frozenset({"urn220ar_mountain_top.are"}),
    }
    match = infer_area(["urn200cr_patrol", "urn200cr_reaver"], index)
    assert match is not None
    assert match.area == "urn220ar_mountain_top.are"
    assert match.matches == 2


def test_infer_area_returns_none_without_evidence() -> None:
    assert infer_area(["final", "MASTER"], {}) is None
    assert infer_area(["urn999xx_absent"], {}) is None


def test_candidate_areas_keeps_ties_beyond_the_first() -> None:
    index = {
        "gen00fl_dog": frozenset({"x.are", "y.are"}),
    }
    assert set(candidate_areas(["gen00fl_dog"], index)) == {"x.are", "y.are"}
