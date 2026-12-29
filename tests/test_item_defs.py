"""Base item definition table (``bitm_base.gda``) facts."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from dao_port.item_defs import ItemDefs, WeaponParts
from dao_port.resource_manager import ResourceManager

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not available")
def test_base_item_rows_carry_slots_and_weapon_trees() -> None:
    rows = ItemDefs(ResourceManager(str(INSTALL), use_cache=False)).rows
    longsword = rows[2]
    assert longsword.name == "Weapon - Longsword"
    assert longsword.equippable_slots == 3  # main hand or offhand
    assert longsword.category == "Melee"
    assert longsword.anim_tree == ""
    assert longsword.main_sheathed == 5  # upper right back Prop10
    assert longsword.off_sheathed == 10  # upper left back Prop07
    assert longsword.main_drawn == 14  # right hand Prop01
    assert longsword.off_drawn == 15  # left hand Prop02

    greatsword = rows[5]
    assert greatsword.equippable_slots == 1  # main hand only -> two-handed
    assert greatsword.category == "Melee"
    assert greatsword.main_drawn == 14

    shield = rows[6]
    assert shield.equippable_slots == 2  # offhand only
    assert shield.category == "Shield"
    assert shield.off_sheathed == 8  # mid right back Prop11
    assert shield.off_drawn == 16  # left lower arm Prop03

    shortbow = rows[19]
    assert shortbow.equippable_slots == 1
    assert shortbow.anim_tree == "Bow.anb"
    assert shortbow.anim_overlay == "BowOverlay.anb"
    assert shortbow.main_sheathed == 3  # mid upper left back Prop17
    assert shortbow.main_drawn == 15  # left hand Prop02

    staff = rows[16]
    assert staff.equippable_slots == 1
    assert staff.anim_tree == "Staff.anb"
    assert staff.main_sheathed == 11  # lower left back Prop08
    assert staff.main_drawn == 14


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not available")
def test_weaponparts_gda_maps_attachment_rows_to_skeleton_nodes() -> None:
    parts = WeaponParts(ResourceManager(str(INSTALL), use_cache=False)).rows
    assert parts[4].label == "left hip"
    assert parts[4].node_name == "Prop05"
    assert parts[5].label == "upper right back"
    assert parts[5].node_name == "Prop10"
    assert parts[5].use_offset is True
    assert parts[7].label == "right hip"
    assert parts[7].node_name == "Prop12"
    assert parts[14].label == "right hand"
    assert parts[14].node_name == "Prop01"
    assert parts[15].label == "left hand"
    assert parts[15].node_name == "Prop02"
    assert parts[16].label == "left lower arm"
    assert parts[16].node_name == "Prop03"


def test_item_defs_missing_table_raises(tmp_path: Path) -> None:
    from dao_port.item_defs import ItemDefsError

    manager = ResourceManager(tmp_path, index={})
    with pytest.raises(ItemDefsError):
        _ = ItemDefs(manager).rows
