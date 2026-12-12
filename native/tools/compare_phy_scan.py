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
import struct
import sys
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


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    lines: list[str] = []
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

    skipped: list[tuple[str, str]] = []
    for path in files:
        try:
            label = str(path.relative_to(root))
            line = line_for(label, path.read_bytes())
            if line is not None:
                lines.append(line)
        except (OSError, ValueError) as exc:
            skipped.append((str(path), f"{type(exc).__name__}: {exc}"))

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
                try:
                    # Only expected decode/IO failures are tolerated here: a broad
                    # ``except`` used to swallow a real bug in the digest (an
                    # AttributeError on every shape that carried a group), which
                    # quietly dropped every Addins entry and looked like a reader
                    # disagreement.
                    # Use the shared payload reader: ERF V2.0/V2.1 entries can be
                    # zlib-compressed too, and the local reader only inflated when
                    # an unpacked size was declared (V2.2), so compressed payloads
                    # silently fell out of the scan.
                    data = read_entry_payload(str(path), entry.name)
                    line = line_for(f"{relative}:{entry.name}", data)
                except (OSError, ValueError) as exc:
                    skipped.append((f"{relative}:{entry.name}", f"{type(exc).__name__}: {exc}"))
                    continue
                if line is not None:
                    lines.append(line)

    if skipped:
        sys.stderr.write(f"skipped {len(skipped)} payloads (expected decode/IO errors)\n")
        for label, reason in skipped[:5]:
            sys.stderr.write(f"  {label}: {reason}\n")

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
