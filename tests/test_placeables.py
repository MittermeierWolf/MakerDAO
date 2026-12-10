"""``placeable_types.gda`` parsing: rows, lookups and the model-name trap."""

from __future__ import annotations

from types import SimpleNamespace

from dao_port.gff4 import FieldValue, GFF4File, Struct
from dao_port.placeables import (
    COLUMN_ANB,
    COLUMN_ID,
    COLUMN_MODEL,
    COLUMN_NAME,
    ROW_LIST_FIELD,
    PlaceableTable,
    PlaceableType,
    appearance_of,
    resolve_placeable,
)


def _value(label: int, value: object) -> FieldValue:
    return FieldValue(
        label=label,
        label_tag=None,
        type=0,
        type_name="",
        is_list=isinstance(value, list),
        value=value,
    )


def _row(type_id: int, name: str, model: str, animation: str = "") -> Struct:
    return Struct(
        template_index=0,
        label=0,
        label_tag=None,
        fields=(
            _value(COLUMN_ID, type_id),
            _value(COLUMN_NAME, name),
            _value(COLUMN_MODEL, model),
            _value(COLUMN_ANB, animation),
        ),
    )


def _document(rows: list[Struct]) -> GFF4File:
    top = Struct(
        template_index=0,
        label=0,
        label_tag=None,
        fields=(_value(ROW_LIST_FIELD, list(rows)),),
    )
    return GFF4File(header=None, templates=(), top_level=top)  # type: ignore[arg-type]


def test_rows_are_indexed_by_appearance_id() -> None:
    table = PlaceableTable.from_document(_document([
        _row(225, "Area Transition, Tevinter, Large", "PLC_LrgWdDrR_01_0"),
        _row(63, "Cabinet, Ornate (Container)", "PLC_CabinetOrn01_0", "prb_wpnstd.anb"),
    ]))

    assert len(table) == 2
    door = table.lookup(225)
    assert door is not None
    assert door.name == "Area Transition, Tevinter, Large"
    assert door.model == "PLC_LrgWdDrR_01_0"
    assert door.animation == ""

    cabinet = table.lookup(63)
    assert cabinet is not None
    assert cabinet.animation == "prb_wpnstd.anb"


def test_rows_without_a_model_are_dropped() -> None:
    table = PlaceableTable.from_document(_document([
        _row(0, "Invalid", ""),
        _row(16, "Invalid", ""),
        _row(1, "Door, Ferelden, Small", "PLC_SmFerDrB_01_0"),
    ]))

    assert len(table) == 1
    assert table.lookup(0) is None
    assert table.lookup(16) is None
    assert table.lookup(1) is not None


def test_model_already_carries_its_variant_suffix() -> None:
    prop = PlaceableType(type_id=225, name="", model="PLC_LrgWdDrR_01_0")

    # The value ends in ``_0``; a second suffix would produce a name that does
    # not resolve (``plc_lrgwddrr_01_0_0.mmh``).
    assert prop.mesh_names() == ["plc_lrgwddrr_01_0.mmh"]


def test_model_without_suffix_only_gets_the_extension() -> None:
    prop = PlaceableType(type_id=1, name="", model="PLC_Rowboat01")

    assert prop.mesh_names() == ["plc_rowboat01.mmh"]


def test_appearance_is_read_from_the_utp_root() -> None:
    utp = SimpleNamespace(root=SimpleNamespace(get=lambda key: 225 if key == "Appearance" else None))

    assert appearance_of(utp) == 225
    assert appearance_of(SimpleNamespace(root=None)) is None


def test_resolve_placeable_handles_a_missing_appearance() -> None:
    table = PlaceableTable.from_document(_document([
        _row(225, "Area Transition, Tevinter, Large", "PLC_LrgWdDrR_01_0"),
    ]))

    assert resolve_placeable(table, 225) is not None
    assert resolve_placeable(table, None) is None
    assert resolve_placeable(table, 999) is None
