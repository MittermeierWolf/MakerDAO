"""Unit tests for the actor-collision helpers (no installation needed)."""

from __future__ import annotations

from dao_port.actor_collision import mesh_base


def test_mesh_base_strips_extension_and_variant_digit() -> None:
    assert mesh_base("hf_arm_lgtd_0.mmh") == "hf_arm_lgtd"
    assert mesh_base("hf_arm_lgtd_2.mmh") == "hf_arm_lgtd"
    assert mesh_base("hm_cth_coma_0.mmh") == "hm_cth_coma"
    assert mesh_base("plain.mmh") == "plain"
    assert mesh_base("c_berkbeara_0") == "c_berkbeara"
