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
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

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
    parser.add_argument(
        "--tool", type=Path, default=Path("native/build/dao-physics-props")
    )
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
    expected = {
        "total": summary.total,
        "resolved": len(placeables),
        "shapes": summary.shapes,
        "digest": f"{digest(placeables):016x}",
    }
    command = [
        str(args.tool),
        str(root),
        "--area",
        args.area,
        "--tag",
        args.tag,
    ]
    completed = subprocess.run(command, capture_output=True, text=True)
    if completed.returncode != 0:
        print(f"native error: {completed.stderr.strip()[:400]}", file=sys.stderr)
        totals = Totals(oracle=1, native=0, native_errors=1)
        print(totals.format("physics_props"), file=sys.stderr)
        return 1
    columns = completed.stdout.strip().split("\t")
    if len(columns) < 7:
        print(f"native error: unexpected output: {completed.stdout.strip()[:200]}",
              file=sys.stderr)
        totals = Totals(oracle=1, native=0, native_errors=1)
        print(totals.format("physics_props"), file=sys.stderr)
        return 1
    actual = {
        "total": int(columns[1]),
        "resolved": int(columns[2]),
        "shapes": int(columns[3]),
        "digest": columns[6].strip(),
    }
    mismatched = 0 if actual == expected else 1
    if mismatched:
        print(f"DIFF native={actual} python={expected}", file=sys.stderr)
    totals = Totals(oracle=1, native=1, matched=1 - mismatched, mismatched=mismatched)
    print(totals.format("physics_props"), file=sys.stderr)
    print(f"placeables\t{expected['total']}\tresolved\t{expected['resolved']}\t"
          f"shapes\t{expected['shapes']}\tdigest\t{expected['digest']}")
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
