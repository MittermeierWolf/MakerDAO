"""Base item definitions (``bitm_base.gda``) for equipment resolution.

Each ``.uti`` template carries a ``BaseItem`` integer referencing a row of this
GFF4 table.  The row supplies the equippable slot bitmask (``10011``, written
as ``1 << INVENTORY_SLOT_*``), the per-weapon animation tree (``10026``,
e.g. ``Bow.anb`` / ``Staff.anb``), its overlay tree (``10027``) and the combat
category (``10034``, ``Melee`` / ``Ranged`` / ``Shield`` / ``Armor``).

Fact source: retail ``bitm_base.gda`` rows for base items 2 (longsword,
slots 3, category Melee), 5 (greatsword, slots 1), 6 (kite shield, slots 2),
19 (shortbow, slots 1, tree ``Bow.anb``) and 16 (staff, slots 1, tree
``Staff.anb``).
"""

from __future__ import annotations

import logging
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .gff4 import GFF4Error, Struct, read_gff4_bytes

if TYPE_CHECKING:  # pragma: no cover - typing only
    from .resource_manager import ResourceManager

logger = logging.getLogger(__name__)

TABLE_NAME = "bitm_base.gda"
ROW_LIST_FIELD = 10003
ROW_ID_FIELD = 10005
ROW_NAME_FIELD = 10006
ROW_EQUIPPABLE_SLOTS_FIELD = 10011
ROW_MAIN_SHEATHED_FIELD = 10012
ROW_OFF_SHEATHED_FIELD = 10013
ROW_MAIN_DRAWN_FIELD = 10014
ROW_OFF_DRAWN_FIELD = 10015
ROW_ATTACH_OFFSET_FIELD = 10017
ROW_ANIM_TREE_FIELD = 10026
ROW_ANIM_OVERLAY_FIELD = 10027
ROW_CATEGORY_FIELD = 10034

WEAPON_PARTS_TABLE = "weaponparts.gda"
WEAPON_PART_NODE_HASH = 0x90028895
WEAPON_PART_OFFSET_FLAG_HASH = 0x15A045B8


class ItemDefsError(ValueError):
    """Raised when ``bitm_base.gda`` cannot be interpreted."""


@dataclass(frozen=True)
class ItemDefRow:
    base_item: int
    name: str
    equippable_slots: int = 0
    anim_tree: str = ""
    anim_overlay: str = ""
    category: str = ""
    # Weapon attachment rows in ``weaponparts.gda`` (main/off hand, sheathed
    # and drawn) and the attach-offset float from ``bitm_base.gda`` 10017.
    main_sheathed: int = 0
    off_sheathed: int = 0
    main_drawn: int = 0
    off_drawn: int = 0
    attach_offset: float = 0.0


@dataclass(frozen=True)
class WeaponPartRow:
    part_id: int
    label: str = ""
    node_name: str = ""
    use_offset: bool = False


def _value(row: Struct, field_id: int) -> object:
    field = row.get(field_id)
    return getattr(field, "value", field)


def _clean(text: str) -> str:
    return text.rstrip("\x00").strip()


def read_item_defs_bytes(data: bytes) -> dict[int, ItemDefRow]:
    try:
        document = read_gff4_bytes(data)
    except GFF4Error as error:
        raise ItemDefsError(str(error)) from error
    rows = document.top_level.get(ROW_LIST_FIELD)
    if rows is None or not isinstance(rows.value, list):
        raise ItemDefsError("bitm_base.gda has no row list")
    table: dict[int, ItemDefRow] = {}
    for row in rows.value:
        base_item = _value(row, ROW_ID_FIELD)
        if not isinstance(base_item, int):
            continue
        slots = _value(row, ROW_EQUIPPABLE_SLOTS_FIELD)
        offset = _value(row, ROW_ATTACH_OFFSET_FIELD)
        table[base_item] = ItemDefRow(
            base_item=base_item,
            name=_clean(str(_value(row, ROW_NAME_FIELD) or "")),
            equippable_slots=slots if isinstance(slots, int) else 0,
            anim_tree=_clean(str(_value(row, ROW_ANIM_TREE_FIELD) or "")),
            anim_overlay=_clean(str(_value(row, ROW_ANIM_OVERLAY_FIELD) or "")),
            category=_clean(str(_value(row, ROW_CATEGORY_FIELD) or "")),
            main_sheathed=int(_value(row, ROW_MAIN_SHEATHED_FIELD) or 0),
            off_sheathed=int(_value(row, ROW_OFF_SHEATHED_FIELD) or 0),
            main_drawn=int(_value(row, ROW_MAIN_DRAWN_FIELD) or 0),
            off_drawn=int(_value(row, ROW_OFF_DRAWN_FIELD) or 0),
            attach_offset=float(offset) if isinstance(offset, float) else 0.0,
        )
    return table


def _gda_cell_by_hash(row: Struct, columns: list[int], column_hash: int) -> object:
    for index, column in enumerate(columns):
        if column == column_hash:
            return _value(row, 10005 + index)
    return None


def read_weapon_parts_bytes(data: bytes) -> dict[int, WeaponPartRow]:
    """Parse ``weaponparts.gda`` (attachment row id -> node name / offset flag)."""
    try:
        document = read_gff4_bytes(data)
    except GFF4Error as error:
        raise ItemDefsError(str(error)) from error
    columns_field = document.top_level.get(10002)
    rows = document.top_level.get(10003)
    if columns_field is None or not isinstance(columns_field.value, list):
        raise ItemDefsError("weaponparts.gda has no column header")
    if rows is None or not isinstance(rows.value, list):
        raise ItemDefsError("weaponparts.gda has no row list")
    columns = [getattr(item.get(10001), "value", 0) for item in columns_field.value]
    table: dict[int, WeaponPartRow] = {}
    for row in rows.value:
        part_id = _value(row, 10005)
        if not isinstance(part_id, int):
            continue
        node = _gda_cell_by_hash(row, columns, WEAPON_PART_NODE_HASH)
        use_offset = _gda_cell_by_hash(row, columns, WEAPON_PART_OFFSET_FLAG_HASH)
        table[part_id] = WeaponPartRow(
            part_id=part_id,
            label=_clean(str(_value(row, 10006) or "")),
            node_name=_clean(str(node or "")),
            use_offset=bool(use_offset),
        )
    return table


class WeaponParts:
    """Lazy view over ``weaponparts.gda`` through the resource manager."""

    def __init__(self, manager: ResourceManager, table: str = WEAPON_PARTS_TABLE) -> None:
        self.manager = manager
        self.table_name = table
        self._rows: dict[int, WeaponPartRow] | None = None

    @property
    def rows(self) -> dict[int, WeaponPartRow]:
        if self._rows is None:
            resolution = self.manager.resolve(self.table_name)
            if resolution.winner is None:
                raise ItemDefsError(f"{self.table_name!r} was not found")
            self._rows = read_weapon_parts_bytes(self.manager.read_resolution(resolution))
        return self._rows

    def lookup(self, part_id: int) -> WeaponPartRow | None:
        return self.rows.get(part_id)


class ItemDefs:
    """Lazy view over ``bitm_base.gda`` through the resource manager."""

    def __init__(self, manager: ResourceManager, table: str = TABLE_NAME) -> None:
        self.manager = manager
        self.table_name = table
        self._rows: dict[int, ItemDefRow] | None = None

    @property
    def rows(self) -> dict[int, ItemDefRow]:
        if self._rows is None:
            resolution = self.manager.resolve(self.table_name)
            if resolution.winner is None:
                raise ItemDefsError(f"{self.table_name!r} was not found")
            self._rows = read_item_defs_bytes(self.manager.read_resolution(resolution))
        return self._rows

    def lookup(self, base_item: int) -> ItemDefRow | None:
        return self.rows.get(base_item)


def load_item_defs(root: Path) -> dict[int, ItemDefRow]:
    """Read the table directly from an installation root (test helper)."""
    from .resource_manager import ResourceManager

    manager = ResourceManager(root, use_cache=False)
    return ItemDefs(manager).rows
