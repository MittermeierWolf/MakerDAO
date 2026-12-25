#!/usr/bin/env python3
"""Emit the same GFF3 digest as ``dao-area-scan`` for cross-validation.

This is a validation harness, not part of the runtime. It walks every ERF/RIM
container under the installation, reads each ``.are`` payload in memory,
inflates zlib-compressed entries, parses the payload with the Python oracle
(``dao_port.gff3``) and prints one tab-separated line per area. Running it next
to ``dao-area-scan`` and diffing the two outputs checks that the native reader
reproduces the oracle's tree, not just its counts.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_gff3_hash.py <root> \
        > /tmp/python.tsv
    native/build/dao-area-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

from dao_port.gff3 import Struct3, read_gff3_bytes
from dao_port.resource_container import read_entry
from dao_port.resource_inventory import inspect_table

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

KINDS = (
    "CreatureList",
    "PlaceableList",
    "TriggerList",
    "WaypointList",
    "SoundList",
    "StageList",
)


class Hasher:
    """FNV-1a 64-bit over the canonical encoding used by ``dao-area-scan``."""

    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value ^= byte
            self.value = (self.value * FNV_PRIME) & MASK

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def i64(self, value: int) -> None:
        self.add(struct.pack("<q", value))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("latin-1")
        self.u32(len(data))
        self.add(data)


def hash_value(hasher: Hasher, value: object, active: set[int]) -> None:
    if isinstance(value, Struct3):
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


def hash_file(file) -> int:
    hasher = Hasher()
    hasher.text(file.header.file_type)
    hasher.text(file.header.version)
    hasher.u32(file.struct_count)
    hash_struct(hasher, file.root, set())
    return hasher.value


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
        for entry in table.entries:
            if entry.name.lower().endswith(".are"):
                yield path, entry.name


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    skipped = 0
    emitted = 0
    for path, name in iter_areas(root):
        try:
            data = read_entry(path, name)
            if len(data) >= 2 and data[0] == 0x78 and data[1] in (0x01, 0x9C, 0xDA):
                data = zlib.decompress(data)
            file = read_gff3_bytes(data)
        except (OSError, ValueError, zlib.error) as error:
            skipped += 1
            print(f"skipped {path}:{name}: {error}", file=sys.stderr)
            continue
        emitted += 1
        counts = []
        for kind in KINDS:
            value = file.root.get(kind)
            counts.append(len(value) if isinstance(value, list) else 0)
        line = "\t".join(
            [
                str(path.relative_to(root)),
                name,
                str(file.struct_count),
                *(str(count) for count in counts),
                f"{hash_file(file):016x}",
            ]
        )
        sys.stdout.write(line + "\n")
    print(f"emitted\t{emitted}", file=sys.stderr)
    print(f"skipped\t{skipped}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
