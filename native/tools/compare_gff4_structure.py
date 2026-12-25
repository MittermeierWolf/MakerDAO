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
import os
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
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
