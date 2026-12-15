#!/usr/bin/env python3
"""Compute the same placeable-collision digest as ``dao-physics-props``.

``dao-physics-props`` resolves the placed placeables of one area from their
``.utp`` -> ``placeable_types.gda`` -> ``.mmh``/``.phy`` and prints an FNV-1a64
digest over the resolved props (tag, template, mesh, world pose, primitive
kinds/poses/dimensions). This script reproduces that digest with the Python
oracle readers.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_physics_props.py \\
        <root> --area urn200ar_ruined_temple
    native/build/dao-physics-props <root> --area urn200ar_ruined_temple
"""

from __future__ import annotations

import argparse
import struct
from pathlib import Path

from dao_port.area_objects import read_area_objects_from_rim
from dao_port.placeable_collision import read_placeable_collisions
from dao_port.placeables import PlaceableTable
from dao_port.resource_index import build_index
from dao_port.resource_manager import ResourceManager

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF


class Hasher:
    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value = ((self.value ^ byte) * FNV_PRIME) & MASK

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", float(value)))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)


def digest(placeables) -> int:
    hasher = Hasher()
    hasher.u32(len(placeables))
    for placeable in placeables:
        hasher.text(placeable.tag)
        hasher.text(placeable.template)
        hasher.text(placeable.mesh)
        hasher.u32(placeable.appearance)
        for value in placeable.pose:
            hasher.f64(value)
        hasher.u32(len(placeable.primitives))
        for primitive in placeable.primitives:
            hasher.text(primitive.kind)
            for value in primitive.pose:
                hasher.f64(value)
            hasher.f64(primitive.radius)
            hasher.f64(primitive.height)
            for value in primitive.dimensions:
                hasher.f64(value)
    return hasher.value


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--area", required=True, help="area resource name, e.g. urn200ar_ruined_temple")
    parser.add_argument("--tag", default="", help="substring filter, matching --tag")
    args = parser.parse_args(argv)

    root = args.root.resolve()
    index = build_index(root)
    manager = ResourceManager(root, index={key: list(value) for key, value in index.items()})
    key = args.area.lower() if args.area.lower().endswith(".are") else args.area.lower() + ".are"
    candidates = index.get(key)
    if not candidates:
        raise SystemExit(f"area not found: {key}")
    candidate = candidates[0]
    area = read_area_objects_from_rim(root / candidate.container, candidate.name)
    table = PlaceableTable.from_manager(manager)
    summary = read_placeable_collisions(area, manager, table)
    placeables = [p for p in summary.placeables if args.tag in p.tag]
    print(
        f"{summary.total} placeables\t{len(placeables)} resolved\t{summary.shapes} shapes\t"
        f"{summary.missing_templates} missing templates\t{summary.missing_models} missing models\t"
        f"{summary.missing_phy} missing phy\t{digest(placeables):016x}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
