#!/usr/bin/env python3
"""Emit the same area scene lines as ``dao-area-scene``.

Validation harness, not runtime. It loads one area scene with the Python
oracle and prints the summary fields plus an FNV-1a digest of those fields, so a
plain ``diff`` against the native tool catches assembly differences.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_area_scene.py \
        "<root>" --target arena --target lak100d > /tmp/scene_python.tsv
    native/build/dao-area-scene "<root>" --target arena --target lak100d \
        > /tmp/scene_native.tsv
    diff /tmp/scene_native.tsv /tmp/scene_python.tsv
"""

from __future__ import annotations

import argparse
import logging
import struct
import sys
from pathlib import Path

from dao_port.area_scene import load_area_scene
from dao_port.resource_index import build_index

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF


class Hasher:
    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value = ((self.value ^ byte) * FNV_PRIME) & MASK

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.add(struct.pack("<I", len(data)))
        self.add(data)


def format_number(value: float) -> str:
    return "nan" if value != value else f"{value:.6f}"


def optional_text(value: str | None) -> str:
    return "-" if value is None else value


def optional_integer(value: int | None) -> str:
    return "-" if value is None else str(value)


def optional_boolean(value: bool | None) -> str:
    return "-" if value is None else ("1" if value else "0")


def optional_vector(value: tuple[float, ...] | None) -> str:
    return "-" if value is None else " ".join(format_number(item) for item in value)


def relative_to(path: Path, root: Path) -> str:
    try:
        return Path(path).relative_to(root).as_posix()
    except ValueError:
        return Path(path).as_posix()


def navigation_field(scene) -> str:
    grid = scene.navigation
    if grid is None:
        return "-"
    parts = [
        optional_integer(grid.columns),
        optional_integer(grid.rows),
        optional_integer(grid.cells),
        "-" if grid.cell_size is None else format_number(grid.cell_size),
        "-" if grid.clearance is None else format_number(grid.clearance),
        optional_vector(grid.base_position),
        optional_vector(grid.normal),
        str(grid.data_count),
        str(grid.height_count),
        str(grid.room_id_count),
        str(grid.link_count),
        str(grid.link_id_count),
    ]
    return " ".join(parts)


def collision_field(scene) -> str:
    collision = scene.collision
    if collision is None:
        return "-"
    static_triangles = 0 if collision.static is None else collision.static.triangle_count
    model_triangles = sum(item.collision.triangle_count for item in collision.models)
    parts = [
        str(static_triangles),
        str(len(collision.models)),
        str(model_triangles),
        str(collision.triangle_count),
        str(collision.vertices),
        str(collision.primitive_count),
        str(collision.empty_instances),
        str(len(collision.missing)),
        optional_vector(collision.soup.bounds_min),
        optional_vector(collision.soup.bounds_max),
    ]
    return " ".join(parts)


def room_list_field(scene) -> str:
    parts = []
    for room in scene.rooms:
        parts.append(
            "|".join(
                [
                    room.entry or "-",
                    optional_vector(room.position),
                    optional_vector(room.orientation),
                    str(len(room.models)),
                ]
            )
        )
    return ";".join(parts) if parts else "-"


def missing_field(scene) -> str:
    if scene.collision is None or not scene.collision.missing:
        return "-"
    return ",".join(scene.collision.missing)


def line_for(root: Path, scene, include_rooms: bool) -> str:
    fields = [
        relative_to(scene.directory, root),
        relative_to(scene.arl_path, root),
        scene.environment,
        scene.layout.area_name,
        scene.layout.layout_name,
        scene.layout.start_point_name,
        scene.layout.skydome_model,
        optional_integer(scene.layout.cutoff_height),
        optional_boolean(scene.layout.cutoff_enabled),
        str(scene.room_count),
        str(scene.model_instances),
        navigation_field(scene),
        collision_field(scene),
        missing_field(scene),
        room_list_field(scene) if include_rooms else "-",
    ]
    hasher = Hasher()
    for field in fields:
        hasher.text(field)
    return "\t".join(fields) + "\t" + f"{hasher.value:016x}"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Python oracle for dao-area-scene")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--target", action="append", default=[], help="environment reference")
    parser.add_argument("--no-navigation", action="store_true")
    parser.add_argument("--no-collision", action="store_true")
    parser.add_argument("--rooms", action="store_true")
    parser.add_argument("--max-triangles", type=int, default=4_000_000)
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING)

    root = args.root.expanduser().resolve()
    if not args.target:
        parser.error("no --target given")

    index = None
    if not args.no_collision:
        index = build_index(root)

    errors = 0
    for target in args.target:
        try:
            scene = load_area_scene(
                target,
                root=root,
                include_navigation=not args.no_navigation,
                include_collision=not args.no_collision,
                index=index,
                max_triangles=args.max_triangles,
            )
            print(line_for(root, scene, args.rooms))
        except Exception as error:  # noqa: BLE001 - keep scanning other targets
            errors += 1
            print(f"{target}: {error}", file=sys.stderr)
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
