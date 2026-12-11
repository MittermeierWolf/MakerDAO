"""Navigation grid: dimensions, cell lookup and the walkability predicate."""

from __future__ import annotations

from types import SimpleNamespace

import pytest

from dao_port.nav_grid import (
    AREA_GRID,
    BASE_POSITION,
    CELL_FLAGS,
    CELL_LINK,
    CELL_ROOM,
    CLEARANCE,
    CELL_SIZE,
    COLUMNS,
    NORMAL,
    ROWS,
    NavGrid,
    parse_nav_grid,
)


def _field(value: object) -> SimpleNamespace:
    return SimpleNamespace(value=value)


def _grid_struct(overrides: dict[int, object] | None = None) -> SimpleNamespace:
    values: dict[int, object] = {
        COLUMNS: 4,
        ROWS: 3,
        CELL_SIZE: 0.5,
        CLEARANCE: 2.1,
        BASE_POSITION: [-1.0, -1.0, 10.0],
        NORMAL: [0.0, 0.0, 1.0],
        # 4 x 3 cells, row-major: one walkable island in the middle-right.
        CELL_FLAGS: [9, 10, 9, 9, 9, 1, 1, 9, 9, 9, 10, 9],
        CELL_ROOM: [-1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, -1],
        CELL_LINK: [255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255],
    }
    values.update(overrides or {})
    return SimpleNamespace(get=lambda label: _field(values[label]) if label in values else None)


def test_parses_dimensions_and_metadata() -> None:
    grid = parse_nav_grid(_grid_struct())

    assert grid.columns == 4
    assert grid.rows == 3
    assert grid.cell_size == pytest.approx(0.5)
    assert grid.clearance == pytest.approx(2.1)
    assert grid.base_position == (-1.0, -1.0, 10.0)
    assert grid.normal == (0.0, 0.0, 1.0)


def test_rejects_a_flag_array_of_the_wrong_size() -> None:
    with pytest.raises(ValueError):
        parse_nav_grid(_grid_struct({CELL_FLAGS: [1, 1]}))


def test_cell_lookup_is_row_major_from_the_base_position() -> None:
    grid = parse_nav_grid(_grid_struct())

    # (-1, -1) is cell (0, 0); each cell is half a metre.
    cell = grid.cell_at(-0.9, -0.9)
    assert cell is not None
    assert (cell.column, cell.row) == (0, 0)
    assert cell.walkable is False

    middle = grid.cell_at(-0.1, -0.4)  # column 1, row 1
    assert middle is not None
    assert (middle.column, middle.row) == (1, 1)
    assert middle.room == 5
    assert middle.walkable is True


def test_positions_outside_the_grid_have_no_cell() -> None:
    grid = parse_nav_grid(_grid_struct())

    assert grid.cell_at(-5.0, 0.0) is None
    assert grid.is_walkable(9.0, 9.0) is False


def test_walkable_requires_flag_and_a_room_id() -> None:
    grid = parse_nav_grid(_grid_struct())

    assert grid.is_walkable(-0.1, -0.4) is True
    # Flag 1 but no room id must not count as walkable.
    orphan = parse_nav_grid(_grid_struct({CELL_ROOM: [-1] * 12}))
    assert orphan.is_walkable(-0.1, -0.4) is False


def test_cell_center_maps_back_to_the_same_cell() -> None:
    grid = parse_nav_grid(_grid_struct())

    x, y = grid.cell_center(1, 1)
    cell = grid.cell_at(x, y)
    assert cell is not None
    assert (cell.column, cell.row) == (1, 1)


def test_room_is_an_alias_for_region() -> None:
    grid = parse_nav_grid(_grid_struct())

    cell = grid.cell_at(-0.1, -0.4)
    assert cell is not None
    assert cell.region == cell.room == 5


def test_walkable_count_uses_region_ids_when_present() -> None:
    grid = parse_nav_grid(_grid_struct())

    assert grid.walkable_count() == 3


def test_area_grid_label_is_the_documented_one() -> None:
    # ``AREA_GRID`` wraps the grid struct inside the ARL's field ``3020``.
    assert AREA_GRID == 3110


def test_grid_without_dimensions_is_rejected() -> None:
    with pytest.raises(ValueError):
        parse_nav_grid(SimpleNamespace(get=lambda label: None))


def test_nav_grid_accepts_plain_sequences() -> None:
    grid = NavGrid(
        columns=2,
        rows=1,
        cell_size=1.0,
        clearance=0.5,
        base_position=(0.0, 0.0, 0.0),
        normal=(0.0, 0.0, 1.0),
        flags=[1, 9],
        regions=[3, -1],
    )

    assert grid.is_walkable(0.5, 0.5) is True
    assert grid.is_walkable(1.5, 0.5) is False
