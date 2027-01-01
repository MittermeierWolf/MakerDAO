#!/usr/bin/env python3
"""Emit the same ``.rml`` scan lines as ``dao-rml-scan``.

Validation harness, not runtime. It walks the installation, reads every
``.rml`` entry from the ERF/RIM containers with the Python oracle, and prints
one tab-separated line per layout.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_rml_scan.py <root> \
        > /tmp/python.tsv
    native/build/dao-rml-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

from dao_port.resource_inventory import inspect_table
from dao_port.room_layout import read_room_layout

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF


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

    def optional_fixed(self, values: tuple[float, ...] | None) -> None:
        self.u8(0 if values is None else 1)
        if values is not None:
            for value in values:
                self.f64(value)

    def optional_number(self, value: float | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.f64(value)

    def optional_integer(self, value: int | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.i64(value)

    def optional_bool(self, value: bool | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.u8(1 if value else 0)


def digest(layout) -> int:
    hasher = Hasher()
    hasher.optional_fixed(layout.position)
    hasher.optional_fixed(layout.orientation)
    hasher.optional_bool(layout.dyn_shadow_enabled)
    hasher.optional_fixed(layout.dyn_shadow_direction)
    hasher.optional_fixed(layout.dyn_shadow_dynamic_vector)
    hasher.optional_bool(layout.fog.enabled)
    hasher.optional_fixed(layout.fog.color)
    hasher.optional_number(layout.fog.min_distance)
    hasher.optional_number(layout.fog.max_distance)
    hasher.optional_number(layout.fog.max_intensity)
    hasher.text(layout.scatter_prototype)
    hasher.text(layout.scatter_msi_data)
    hasher.u32(len(layout.models))
    for model in layout.models:
        hasher.optional_integer(model.model_id)
        hasher.text(model.name)
        hasher.text(model.file)
        hasher.optional_number(model.scale)
        hasher.optional_fixed(model.position)
        hasher.optional_fixed(model.orientation)
        hasher.optional_fixed(model.bounds_center)
        hasher.optional_number(model.bounds_radius)
        hasher.text(model.instance_id)
        hasher.text(model.default_animation)
        hasher.text(model.blend_tree)
    return hasher.value


def fixed_text(values: tuple[float, ...] | None) -> str:
    if values is None:
        return "-"
    return " ".join(f"{value:.6f}" for value in values)


def line_for(label: str, layout) -> str:
    enabled = "-" if layout.fog.enabled is None else ("1" if layout.fog.enabled else "0")
    columns = [
        label,
        str(len(layout.models)),
        enabled,
        fixed_text(layout.position),
        fixed_text(layout.orientation),
        f"{digest(layout):016x}",
    ]
    return "\t".join(columns)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    lines: list[str] = []
    skipped = 0
    containers = [
        path
        for path in sorted(root.rglob("*"))
        if path.is_file() and path.suffix.lower() in (".rim", ".erf")
    ]

    for path in containers:
        try:
            table = inspect_table(path, root)
        except (OSError, ValueError) as error:
            skipped += 1
            print(f"skipped container {path}: {error}", file=sys.stderr)
            continue
        if not table.supported:
            continue
        relative = path.relative_to(root)
        for entry in table.entries:
            if not entry.name.lower().endswith(".rml"):
                continue
            try:
                layout = read_room_layout(path, entry.name)
            except (OSError, ValueError) as error:
                skipped += 1
                print(f"skipped {relative}:{entry.name}: {error}", file=sys.stderr)
                continue
            lines.append(line_for(f"{relative}:{entry.name}", layout))

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"emitted\t{len(lines)}", file=sys.stderr)
    print(f"skipped\t{skipped}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
