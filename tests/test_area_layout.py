from pathlib import Path

import pytest

from dao_port.area_layout import (
    AreaLayout,
    AreaLayoutError,
    ChunkInfo,
    NavigationInfo,
    _read_navigation,
    _read_room,
    read_area_layout,
    summary,
    to_dict,
)
from dao_port.gff4 import FieldValue, Struct


def _field(label: int, value: object, type_name: str = "test") -> FieldValue:
    return FieldValue(
        label=label,
        label_tag=None,
        type=0,
        type_name=type_name,
        is_list=False,
        value=value,
    )


def _struct(*fields: FieldValue) -> Struct:
    return Struct(template_index=0, label=0, label_tag=None, fields=tuple(fields))


def test_room_fields_are_mapped() -> None:
    room = _struct(
        _field(3031, 17),
        _field(3033, "lak100d_2_3\x00"),
        _field(3140, [1.0, 2.0, 3.0]),
        _field(3141, [4.0, 5.0, 6.0]),
    )

    result = _read_room(room)

    assert result.room_id == 17
    assert result.file == "lak100d_2_3"
    assert result.lower_left == (1.0, 2.0, 3.0)
    assert result.upper_right == (4.0, 5.0, 6.0)


def test_navigation_is_read_through_arpa_wrapper() -> None:
    grid = _struct(
        _field(3086, 1012),
        _field(3087, 1062),
        _field(3088, 0.5),
        _field(3090, [10.0, 20.0, 30.0]),
        _field(3744, _struct()),
    )
    wrapper = _struct(_field(3110, grid))

    result = _read_navigation(wrapper)

    assert result is not None
    assert result.columns == 1012
    assert result.rows == 1062
    assert result.cell_size == 0.5
    assert result.base_position == (10.0, 20.0, 30.0)
    assert result.has_static_physics is True
    assert result.bulk_lists_skipped is True


def test_navigation_requires_the_grid_struct() -> None:
    assert _read_navigation(_struct()) is None


def test_rejects_non_arl_files(tmp_path: Path) -> None:
    path = tmp_path / "other.gff"
    path.write_bytes(b"GFF V4.0PC  CIF V0.1" + bytes(16))

    with pytest.raises(AreaLayoutError):
        read_area_layout(path)


def test_summary_and_dict_serialize_layout() -> None:
    layout = AreaLayout(
        path=Path("lak100d.arl"),
        area_id=-1,
        area_name="RedCliffe",
        layout_name="Lak100d",
        start_point_name="",
        skydome_model="sb_day",
        global_wind="lak100d_18534.wnd",
        center=(0.0, 0.0, 0.0),
        minimap_lower_left=None,
        minimap_upper_right=None,
        cutoff_height=0,
        cutoff_enabled=False,
        rooms=(),
        navigation=NavigationInfo(
            columns=1012,
            rows=1062,
            cell_size=0.5,
            clearance=None,
            base_position=None,
            normal=None,
            abstract_sector_size=None,
            link_room_id=None,
            has_static_physics=False,
            bulk_lists_skipped=True,
        ),
        chunk=ChunkInfo(is_chunk=True, rows=10, columns=8, width=None, height=None),
        light_subset_entries=1,
    )

    compact = summary(layout)
    full = to_dict(layout)

    assert compact["room_count"] == 0
    assert compact["navigation_columns"] == 1012
    assert compact["navigation_rows"] == 1062
    assert compact["chunk"] == {"is_chunk": True, "rows": 10, "columns": 8}
    assert full["area_name"] == "RedCliffe"
    assert full["navigation"]["cell_size"] == 0.5
    assert full["rooms"] == []
