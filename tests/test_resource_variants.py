"""Variant fallbacks (gender, LOD) for resource lookups."""

from __future__ import annotations

import pytest

from dao_port.resource_manager import variant_candidates


def test_generic_name_alone_without_a_variant_request() -> None:
    assert variant_candidates("x.msh") == ("x.msh",)


def test_gender_suffix_from_initial() -> None:
    assert variant_candidates("hm_head.msh", gender="female") == (
        "hm_head_f.msh",
        "hm_head.msh",
    )
    assert variant_candidates("hm_head.msh", gender="m")[0] == "hm_head_m.msh"


def test_low_lod_tries_both_spellings() -> None:
    ordered = variant_candidates("tree.msh", lod="low")
    assert ordered == ("tree_ll.msh", "tree_lowlod.msh", "tree.msh")


def test_gender_and_lod_combine() -> None:
    ordered = variant_candidates("tree.msh", gender="m", lod="low")
    assert ordered == (
        "tree_ll_m.msh",
        "tree_ll.msh",
        "tree_lowlod_m.msh",
        "tree_lowlod.msh",
        "tree_m.msh",
        "tree.msh",
    )


def test_no_extension_is_returned_unchanged() -> None:
    assert variant_candidates("packages/core/data", gender="f", lod="low") == (
        "packages/core/data",
    )


def test_high_lod_adds_no_suffix() -> None:
    assert variant_candidates("tree.msh", lod="high") == ("tree.msh",)
    assert variant_candidates("nothing", gender=None, lod=None) == ("nothing",)


@pytest.mark.parametrize("lod", ["low", "LOW", "lowest"])
def test_lod_keyword_is_prefix_matched(lod: str) -> None:
    assert variant_candidates("a.msh", lod=lod)[0] == "a_ll.msh"
