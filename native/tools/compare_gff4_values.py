#!/usr/bin/env python3
"""Emit the same GFF4 value digest as ``dao-gff4-values``.

Validation harness, not runtime. It walks the installation, decodes GFF V4.0
values with the Python oracle using the same per-type ``include``/``skip``
selection as the runtime, and prints one tab-separated line per file. Diff the
output against ``dao-gff4-values`` to check the native value decoder.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_values.py <root> \
        > /tmp/python.tsv
    native/build/dao-gff4-values <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from dao_port.gff4 import Struct, read_gff4_selected_bytes
from dao_port.resource_inventory import inspect_table

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

EXTENSIONS = {".arl", ".cif", ".rml", ".gff", ".phy"}

VECTOR_TYPES = {"vector3f", "vector4f", "quaternionf", "color4f", "matrix4x4f"}

AREA_METADATA_LABELS = {
    3011,
    3012,
    3016,
    3020,
    3024,
    3025,
    3027,
    3122,
    3123,
    3124,
    3125,
    3126,
    3127,
    3128,
    3129,
    3134,
    3138,
    3139,
    3148,
    3149,
    3150,
    3152,
    3377,
    3802,
}

NAVI_BULK_LABELS = frozenset({3092, 3093, 3095, 3096, 3114, 3117, 3118, 3745})

ROOM_METADATA_LABELS = {4, 5, 3050, 3165, 3166, 3167, 3168, 3169, 3373, 3374}

MESH_BULK_LABELS = frozenset({6077})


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

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)


def to_i64(value: int) -> int:
    value &= MASK
    if value >= 1 << 63:
        value -= 1 << 64
    return value


def hash_value(hasher: Hasher, value: object, type_name: str) -> None:
    if value is None:
        hasher.u8(ord("n"))
    elif isinstance(value, Struct):
        hash_struct(hasher, value)
    elif isinstance(value, list):
        if (
            type_name in VECTOR_TYPES
            and len(value) in (3, 4, 16)
            and all(isinstance(item, float) for item in value)
        ):
            hasher.u8(ord("v"))
            hasher.u32(len(value))
            for item in value:
                hasher.f64(item)
        else:
            hasher.u8(ord("L"))
            hasher.u32(len(value))
            for item in value:
                hash_value(hasher, item, type_name)
    elif isinstance(value, dict):
        hasher.u8(ord("k"))
        hasher.u32(value["strref"])
        hasher.text(value["text"])
    elif isinstance(value, str):
        hasher.u8(ord("s"))
        hasher.text(value)
    elif isinstance(value, float):
        hasher.u8(ord("d"))
        hasher.f64(value)
    elif isinstance(value, int):
        hasher.u8(ord("i"))
        hasher.i64(to_i64(value))
    else:
        raise TypeError(f"unsupported value: {type(value)!r}")


def hash_struct(hasher: Hasher, structure: Struct) -> None:
    hasher.u8(ord("S"))
    hasher.u32(structure.template_index & 0xFFFFFFFF)
    hasher.u32(structure.label)
    hasher.u32(structure.position)
    hasher.u32(len(structure.fields))
    for field in structure.fields:
        hasher.u32(field.label)
        hasher.u32(field.type)
        hasher.u8(1 if field.is_list else 0)
        hasher.text(field.type_name)
        hash_value(hasher, field.value, field.type_name)


def count_value(value: object) -> tuple[int, int]:
    if isinstance(value, Struct):
        return count_struct(value)
    if isinstance(value, list):
        structs = 0
        fields = 0
        for item in value:
            item_structs, item_fields = count_value(item)
            structs += item_structs
            fields += item_fields
        return structs, fields
    return 0, 0


def count_struct(structure: Struct) -> tuple[int, int]:
    structs = 1
    fields = len(structure.fields)
    for field in structure.fields:
        item_structs, item_fields = count_value(field.value)
        structs += item_structs
        fields += item_fields
    return structs, fields


def selection(file_type: str) -> tuple[set[int] | None, frozenset[int]]:
    if file_type == "ARL ":
        return AREA_METADATA_LABELS, NAVI_BULK_LABELS
    if file_type == "RML ":
        return ROOM_METADATA_LABELS, frozenset()
    if file_type == "PHY ":
        return None, MESH_BULK_LABELS
    return None, frozenset()


def emit(lines: list[str], label: str, data: bytes) -> None:
    if len(data) < 16 or not data.startswith(b"GFF "):
        return
    file_type = data[12:16].decode("ascii", "replace")
    include, skip = selection(file_type)
    document = read_gff4_selected_bytes(data, include=include, skip=skip)
    structs, fields = count_struct(document.top_level)
    hasher = Hasher()
    hash_struct(hasher, document.top_level)
    lines.append(
        "\t".join(
            [
                label,
                document.header.file_type,
                str(structs),
                str(fields),
                f"{hasher.value:016x}",
            ]
        )
    )


def _scan_task(task: tuple) -> tuple[list[str], int, list[str]]:
    lines: list[str] = []
    skipped = 0
    messages: list[str] = []
    kind = task[0]
    if kind == "skip":
        return lines, 1, [task[1]]
    if kind == "file":
        _, label, path_text = task
        try:
            emit(lines, label, Path(path_text).read_bytes())
        except (OSError, ValueError, zlib.error) as error:
            skipped += 1
            messages.append(f"skipped {path_text}: {error}")
        return lines, skipped, messages
    _, container_text, relative, entries = task
    with Path(container_text).open("rb") as stream:
        for name, offset, stored_bytes in entries:
            try:
                stream.seek(offset)
                data = stream.read(stored_bytes)
                if len(data) >= 2 and data[0] == 0x78 and data[1] in (0x01, 0x9C, 0xDA):
                    data = zlib.decompress(data)
                emit(lines, f"{relative}:{name}", data)
            except (OSError, ValueError, zlib.error) as error:
                skipped += 1
                messages.append(f"skipped {relative}:{name}: {error}")
    return lines, skipped, messages


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the full sweep (1 = sequential)",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()

    tasks: list[tuple] = []
    files: list[Path] = []
    containers: list[Path] = []
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        suffix = path.suffix.lower()
        if suffix in (".rim", ".erf"):
            containers.append(path)
        elif suffix in EXTENSIONS:
            files.append(path)
    for path in files:
        tasks.append(("file", str(path.relative_to(root)), str(path)))
    for path in containers:
        try:
            table = inspect_table(path, root)
        except (OSError, ValueError) as error:
            tasks.append(("skip", f"skipped container {path}: {error}"))
            continue
        if not table.supported:
            continue
        relative = path.relative_to(root)
        selected = [
            (entry.name, entry.offset, entry.stored_bytes)
            for entry in table.entries
            if Path(entry.name).suffix.lower() in EXTENSIONS
        ]
        for index in range(0, len(selected), 64):
            tasks.append(
                ("container", str(path), str(relative), selected[index:index + 64])
            )

    lines: list[str] = []
    skipped = 0

    def consume(results) -> None:
        nonlocal skipped
        for result_lines, result_skipped, messages in results:
            lines.extend(result_lines)
            skipped += result_skipped
            for message in messages:
                print(message, file=sys.stderr)

    if args.workers <= 1 or len(tasks) <= 1:
        consume(map(_scan_task, tasks))
    else:
        worker_count = max(1, min(args.workers, len(tasks)))
        with ProcessPoolExecutor(max_workers=worker_count) as pool:
            consume(pool.map(_scan_task, tasks, chunksize=8))

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"emitted\t{len(lines)}", file=sys.stderr)
    print(f"skipped\t{skipped}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
