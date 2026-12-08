"""Humanoid body-part assembly: naming rules and table selection."""

from __future__ import annotations

from dao_port.appearance import Appearance
from dao_port.body_parts import (
    GENDER_CODES,
    QUALITY_ORDER,
    Variation,
    decapitation_head,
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


def test_appearance_head_is_the_decapitation_stump() -> None:
    head = decapitation_head(Appearance(type_id=15, name="Human", model="", head="HED_DCPa"))
    assert head is not None
    assert (head.slot, head.code, head.suffix) == ("hed", "dcp", "a")
    assert head.mesh_base("hf") == "hf_hed_dcpa"


def test_missing_head_model_is_not_invented() -> None:
    assert decapitation_head(Appearance(type_id=1, name="Blank Model", model="")) is None
    assert decapitation_head(Appearance(type_id=2, name="Short", model="", head="HED")) is None


def test_gender_codes() -> None:
    assert GENDER_CODES[1] == "hm"
    assert GENDER_CODES[2] == "hf"
