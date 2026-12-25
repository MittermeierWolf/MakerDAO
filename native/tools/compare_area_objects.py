#!/usr/bin/env python3
"""Emit the same area-object lines as ``dao-area-objects``.

Validation harness, not runtime. It walks every ERF/RIM container, reads each
``.are`` entry in memory with the Python oracle and prints the area metadata,
object counts and a digest of every placed object and variable.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_area_objects.py <root> \
        > /tmp/objects_python.tsv
    native/build/dao-area-objects <root> > /tmp/objects_native.tsv
    diff /tmp/objects_native.tsv /tmp/objects_python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

from dao_port.area_objects import read_area_objects
from dao_port.gff3 import Struct3
from dao_port.placement import placement_matrix
from dao_port.resource_container import read_entry
from dao_port.resource_inventory import inspect_table

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF


class Hasher:
    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value ^= byte
            self.value = (self.value * FNV_PRIME) & MASK

    def u8(self, value: int) -> None:
        self.add(struct.pack("<B", value & 0xFF))

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def i64(self, value: int) -> None:
        self.add(struct.pack("<q", value))

    def f32(self, value: float) -> None:
        self.add(struct.pack("<f", value))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("latin-1")
        self.u32(len(data))
        self.add(data)


def hash_value(hasher: Hasher, value: object, active: set[int]) -> None:
    if value is None:
        hasher.add(b"n")
    elif isinstance(value, Struct3):
        hash_struct(hasher, value, active)
    elif isinstance(value, list):
        hasher.add(b"L")
        hasher.u32(len(value))
        for item in value:
            hash_struct(hasher, item, active)
    elif isinstance(value, dict):
        if "strings" in value:
            hasher.add(b"l")
            hasher.u32(value["total_size"])
            hasher.u32(value["string_ref"])
            hasher.u32(len(value["strings"]))
            for language in sorted(value["strings"]):
                hasher.u32(language)
                hasher.text(value["strings"][language])
        else:
            hasher.add(b"v")
            hasher.u32(value["offset"])
    elif isinstance(value, float):
        hasher.add(b"d")
        hasher.f64(value)
    elif isinstance(value, int):
        hasher.add(b"i")
        hasher.i64(value)
    elif isinstance(value, str):
        hasher.add(b"s")
        hasher.text(value)
    else:
        raise TypeError(f"unsupported value: {type(value)!r}")


def hash_struct(hasher: Hasher, value: Struct3, active: set[int]) -> None:
    if value.index in active:
        hasher.add(b"r")
        hasher.u32(value.index)
        return
    active.add(value.index)
    hasher.add(b"t")
    hasher.u32(value.type_id)
    hasher.u32(value.index)
    hasher.u32(len(value.fields))
    for label, entry in value.fields.items():
        hasher.text(label)
        hasher.u32(entry.type)
        hash_value(hasher, entry.value, active)
    active.discard(value.index)


def hash_optional_text(hasher: Hasher, value: str | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.text(value)


def hash_optional_boolean(hasher: Hasher, value: bool | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.u8(1 if value else 0)


def hash_optional_integer(hasher: Hasher, value: int | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.i64(value)


def digest(area) -> int:
    hasher = Hasher()
    hash_optional_text(hasher, area.tag)
    hash_optional_text(hasher, area.layout)
    hash_optional_text(hasher, area.music_preset)
    hash_optional_text(hasher, area.reverb_preset)
    hash_optional_boolean(hasher, area.no_teleport)
    hash_optional_integer(hasher, area.north)

    hasher.u32(len(area.objects))
    for item in area.objects:
        hasher.text(item.kind)
        hash_optional_text(hasher, item.template_resref)
        hash_optional_text(hasher, item.tag)
        for component in item.position:
            hasher.f64(component)
        for component in item.orientation:
            hasher.f64(component)
        for component in placement_matrix(item.position, item.orientation):
            hasher.f32(component)
        hash_optional_boolean(hasher, item.active)
        hash_optional_integer(hasher, item.initial_state)
        hash_optional_integer(hasher, item.room_id)
        hash_optional_text(hasher, item.sound)
        hash_optional_integer(hasher, item.group)
        hasher.u32(len(item.geometry))
        for point in item.geometry:
            for component in point:
                hasher.f64(component)

    hasher.u32(len(area.variables))
    active: set[int] = set()
    for variable in area.variables:
        hasher.text(variable.name)
        hasher.i64(variable.type)
        hash_value(hasher, variable.value, active)
    return hasher.value


def optional_text(value: str | None) -> str:
    return "-" if value is None else value


def optional_boolean(value: bool | None) -> str:
    return "-" if value is None else ("1" if value else "0")


def optional_integer(value: int | None) -> str:
    return "-" if value is None else str(value)


def line_for(container: str, entry: str, area) -> str:
    counts = area.counts
    fields = [
        container,
        entry,
        optional_text(area.tag),
        optional_text(area.layout),
        optional_text(area.music_preset),
        optional_text(area.reverb_preset),
        optional_boolean(area.no_teleport),
        optional_integer(area.north),
        str(counts.get("creature", 0)),
        str(counts.get("placeable", 0)),
        str(counts.get("trigger", 0)),
        str(counts.get("waypoint", 0)),
        str(counts.get("sound", 0)),
        str(counts.get("stage", 0)),
        str(len(area.objects)),
        str(len(area.variables)),
        f"{digest(area):016x}",
    ]
    return "\t".join(fields)


def iter_areas(root: Path):
    for path in sorted(root.rglob("*")):
        if path.suffix.lower() not in (".rim", ".erf") or not path.is_file():
            continue
        try:
            table = inspect_table(path, root)
        except (OSError, ValueError) as error:
            print(f"skipped container {path}: {error}", file=sys.stderr)
            continue
        if not table.supported:
            continue
        container = str(path.relative_to(root))
        for entry in table.entries:
            if entry.name.lower().endswith(".are"):
                yield container, path, entry


def entry_payload(path: Path, entry) -> bytes:
    """Read an entry and inflate it when the table marks a zlib payload."""

    data = read_entry(path, entry.name)
    is_zlib = len(data) >= 2 and data[0] == 0x78 and data[1] in (0x01, 0x9C, 0xDA)
    if (
        entry.unpacked_bytes is not None
        and entry.unpacked_bytes != entry.stored_bytes
        and is_zlib
    ):
        return zlib.decompress(data)
    return data


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Python oracle for dao-area-objects")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    lines: list[str] = []
    objects = 0
    variables = 0
    errors = 0
    for container, path, entry in iter_areas(root):
        try:
            area = read_area_objects(entry_payload(path, entry), path)
        except (OSError, ValueError, zlib.error) as error:
            errors += 1
            print(f"{container}:{entry.name}: {error}", file=sys.stderr)
            continue
        objects += len(area.objects)
        variables += len(area.variables)
        lines.append(line_for(container, entry.name, area))

    lines.sort()
    for line in lines:
        print(line)
    print(f"files\t{len(lines)}", file=sys.stderr)
    print(f"objects\t{objects}", file=sys.stderr)
    print(f"variables\t{variables}", file=sys.stderr)
    print(f"errors\t{errors}", file=sys.stderr)
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
