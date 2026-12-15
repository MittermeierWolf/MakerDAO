"""Unit tests for the placeable-collision helpers (no installation needed)."""

from __future__ import annotations

from dao_port.placeable_collision import placeable_mesh_name


def test_placeable_mesh_name_keeps_existing_variant_suffix() -> None:
    assert placeable_mesh_name("PLC_LrgWdDrR_01_0") == "plc_lrgwddrr_01_0.mmh"
    assert placeable_mesh_name("PLC_CabinetOrn01_0\x00 ") == "plc_cabinetorn01_0.mmh"


def test_placeable_mesh_name_adds_variant_only_when_missing() -> None:
    assert placeable_mesh_name("PLC_RowBoat") == "plc_rowboat_0.mmh"
    assert placeable_mesh_name("PLC_RowBoat01") == "plc_rowboat01.mmh"
    assert placeable_mesh_name("") == ""
