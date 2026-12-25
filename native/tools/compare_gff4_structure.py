#!/usr/bin/env python3
"""Emit the same GFF4 structure digest as ``dao-gff4-scan``.

Validation harness, not runtime. It walks the installation, parses every GFF
V4.0 file (top-level ``.arl``/``.cif`` and ``.rml``/``.gff`` entries inside
ERF/RIM containers) with the Python oracle and prints one tab-separated line
per file. Diff the output against ``dao-gff4-scan`` to check the native header,
template and field-declaration reader.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_structure.py <root> \
        > /tmp/python.tsv
    native/build/dao-gff4-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

from dao_port.gff4 import read_gff4_structure_bytes
from dao_port.resource_inventory import inspect_table

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

EXTENSIONS = {".arl", ".cif", ".rml", ".gff", ".phy"}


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

    def text(self, value: str) -> None:
        data = value.encode("ascii")
        self.u32(len(data))
        self.add(data)


def hash_tag(hasher: Hasher, tag: str | None) -> None:
    if tag is None:
        hasher.u8(0)
    else:
        hasher.u8(1)
        hasher.text(tag)


def digest(header, templates) -> int:
    hasher = Hasher()
    hasher.text(header.signature)
    hasher.text(header.platform)
    hasher.text(header.file_type)
    hasher.text(header.type_version)
    hasher.u32(header.struct_count)
    hasher.u32(header.data_offset)
    hasher.u32(len(templates))
    for template in templates:
        hasher.u32(template.index)
        hasher.u32(template.label)
        hash_tag(hasher, template.label_tag)
        hasher.u32(template.size)
        hasher.u32(len(template.fields))
        for field in template.fields:
            hasher.u32(field.label)
            hasher.u32(field.type)
            hasher.u32(field.flags)
            hasher.u32(field.offset)
            hash_tag(hasher, field.label_tag)
    return hasher.value


def total_fields(templates) -> int:
    return sum(len(template.fields) for template in templates)


def emit(lines: list[str], label: str, data: bytes) -> None:
    if not data.startswith(b"GFF "):
        return
    header, templates = read_gff4_structure_bytes(data)
    lines.append(
        "\t".join(
            [
                label,
                header.file_type,
                header.signature,
                str(header.struct_count),
                str(total_fields(templates)),
                f"{digest(header, templates):016x}",
            ]
        )
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    lines: list[str] = []
    skipped = 0
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        suffix = path.suffix.lower()
        if suffix in EXTENSIONS:
            try:
                emit(lines, str(path.relative_to(root)), path.read_bytes())
            except (OSError, ValueError, zlib.error) as error:
                skipped += 1
                print(f"skipped {path}: {error}", file=sys.stderr)
        if suffix not in (".rim", ".erf"):
            continue
        try:
            table = inspect_table(path, root)
        except (OSError, ValueError) as error:
            skipped += 1
            print(f"skipped container {path}: {error}", file=sys.stderr)
            continue
        if not table.supported:
            continue
        relative = path.relative_to(root)
        with path.open("rb") as stream:
            for entry in table.entries:
                if Path(entry.name).suffix.lower() not in EXTENSIONS:
                    continue
                try:
                    stream.seek(entry.offset)
                    data = stream.read(entry.stored_bytes)
                    if len(data) >= 2 and data[0] == 0x78 and data[1] in (0x01, 0x9C, 0xDA):
                        data = zlib.decompress(data)
                    emit(lines, f"{relative}:{entry.name}", data)
                except (OSError, ValueError, zlib.error) as error:
                    skipped += 1
                    print(f"skipped {relative}:{entry.name}: {error}", file=sys.stderr)

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"emitted\t{len(lines)}", file=sys.stderr)
    print(f"skipped\t{skipped}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
