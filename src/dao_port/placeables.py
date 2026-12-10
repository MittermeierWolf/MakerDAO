"""``placeable_types.gda``: the appearance table for placed props.

A placeable instance (``.utp``) is a GFF3 ``UTP V3.28`` struct carrying an
``Appearance`` integer.  That integer is a row id in ``placeable_types.gda``
(GFF4, 527 rows), whose columns are::

    10005  id      appearance id used by ``.utp``
    10006  name    display name ("Area Transition, Tevinter, Large")
    10008  model   mesh base, already carrying its variant suffix
                   (``PLC_LrgWdDrR_01_0``)
    10009  anb     animation base (``PRB_door.anb``), empty for most rows

The model column is the link the runtime needs: ``<model>.mmh`` names the mesh
hierarchy.  Note that the suffix is *part of the value*; appending another
``_0`` (as the creature paths do) produces a name that does not resolve.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import TYPE_CHECKING

from dao_port.gff4 import GFF4Error, GFF4File, read_gff4_bytes

if TYPE_CHECKING:
    from dao_port.resource_manager import ResourceManager

ROW_LIST_FIELD = 10003
COLUMN_ID = 10005
COLUMN_NAME = 10006
COLUMN_MODEL = 10008
COLUMN_ANB = 10009

TABLE_NAME = "placeable_types.gda"


class PlaceableError(ValueError):
    """Raised when the placeable appearance table cannot be interpreted."""


@dataclass(frozen=True)
class PlaceableType:
    """One ``placeable_types.gda`` row."""

    type_id: int
    name: str
    model: str
    animation: str = ""

    def mesh_names(self) -> list[str]:
        """Mesh hierarchies for this prop (``<model>.mmh``)."""
        if not self.model:
            return []
        return [f"{self.model.lower()}.mmh"]


def _clean(value: object) -> str:
    if not isinstance(value, str):
        return ""
    return value.split("\x00", 1)[0].strip()


def _field(struct: object, label: int) -> object:
    for entry in getattr(struct, "fields", ()):
        if entry.label == label:
            return entry.value
    return None


@dataclass
class PlaceableTable:
    """Parsed ``placeable_types.gda`` indexed by appearance id."""

    rows: dict[int, PlaceableType] = field(default_factory=dict)

    def lookup(self, type_id: int) -> PlaceableType | None:
        return self.rows.get(int(type_id))

    def __len__(self) -> int:
        return len(self.rows)

    @classmethod
    def from_document(cls, document: GFF4File) -> "PlaceableTable":
        table = cls()
        if document.top_level is None:
            raise PlaceableError("placeable_types.gda has no top-level struct")
        rows = document.top_level.get(ROW_LIST_FIELD)
        if rows is None or not isinstance(rows.value, list):
            raise PlaceableError("placeable_types.gda has no row list")
        for row in rows.value:
            type_id = _field(row, COLUMN_ID)
            model = _clean(_field(row, COLUMN_MODEL))
            if not isinstance(type_id, int) or not model:
                continue
            table.rows[type_id] = PlaceableType(
                type_id=type_id,
                name=_clean(_field(row, COLUMN_NAME)),
                model=model,
                animation=_clean(_field(row, COLUMN_ANB)),
            )
        return table

    @classmethod
    def from_bytes(cls, data: bytes) -> "PlaceableTable":
        try:
            document = read_gff4_bytes(data)
        except GFF4Error as error:
            raise PlaceableError(str(error)) from error
        return cls.from_document(document)

    @classmethod
    def from_manager(cls, manager: "ResourceManager", name: str = TABLE_NAME) -> "PlaceableTable":
        resolution = manager.resolve(name)
        winner = getattr(resolution, "winner", None)
        if winner is None:
            raise PlaceableError(f"{name} not found")
        return cls.from_bytes(manager.read_resolution(resolution))


def appearance_of(utp: object) -> int | None:
    """``Appearance`` of a parsed ``.utp`` GFF3 document, if present."""
    root = getattr(utp, "root", None)
    if root is None:
        return None
    value = root.get("Appearance")
    if isinstance(value, bool) or not isinstance(value, int):
        return None
    return int(value)


def resolve_placeable(table: PlaceableTable, appearance: int | None) -> PlaceableType | None:
    """Table row for a ``.utp`` appearance id."""
    if appearance is None:
        return None
    return table.lookup(appearance)
