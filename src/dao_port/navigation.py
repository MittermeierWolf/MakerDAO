"""Read the navigation grid of an ``ARL`` without decoding it as Python lists.

The ``NAVI`` template stores one value per grid cell. In large areas those
lists exceed one million elements, so this module locates the raw list blocks
and reads them in bulk with :mod:`array`. It never writes to the installation.

The grid is still experimental: the meaning of each flag in ``AreaGridData``
and of the link arrays must be confirmed against the engine before the runtime
depends on them.
"""

from __future__ import annotations

import argparse
import json
import sys
from array import array
from dataclasses import dataclass
from pathlib import Path

from .area_layout import (
    AREA_PATHFIND_EXPORT,
    ARPA_AREA_GRID,
    NAVI_ABSTRACT_SECTOR_SIZE,
    NAVI_BASE_POSITION,
    NAVI_BULK_LABELS,
    NAVI_CELL_SIZE,
    NAVI_CLEARANCE,
    NAVI_COLUMNS,
    NAVI_GRID_DATA,
    NAVI_GRID_HEIGHT,
    NAVI_LINK,
    NAVI_LINK_ID,
    NAVI_LINK_ROOM_ID,
    NAVI_NORMAL,
    NAVI_ROOM_ID,
    NAVI_ROWS,
    AreaLayoutError,
)
from .gff4 import GFF4Error, RawList, Struct, locate_list, read_gff4_selected_bytes

_ARRAY_CODES = {
    0: "B",
    1: "b",
    2: "H",
    3: "h",
    4: "I",
    5: "i",
    6: "Q",
    7: "q",
    8: "f",
    9: "d",
}

DEFAULT_MAX_CELLS = 4_000_000

# Empirically confirmed against the .opf collision bounds of 116 environments:
# ``AreaGridHeight / 16`` matches the world-space Z of the static collision.
HEIGHT_SCALE = 16.0


class NavigationError(ValueError):
    """Raised when a navigation grid cannot be read safely."""


@dataclass(frozen=True)
class NavigationGrid:
    path: Path
    columns: int | None
    rows: int | None
    cell_size: float | None
    clearance: float | None
    base_position: tuple[float, float, float] | None
    normal: tuple[float, float, float] | None
    abstract_sector_size: int | None
    link_room_id: float | None
    data: array | None
    heights: array | None
    room_ids: array | None
    links: array | None
    link_ids: array | None
    data_count: int
    height_count: int
    room_id_count: int
    link_count: int
    link_id_count: int

    @property
    def cells(self) -> int | None:
        if self.columns is None or self.rows is None:
            return None
        return self.columns * self.rows

    def world_heights(self) -> array | None:
        """Return cell heights converted to world units (``height / 16``)."""

        if self.heights is None:
            return None
        return array("f", (value / HEIGHT_SCALE for value in self.heights))


def _text(value: object) -> str:
    return value.rstrip("\x00") if isinstance(value, str) else ""


def _value(struct: Struct, label: int, default: object = None) -> object:
    field = struct.get(label)
    if field is None or field.value is None:
        return default
    return field.value


def _integer(struct: Struct, label: int) -> int | None:
    value = _value(struct, label)
    return int(value) if isinstance(value, (int, float)) else None


def _float(struct: Struct, label: int) -> float | None:
    value = _value(struct, label)
    return float(value) if isinstance(value, (int, float)) else None


def _vector(struct: Struct, label: int) -> tuple[float, float, float] | None:
    value = _value(struct, label)
    if not isinstance(value, list) or len(value) < 3:
        return None
    return (float(value[0]), float(value[1]), float(value[2]))


def _read_array(data: bytes, raw: RawList | None) -> array | None:
    if raw is None:
        return None
    code = _ARRAY_CODES.get(raw.element_type)
    if code is None:
        return None
    result = array(code)
    end = raw.offset + raw.count * raw.element_size
    result.frombytes(data[raw.offset : end])
    if sys.byteorder != "little":
        result.byteswap()
    return result


def read_navigation(
    path: str | Path,
    load_grid: bool = True,
    max_cells: int = DEFAULT_MAX_CELLS,
) -> NavigationGrid:
    """Read the ``NAVI`` metadata and, optionally, the per-cell arrays."""

    file_path = Path(path)
    data = file_path.read_bytes()
    try:
        document = read_gff4_selected_bytes(
            data,
            include={AREA_PATHFIND_EXPORT},
            skip=NAVI_BULK_LABELS,
        )
    except GFF4Error as error:
        raise NavigationError(f"not a readable ARL payload: {error}") from error
    if document.header.file_type != "ARL ":
        raise AreaLayoutError(f"not an ARL file: {document.header.file_type!r}")

    pathfind = _value(document.top_level, AREA_PATHFIND_EXPORT)
    if not isinstance(pathfind, Struct):
        raise NavigationError("ARL has no pathfind export")
    navi = _value(pathfind, ARPA_AREA_GRID)
    if not isinstance(navi, Struct):
        raise NavigationError("pathfind export has no navigation grid")

    columns = _integer(navi, NAVI_COLUMNS)
    rows = _integer(navi, NAVI_ROWS)
    cells = columns * rows if columns is not None and rows is not None else None
    if cells is not None and cells > max_cells:
        raise NavigationError(f"grid with {cells} cells exceeds the caller limit")

    raw_data = locate_list(data, document, navi, NAVI_GRID_DATA) if load_grid else None
    raw_heights = locate_list(data, document, navi, NAVI_GRID_HEIGHT) if load_grid else None
    raw_rooms = locate_list(data, document, navi, NAVI_ROOM_ID) if load_grid else None
    raw_links = locate_list(data, document, navi, NAVI_LINK) if load_grid else None
    raw_link_ids = locate_list(data, document, navi, NAVI_LINK_ID) if load_grid else None

    return NavigationGrid(
        path=file_path,
        columns=columns,
        rows=rows,
        cell_size=_float(navi, NAVI_CELL_SIZE),
        clearance=_float(navi, NAVI_CLEARANCE),
        base_position=_vector(navi, NAVI_BASE_POSITION),
        normal=_vector(navi, NAVI_NORMAL),
        abstract_sector_size=_integer(navi, NAVI_ABSTRACT_SECTOR_SIZE),
        link_room_id=_float(navi, NAVI_LINK_ROOM_ID),
        data=_read_array(data, raw_data),
        heights=_read_array(data, raw_heights),
        room_ids=_read_array(data, raw_rooms),
        links=_read_array(data, raw_links),
        link_ids=_read_array(data, raw_link_ids),
        data_count=0 if raw_data is None else raw_data.count,
        height_count=0 if raw_heights is None else raw_heights.count,
        room_id_count=0 if raw_rooms is None else raw_rooms.count,
        link_count=0 if raw_links is None else raw_links.count,
        link_id_count=0 if raw_link_ids is None else raw_link_ids.count,
    )


def _range(values: array | None) -> list[int] | None:
    if values is None or len(values) == 0:
        return None
    return [min(values), max(values)]


def summary(grid: NavigationGrid) -> dict[str, object]:
    return {
        "path": str(grid.path),
        "columns": grid.columns,
        "rows": grid.rows,
        "cells": grid.cells,
        "cell_size": grid.cell_size,
        "clearance": grid.clearance,
        "base_position": list(grid.base_position) if grid.base_position else None,
        "normal": list(grid.normal) if grid.normal else None,
        "abstract_sector_size": grid.abstract_sector_size,
        "link_room_id": grid.link_room_id,
        "height_scale": HEIGHT_SCALE,
        "counts": {
            "data": grid.data_count,
            "heights": grid.height_count,
            "room_ids": grid.room_id_count,
            "links": grid.link_count,
            "link_ids": grid.link_id_count,
        },
        "ranges": {
            "data": _range(grid.data),
            "heights": _range(grid.heights),
            "room_ids": _range(grid.room_ids),
            "links": _range(grid.links),
            "link_ids": _range(grid.link_ids),
        },
        "matches_cell_count": None
        if grid.cells is None
        else {
            "data": grid.data_count in (0, grid.cells),
            "heights": grid.height_count in (0, grid.cells),
            "room_ids": grid.room_id_count in (0, grid.cells),
        },
    }


def room_histogram(grid: NavigationGrid) -> dict[str, int]:
    if grid.room_ids is None:
        return {}
    counts: dict[str, int] = {}
    for value in grid.room_ids:
        key = str(value)
        counts[key] = counts.get(key, 0) + 1
    return dict(sorted(counts.items(), key=lambda item: int(item[0])))


def sample(grid: NavigationGrid, count: int = 16) -> dict[str, object]:
    limit = max(0, min(count, grid.cells or 0))
    return {
        "cells": [
            {
                "index": index,
                "data": None if grid.data is None else grid.data[index],
                "height": None if grid.heights is None else grid.heights[index],
                "world_height": None if grid.heights is None else grid.heights[index] / HEIGHT_SCALE,
                "room_id": None if grid.room_ids is None else grid.room_ids[index],
            }
            for index in range(limit)
        ]
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read the navigation grid of an ARL")
    parser.add_argument("path", type=Path)
    parser.add_argument("--no-grid", action="store_true", help="read metadata only")
    parser.add_argument("--rooms", action="store_true", help="print room-id histogram")
    parser.add_argument("--sample", type=int, metavar="N", help="print the first N cells")
    parser.add_argument("--max-cells", type=int, default=DEFAULT_MAX_CELLS)
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    grid = read_navigation(args.path, not args.no_grid, args.max_cells)
    payload = summary(grid)
    if args.rooms:
        payload["rooms"] = room_histogram(grid)
    if args.sample is not None:
        payload["sample"] = sample(grid, args.sample)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
