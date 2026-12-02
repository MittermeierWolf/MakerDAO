#!/usr/bin/env python3
"""Emit the same ``.arl`` layout lines as ``dao-area-layout-scan``.

Validation harness, not runtime. It walks the installation, reads every
``.arl`` file with the Python oracle (area metadata plus navigation grid), and
prints one tab-separated line per file.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_area_layout_scan.py <root> \
        > /tmp/python.tsv
    native/build/dao-area-layout-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
from array import array
from pathlib import Path

from dao_port.area_layout import AreaLayoutError, read_area_layout
from dao_port.navigation import NavigationError, read_navigation

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

TYPE_BY_CODE = {
    "B": 0,
    "b": 1,
    "H": 2,
    "h": 3,
    "I": 4,
    "i": 5,
    "Q": 6,
    "q": 7,
    "f": 8,
    "d": 9,
}


class Hasher:
    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value = ((self.value ^ byte) * FNV_PRIME) & MASK

    def u8(self, value: int) -> None:
        self.add(struct.pack("<B", value & 0xFF))

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def i64(self, value: int) -> None:
        self.add(struct.pack("<q", value))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)

    def optional_integer(self, value: int | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.i64(value)

    def optional_number(self, value: float | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.f64(value)

    def optional_bool(self, value: bool | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.u8(1 if value else 0)

    def optional_vector(self, value: tuple[float, ...] | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            for component in value:
                self.f64(component)

    def array(self, values: array | None) -> None:
        self.u8(0 if values is None else 1)
        if values is None:
            return
        self.u32(TYPE_BY_CODE[values.typecode])
        self.u32(values.itemsize)
        self.u32(len(values))
        self.add(values.tobytes())


def digest(layout, grid) -> int:
    hasher = Hasher()
    hasher.optional_integer(layout.area_id)
    hasher.text(layout.area_name)
    hasher.text(layout.layout_name)
    hasher.text(layout.start_point_name)
    hasher.text(layout.skydome_model)
    hasher.text(layout.global_wind)
    hasher.optional_vector(layout.center)
    hasher.optional_vector(layout.minimap_lower_left)
    hasher.optional_vector(layout.minimap_upper_right)
    hasher.optional_integer(layout.cutoff_height)
    hasher.optional_bool(layout.cutoff_enabled)
    hasher.optional_integer(layout.light_subset_entries)
    hasher.u32(len(layout.rooms))
    for room in layout.rooms:
        hasher.optional_integer(room.room_id)
        hasher.text(room.file)
        hasher.optional_vector(room.lower_left)
        hasher.optional_vector(room.upper_right)

    hasher.u8(1 if layout.navigation is not None else 0)
    if layout.navigation is not None:
        navigation = layout.navigation
        hasher.optional_integer(navigation.columns)
        hasher.optional_integer(navigation.rows)
        hasher.optional_number(navigation.cell_size)
        hasher.optional_number(navigation.clearance)
        hasher.optional_vector(navigation.base_position)
        hasher.optional_vector(navigation.normal)
        hasher.optional_integer(navigation.abstract_sector_size)
        hasher.optional_number(navigation.link_room_id)
        hasher.u8(1 if navigation.has_static_physics else 0)
        hasher.u8(1 if navigation.bulk_lists_skipped else 0)

    hasher.u8(1 if layout.chunk is not None else 0)
    if layout.chunk is not None:
        hasher.u8(1 if layout.chunk.is_chunk else 0)
        hasher.optional_integer(layout.chunk.rows)
        hasher.optional_integer(layout.chunk.columns)
        hasher.optional_number(layout.chunk.width)
        hasher.optional_number(layout.chunk.height)

    if grid is not None:
        hasher.array(grid.data)
        hasher.array(grid.heights)
        hasher.array(grid.room_ids)
        hasher.array(grid.links)
        hasher.array(grid.link_ids)
    else:
        for _ in range(5):
            hasher.array(None)
    return hasher.value


def optional_integer(value: int | None) -> str:
    return "-" if value is None else str(value)


def optional_boolean(value: bool | None) -> str:
    return "-" if value is None else ("1" if value else "0")


def optional_number(value: float | None) -> str:
    return "-" if value is None else f"{value:.6f}"


def optional_vector(value: tuple[float, ...] | None) -> str:
    return "-" if value is None else " ".join(f"{component:.6f}" for component in value)


def array_range(values: array | None) -> str:
    if values is None or len(values) == 0:
        return "-"
    if values.typecode in ("f", "d"):
        return f"{min(values):.6f} {max(values):.6f}"
    return f"{min(values)} {max(values)}"


def line_for(relative: str, layout, grid) -> str:
    columns = [
        relative,
        optional_integer(layout.area_id),
        layout.area_name,
        layout.layout_name,
        layout.start_point_name,
        layout.skydome_model,
        layout.global_wind,
        optional_vector(layout.center),
        optional_vector(layout.minimap_lower_left),
        optional_vector(layout.minimap_upper_right),
        optional_integer(layout.cutoff_height),
        optional_boolean(layout.cutoff_enabled),
        optional_integer(layout.light_subset_entries),
        str(len(layout.rooms)),
        "1" if grid is not None else "0",
        optional_integer(grid.columns) if grid is not None else "-",
        optional_integer(grid.rows) if grid is not None else "-",
        optional_number(grid.cell_size) if grid is not None else "-",
        optional_number(grid.clearance) if grid is not None else "-",
        optional_vector(grid.base_position) if grid is not None else "-",
        optional_vector(grid.normal) if grid is not None else "-",
        optional_integer(grid.abstract_sector_size) if grid is not None else "-",
        optional_number(grid.link_room_id) if grid is not None else "-",
        ("1" if layout.navigation.has_static_physics else "0")
        if layout.navigation is not None
        else "-",
        "1" if layout.chunk is not None else "0",
        ("1" if layout.chunk.is_chunk else "0") if layout.chunk is not None else "-",
        optional_integer(layout.chunk.rows) if layout.chunk is not None else "-",
        optional_integer(layout.chunk.columns) if layout.chunk is not None else "-",
        optional_number(layout.chunk.width) if layout.chunk is not None else "-",
        optional_number(layout.chunk.height) if layout.chunk is not None else "-",
    ]
    if grid is not None:
        columns.extend(
            [
                str(grid.data_count),
                array_range(grid.data),
                str(grid.height_count),
                array_range(grid.heights),
                str(grid.room_id_count),
                array_range(grid.room_ids),
                str(grid.link_count),
                array_range(grid.links),
                str(grid.link_id_count),
                array_range(grid.link_ids),
            ]
        )
    else:
        for index in range(10):
            columns.append("0" if index % 2 == 0 else "-")
    columns.append(f"{digest(layout, grid):016x}")
    return "\t".join(columns)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    paths = sorted(
        path
        for path in root.rglob("*")
        if path.is_file() and path.suffix.lower() == ".arl"
    )

    lines: list[str] = []
    errors = 0
    rooms = 0
    cells = 0
    for path in paths:
        relative = path.relative_to(root).as_posix()
        try:
            layout = read_area_layout(path)
            try:
                grid = read_navigation(path)
            except (NavigationError, AreaLayoutError):
                grid = None
            rooms += len(layout.rooms)
            if grid is not None and grid.cells is not None:
                cells += grid.cells
            lines.append(line_for(relative, layout, grid))
        except Exception as error:  # noqa: BLE001 - validation harness
            errors += 1
            print(f"{relative}: {error}", file=sys.stderr)

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"files\t{len(paths)}", file=sys.stderr)
    print(f"read\t{len(lines)}", file=sys.stderr)
    print(f"rooms\t{rooms}", file=sys.stderr)
    print(f"cells\t{cells}", file=sys.stderr)
    print(f"errors\t{errors}", file=sys.stderr)
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
