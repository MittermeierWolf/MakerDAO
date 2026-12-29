"""Base item definition table (``bitm_base.gda``) facts."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from dao_port.item_defs import ItemDefs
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

    greatsword = rows[5]
    assert greatsword.equippable_slots == 1  # main hand only -> two-handed
    assert greatsword.category == "Melee"

    shield = rows[6]
    assert shield.equippable_slots == 2  # offhand only
    assert shield.category == "Shield"

    shortbow = rows[19]
    assert shortbow.equippable_slots == 1
    assert shortbow.anim_tree == "Bow.anb"
    assert shortbow.anim_overlay == "BowOverlay.anb"

    staff = rows[16]
    assert staff.equippable_slots == 1
    assert staff.anim_tree == "Staff.anb"


def test_item_defs_missing_table_raises(tmp_path: Path) -> None:
    from dao_port.item_defs import ItemDefsError

    manager = ResourceManager(tmp_path, index={})
    with pytest.raises(ItemDefsError):
        _ = ItemDefs(manager).rows
