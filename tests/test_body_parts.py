"""Humanoid body-part assembly: naming rules and table selection."""

from __future__ import annotations

from dao_port.appearance import Appearance
from dao_port.body_parts import (
    GENDER_CODES,
    QUALITY_ORDER,
    Variation,
    _head_parts,
    decapitation_head,
    table_candidates,
)


class _StubResolution:
    def __init__(self, name: str | None) -> None:
        self.winner = None if name is None else type("W", (), {"name": name})()


class _StubManager:
    """Resolves only the meshes a living humanoid head is allowed to use."""

    def __init__(self, allowed: set[str]) -> None:
        self.allowed = allowed
        self.asked: list[str] = []

    def resolve(self, name: str) -> _StubResolution:
        self.asked.append(name)
        return _StubResolution(name if name in self.allowed else None)


def test_prebaked_creature_head_replaces_generic_parts() -> None:
    """``apr_base`` Head ``HED_DHLa`` names ``cn_hed_dhla_0.mmh`` for hurlocks."""

    manager = _StubManager({"cn_hed_dhla_0.mmh"})
    parts = _head_parts(
        Appearance(type_id=16, name="Hurlock", model="CN_BDY_HLKa", head="HED_DHLa"),
        "hm",
        manager,
    )
    assert len(parts) == 1
    assert parts[0].meshes == ("cn_hed_dhla_0.mmh",)
    assert parts[0].item == "head:prebaked"


def test_living_head_is_face_eyes_and_lashes_without_the_stump() -> None:
    """``*_hed_dcp_*`` is the decapitation prop; a living head must not use it."""

    manager = _StubManager({
        "ef_hed_dcpa_0.mmh",
        "ef_uhm_basa_0.mmh",
        "ef_uem_basa_0.mmh",
        "ef_ulm_basa_0.mmh",
    })
    parts = _head_parts(Appearance(type_id=2, name="Elf", model="", head="HED_DCPa"),
                        "ef", manager)
    meshes = [mesh for part in parts for mesh in part.meshes]
    assert meshes == ["ef_uhm_basa_0.mmh", "ef_uem_basa_0.mmh", "ef_ulm_basa_0.mmh"]
    assert not any("hed_dcp" in mesh for mesh in meshes)


def test_head_prefix_follows_race_and_gender() -> None:
    manager = _StubManager({"dm_uhm_basa_0.mmh", "qm_uhm_basa_0.mmh"})
    dwarf = _head_parts(Appearance(type_id=3, name="Dwarf", model="", head="HED_DCPa"),
                        "dm", manager)
    assert dwarf[0].meshes == ("dm_uhm_basa_0.mmh",)
    qunari = _head_parts(Appearance(type_id=13, name="Qunari", model="", head="HED_DCPa"),
                         "qm", manager)
    assert qunari[0].meshes == ("qm_uhm_basa_0.mmh",)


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


def test_body_prefix_uses_race_not_only_gender() -> None:
    """Elves and dwarves get their own clothing; the gender letter alone is not enough.

    Measured: the human coat ``hf_cth_comk`` tops at z 1.567, the elf one at 1.442 and
    the dwarf one at 1.311, while the elf head ends at 1.612. Using ``hf`` for an elf
    woman buried her chin in a human collar — the "no neck" defect.
    """

    from types import SimpleNamespace

    from dao_port.body_parts import body_prefix

    assert body_prefix(SimpleNamespace(name="elf"), "hf") == "ef"
    assert body_prefix(SimpleNamespace(name="dwarf"), "hm") == "dm"
    assert body_prefix(SimpleNamespace(name="human"), "hf") == "hf"
    assert body_prefix(SimpleNamespace(name="Qunari"), "hm") == "qm"
    assert body_prefix(SimpleNamespace(name=""), "hf") == "hf"
