"""Humanoid body-part assembly: naming rules and table selection."""

from __future__ import annotations

from dao_port.body_parts import (
    GENDER_CODES,
    QUALITY_ORDER,
    Variation,
    table_candidates,
)


def test_mesh_names_use_hm_hf_prefix() -> None:
    robe = Variation(variation_id=14, label="Robe, Chantry", slot="rob",
                     code="cha", suffix="a")
    assert robe.mesh_base("hf") == "hf_rob_chaa"
    assert robe.mesh_names("hf") == (
        "hf_rob_chaa_0.mmh",
        "hf_rob_chaa_2.mmh",
        "hf_rob_chaa_3.mmh",
    )
    boots = Variation(variation_id=9, label="Light Boots A", slot="boo",
                      code="lgt", suffix="a")
    assert boots.mesh_base("hm") == "hm_boo_lgta"


def test_clothing_items_map_to_the_clothing_table() -> None:
    assert table_candidates("gen_im_cth_cha_a00") == ("clothing_variation.gda",)


def test_armour_items_try_their_quality_first() -> None:
    ordered = table_candidates("gen_im_arm_bot_lgt_ltr")
    assert ordered[0] == "boots_light_variation.gda"
    assert "boots_massive_variation.gda" in ordered
    assert ordered[-1] == f"boots_{QUALITY_ORDER[-1]}_variation.gda"


def test_unknown_families_have_no_table() -> None:
    assert table_candidates("gen_im_wep_mel_dag_enc") == ()
    assert table_candidates("atoo_short") == ()


def test_gender_codes() -> None:
    assert GENDER_CODES[1] == "hm"
    assert GENDER_CODES[2] == "hf"
