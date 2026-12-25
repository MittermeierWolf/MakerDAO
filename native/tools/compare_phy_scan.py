#!/usr/bin/env python3
"""Emit the same ``.phy`` scan lines as ``dao-phy-scan``.

Validation harness, not runtime. It uses the Python oracle with the same
container payload rules as the native scanner and prints one tab-separated line
per readable ``.phy`` payload.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_phy_scan.py <root> \
        > /tmp/python.tsv
    native/build/dao-phy-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from dao_port.phy_scene import PhyScene, read_phy_bytes
from dao_port.resource_container import read_entry_payload
from dao_port.resource_inventory import inspect_table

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

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)

    def optional_number(self, value: float | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.f64(value)

    def optional_fixed(self, values: tuple[float, ...] | None) -> None:
        self.u8(0 if values is None else 1)
        if values is not None:
            for value in values:
                self.f64(value)


def digest(scene: PhyScene) -> int:
    hasher = Hasher()
    hasher.text(scene.name)
    hasher.u32(len(scene.shapes))
    for shape in scene.shapes:
        hasher.text(shape.kind)
        hasher.text(shape.name)
        hasher.optional_fixed(shape.rotation)
        hasher.optional_fixed(shape.position)
        hasher.optional_number(shape.parameter)
        hasher.optional_number(shape.radius)
        hasher.optional_number(shape.height)
        hasher.optional_fixed(shape.dimensions)
        hasher.u8(0 if shape.mesh is None else 1)
        if shape.mesh is not None:
            mesh = shape.mesh
            hasher.u32(mesh.flags)
            hasher.f64(float(mesh.scale))
            hasher.u32(mesh.vertex_count)
            hasher.u32(mesh.triangle_count)
            for value in mesh.vertices:
                hasher.f64(float(value))
            for value in mesh.triangles:
                hasher.u32(int(value))
    return hasher.value


def attrs_digest(scene) -> int:
    """Digest of the semantic fields the geometry digest does not cover."""
    hasher = Hasher()
    if scene.volume is None:
        hasher.u8(0)
    else:
        hasher.u8(1)
        hasher.f64(float(scene.volume))
    hasher.u32(len(scene.shapes))
    for shape in scene.shapes:
        if shape.group is None:
            hasher.u8(0)
        else:
            hasher.u8(1)
            # The hasher has no 64-bit write, so the value goes as two halves; the
            # native side does exactly the same.
            group = int(shape.group) & 0xFFFFFFFFFFFFFFFF
            hasher.u32(group & 0xFFFFFFFF)
            hasher.u32((group >> 32) & 0xFFFFFFFF)
        hasher.u32(int(shape.collision_mask) & 0xFFFFFFFF)
        hasher.u8(1 if shape.allow_emitter_spawn else 0)
        hasher.u8(1 if shape.fadeable else 0)
        material = (shape.material or "").encode("utf-8")
        hasher.u32(len(material))
        hasher.add(material)
    return hasher.value


def line_for(label: str, data: bytes) -> str | None:
    if len(data) < 16 or not data.startswith(b"GFF "):
        return None
    scene = read_phy_bytes(data, label, warn=False)
    counts = {"sphere": 0, "box": 0, "capsule": 0, "mesh": 0}
    for shape in scene.shapes:
        counts[shape.kind] = counts.get(shape.kind, 0) + 1
    return "\t".join(
        [
            label,
            scene.name,
            str(len(scene.shapes)),
            str(len(scene.mesh_shapes)),
            str(scene.vertex_count),
            str(scene.triangle_count),
            str(counts["sphere"]),
            str(counts["box"]),
            str(counts["capsule"]),
            str(counts["mesh"]),
            f"{digest(scene):016x}",
            f"{attrs_digest(scene):016x}",
        ]
    )


def _scan_task(task: tuple) -> tuple[str | None, tuple[str, str] | None]:
    if task[0] == "file":
        _, label, path_text = task
        try:
            return line_for(label, Path(path_text).read_bytes()), None
        except (OSError, ValueError) as exc:
            return None, (path_text, f"{type(exc).__name__}: {exc}")
    _, label, container_text, entry_name = task
    try:
        data = read_entry_payload(container_text, entry_name)
        return line_for(label, data), None
    except (OSError, ValueError) as exc:
        return None, (label, f"{type(exc).__name__}: {exc}")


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

    files: list[Path] = []
    containers: list[Path] = []
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        suffix = path.suffix.lower()
        if suffix in (".rim", ".erf"):
            containers.append(path)
        elif suffix == ".phy":
            files.append(path)

    tasks: list[tuple] = []
    for path in files:
        tasks.append(("file", str(path.relative_to(root)), str(path)))
    for path in containers:
        try:
            table = inspect_table(path, root)
        except (OSError, ValueError):
            continue
        if not table.supported:
            continue
        relative = path.relative_to(root)
        try:
            stream = path.open("rb")
        except OSError:
            continue
        with stream:
            for entry in table.entries:
                if not entry.name.lower().endswith(".phy"):
                    continue
                tasks.append(("entry", f"{relative}:{entry.name}", str(path), entry.name))

    lines: list[str] = []
    skipped: list[tuple[str, str]] = []

    def consume(results) -> None:
        for line, error in results:
            if line is not None:
                lines.append(line)
            if error is not None:
                skipped.append(error)

    if args.workers <= 1 or len(tasks) <= 1:
        consume(map(_scan_task, tasks))
    else:
        worker_count = max(1, min(args.workers, len(tasks)))
        with ProcessPoolExecutor(max_workers=worker_count) as pool:
            consume(pool.map(_scan_task, tasks, chunksize=16))

    if skipped:
        sys.stderr.write(f"skipped {len(skipped)} payloads (expected decode/IO errors)\n")
        for label, reason in skipped[:5]:
            sys.stderr.write(f"  {label}: {reason}\n")

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
