#!/usr/bin/env python3
"""Emit the same ``.opf`` scan lines as ``dao-opf-scan``.

Validation harness, not runtime. It reads every loose ``.opf`` with the Python
oracle, builds the world-space triangle soup and prints one tab-separated line
per scene.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_opf_scan.py <root> \
        > /tmp/python.tsv
    native/build/dao-opf-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

from dao_port.collision_scene import build_triangle_soup, read_collision_scene
from dao_port.physics_scene import read_physics_scene

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

KIND_ORDER = [
    "triangle_mesh",
    "capsule",
    "box",
    "sphere",
    "convex_mesh",
    "height_field",
    "plane",
]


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

    def optional_number(self, value: float | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.f64(value)

    def optional_integer(self, value: int | None) -> None:
        self.u8(0 if value is None else 1)
        if value is not None:
            self.i64(value)

    def optional_fixed(self, values: tuple[float, ...] | None) -> None:
        self.u8(0 if values is None else 1)
        if values is not None:
            for value in values:
                self.f64(value)

    def optional_vector(self, values: tuple[float, ...] | None) -> None:
        self.u8(0 if values is None else 1)
        if values is not None:
            self.u32(len(values))
            for value in values:
                self.f64(value)

    def pose(self, values: tuple[float, ...]) -> None:
        for value in values:
            self.f64(value)


def digest(scene, collision, soup) -> int:
    hasher = Hasher()
    hasher.text(scene.collection_id)
    hasher.text(scene.sdk_version)
    hasher.text(scene.nxu_version)

    hasher.u32(len(scene.meshes))
    for mesh in scene.meshes:
        hasher.text(mesh.mesh_id)
        hasher.u32(mesh.vertices)
        hasher.u32(mesh.triangles)
        hasher.optional_fixed(mesh.bounds_min)
        hasher.optional_fixed(mesh.bounds_max)

    hasher.u32(len(scene.actors))
    for actor in scene.actors:
        hasher.text(actor.actor_id)
        hasher.text(actor.name)
        hasher.u8(1 if actor.has_body else 0)
        hasher.optional_vector(actor.global_pose)
        hasher.u32(len(actor.shapes))
        for shape in actor.shapes:
            hasher.text(shape.kind)
            hasher.text(shape.mesh_data)
            hasher.optional_vector(shape.local_pose)
            hasher.optional_integer(shape.group)
            hasher.optional_number(shape.radius)
            hasher.optional_number(shape.height)
            hasher.optional_vector(shape.dimensions)
            hasher.text(shape.name)

    hasher.u32(len(collision.meshes))
    for mesh_id in sorted(collision.meshes):
        mesh = collision.meshes[mesh_id]
        hasher.text(mesh_id)
        hasher.u32(len(mesh.points))
        for value in mesh.points:
            hasher.f64(float(value))
        hasher.u32(len(mesh.triangles))
        for value in mesh.triangles:
            hasher.u32(int(value))

    hasher.u32(len(collision.actors))
    for actor in collision.actors:
        hasher.text(actor.actor_id)
        hasher.text(actor.name)
        hasher.pose(actor.pose)
        hasher.u32(len(actor.meshes))
        for instance in actor.meshes:
            hasher.text(instance.mesh_id)
            hasher.pose(instance.pose)
            hasher.optional_integer(instance.group)
        hasher.u32(len(actor.primitives))
        for primitive in actor.primitives:
            hasher.text(primitive.kind)
            hasher.text(primitive.actor)
            hasher.optional_integer(primitive.group)
            hasher.pose(primitive.pose)
            hasher.optional_number(primitive.radius)
            hasher.optional_number(primitive.height)
            hasher.optional_fixed(primitive.dimensions)

    hasher.u32(len(soup.vertices))
    for value in soup.vertices:
        hasher.f64(float(value))
    hasher.u32(len(soup.triangles))
    for value in soup.triangles:
        hasher.u32(int(value))
    hasher.u32(len(soup.groups))
    for value in soup.groups:
        hasher.u32(int(value))
    hasher.optional_fixed(soup.bounds_min)
    hasher.optional_fixed(soup.bounds_max)
    return hasher.value


def bounds_text(values: tuple[float, ...] | None) -> str:
    if values is None:
        return "-"
    return " ".join(f"{value:.6f}" for value in values)


def line_for(label: str, path: Path) -> str:
    scene = read_physics_scene(path)
    collision = read_collision_scene(path)
    soup = build_triangle_soup(collision)

    kinds = {kind: 0 for kind in KIND_ORDER}
    body_actors = 0
    named_actors = 0
    vertices = 0
    triangles = 0
    for mesh in scene.meshes:
        vertices += mesh.vertices
        triangles += mesh.triangles
    for actor in scene.actors:
        body_actors += 1 if actor.has_body else 0
        named_actors += 1 if actor.name else 0
        for shape in actor.shapes:
            kinds[shape.kind] = kinds.get(shape.kind, 0) + 1

    columns = [
        label,
        scene.collection_id,
        scene.sdk_version,
        scene.nxu_version,
        str(len(scene.meshes)),
        str(vertices),
        str(triangles),
        str(len(scene.actors)),
        str(body_actors),
        str(named_actors),
    ]
    columns.extend(str(kinds[kind]) for kind in KIND_ORDER)
    columns.extend(
        [
            str(collision.instance_triangles),
            str(len(soup.vertices) // 3),
            str(soup.triangle_count),
            bounds_text(soup.bounds_min),
            bounds_text(soup.bounds_max),
            f"{digest(scene, collision, soup):016x}",
        ]
    )
    return "\t".join(columns)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    lines: list[str] = []
    skipped = 0
    for path in sorted(root.rglob("*.opf")):
        if not path.is_file():
            continue
        try:
            lines.append(line_for(str(path.relative_to(root)), path))
        except (OSError, ValueError) as error:
            skipped += 1
            print(f"skipped {path}: {error}", file=sys.stderr)

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"emitted\t{len(lines)}", file=sys.stderr)
    print(f"skipped\t{skipped}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
