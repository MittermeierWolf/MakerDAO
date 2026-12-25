#!/usr/bin/env python3
"""Compute the same physics-probe digest as ``dao-physics-probe`` with the oracle.

``dao-physics-probe`` dumps the shape-level collision of one environment (the
static ``.opf`` actors plus the world-placed ``.phy`` models) as JSON, with a
FNV-1a64 digest that covers every mesh vertex. This script reproduces that
digest from the Python oracle readers, so the two can be compared without
needing byte-identical JSON formatting.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_physics_probe.py \\
        <root> --area lak401d
    native/build/dao-physics-probe <root> --area lak401d
"""

from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.area_collision import read_area_collision
from dao_port.collision_scene import read_collision_scene
from dao_port.resource_index import build_index

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF

DEFAULT_MAX_TRIANGLES = 4_000_000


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

    def f32(self, value: float) -> None:
        self.add(struct.pack("<f", float(value)))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)


def hash_pose(hasher: Hasher, pose: tuple[float, ...]) -> None:
    for component in pose:
        hasher.f64(component)


def hash_optional_number(hasher: Hasher, value: float | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.f64(value)


def hash_optional_integer(hasher: Hasher, value: int | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.i64(value)


def hash_optional_vector(hasher: Hasher, value: tuple[float, ...] | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        for component in value:
            hasher.f64(component)


def hash_f32_span(hasher: Hasher, values) -> None:
    hasher.u32(len(values))
    for value in values:
        hasher.f32(value)


def hash_u32_span(hasher: Hasher, values) -> None:
    hasher.u32(len(values))
    for value in values:
        hasher.u32(int(value))


def relative_to(path: str | Path, root: Path) -> str:
    return Path(path).relative_to(root).as_posix()


def hash_static_scene(hasher: Hasher, scene, relative_path: str) -> None:
    hasher.text(relative_path)

    hasher.u32(len(scene.meshes))
    for mesh_id in sorted(scene.meshes):
        mesh = scene.meshes[mesh_id]
        hasher.text(mesh_id)
        hash_f32_span(hasher, mesh.points)
        hasher.u32(len(mesh.triangles))
        for value in mesh.triangles:
            hasher.u32(int(value))

    hasher.u32(len(scene.actors))
    for actor in scene.actors:
        hasher.text(actor.actor_id)
        hasher.text(actor.name)
        hash_pose(hasher, actor.pose)
        hasher.u32(len(actor.meshes))
        for instance in actor.meshes:
            hasher.text(instance.mesh_id)
            hash_pose(hasher, instance.pose)
            hash_optional_integer(hasher, instance.group)
        hasher.u32(len(actor.primitives))
        for primitive in actor.primitives:
            hasher.text(primitive.kind)
            hasher.text(primitive.actor)
            hash_optional_integer(hasher, primitive.group)
            hash_pose(hasher, primitive.pose)
            hash_optional_number(hasher, primitive.radius)
            hash_optional_number(hasher, primitive.height)
            hash_optional_vector(hasher, primitive.dimensions)


def digest(collision, static_scene, root: Path) -> int:
    hasher = Hasher()
    hasher.text(collision.environment)
    hasher.u8(0 if collision.area is None else 1)
    if collision.area is not None:
        hasher.text(collision.area)

    hasher.u8(0 if static_scene is None else 1)
    if static_scene is not None:
        hash_static_scene(hasher, static_scene, relative_to(collision.static_path, root))

    hasher.u32(len(collision.models))
    for instance in collision.models:
        hasher.text(instance.room)
        hasher.text(instance.model)
        hasher.text(instance.entry)
        hasher.text(relative_to(instance.container, root))
        hash_pose(hasher, instance.collision.pose)
        hasher.u32(len(instance.collision.meshes))
        for mesh in instance.collision.meshes:
            hash_f32_span(hasher, mesh.vertices)
            hash_u32_span(hasher, mesh.triangles)
            hasher.u32(int(mesh.flags))
        hasher.u32(len(instance.collision.primitives))
        for primitive in instance.collision.primitives:
            hasher.text(primitive.kind)
            hash_pose(hasher, primitive.pose)
            hash_optional_number(hasher, primitive.radius)
            hash_optional_number(hasher, primitive.height)
            hash_optional_vector(hasher, primitive.dimensions)
        hash_optional_vector(hasher, instance.collision.bounds_min)
        hash_optional_vector(hasher, instance.collision.bounds_max)

    hasher.u32(len(collision.missing))
    for name in collision.missing:
        hasher.text(name)
    return hasher.value


def resolve_target(root: Path, target: str) -> Path:
    """Mirror ``dao-physics-probe``'s target resolution exactly."""
    path = Path(target)
    has_separator = "/" in target or "\\" in target
    if not has_separator and path.suffix == "" and not path.is_dir():
        environment = root / "packages" / "core" / "env" / target
        if environment.is_dir():
            return environment.resolve()
    if not path.is_absolute():
        under_root = root / path
        if under_root.exists():
            path = under_root
    return path.resolve()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--area", required=True, help="environment name, dir, .arl or .opf")
    parser.add_argument("--no-static", action="store_true", help="skip the .opf")
    parser.add_argument("--no-models", action="store_true", help="skip the .phy models")
    parser.add_argument("--max-triangles", type=int, default=DEFAULT_MAX_TRIANGLES)
    parser.add_argument(
        "--tool", type=Path, default=Path("native/build/dao-physics-probe")
    )
    args = parser.parse_args(argv)

    root = args.root.resolve()
    target = resolve_target(root, args.area)

    index = build_index(root)
    collision = read_area_collision(
        target,
        max_triangles=args.max_triangles,
        include_static=False,  # read the .opf below for the per-shape scene
        include_models=not args.no_models,
        root=root,
        index=index,
    )

    static_scene = None
    if not args.no_static and collision.static_path is not None:
        static_scene = read_collision_scene(collision.static_path, args.max_triangles)

    value = digest(collision, static_scene, root)
    expected = {
        "environment": collision.environment,
        "area": collision.area,
        "static_meshes": 0 if static_scene is None else len(static_scene.meshes),
        "static_actors": 0 if static_scene is None else len(static_scene.actors),
        "models": len(collision.models),
        "missing": len(collision.missing),
        "digest": f"{value:016x}",
    }
    command = [
        str(args.tool),
        str(root),
        "--area",
        args.area,
    ]
    if args.no_static:
        command.append("--no-static")
    if args.no_models:
        command.append("--no-models")
    command += ["--max-triangles", str(args.max_triangles)]
    completed = subprocess.run(command, capture_output=True, text=True)
    if completed.returncode != 0:
        print(f"native error: {completed.stderr.strip()[:400]}", file=sys.stderr)
        totals = Totals(oracle=1, native=0, native_errors=1)
        print(totals.format("physics_probe"), file=sys.stderr)
        return 1
    try:
        native = json.loads(completed.stdout)
    except json.JSONDecodeError as error:
        print(f"native error: invalid JSON: {error}", file=sys.stderr)
        totals = Totals(oracle=1, native=0, native_errors=1)
        print(totals.format("physics_probe"), file=sys.stderr)
        return 1
    static = native.get("static") or {}
    models = native.get("models") or {}
    actual = {
        "environment": native.get("environment"),
        "area": native.get("area"),
        "static_meshes": int(static.get("meshes", 0)),
        "static_actors": int(static.get("actors", 0)),
        "models": int(models.get("instances", 0)) if isinstance(models, dict) else len(models),
        "missing": len(native.get("missing", [])),
        "digest": str(native.get("digest", "")).strip(),
    }
    mismatched = 0 if actual == expected else 1
    if mismatched:
        print(f"DIFF native={actual} python={expected}", file=sys.stderr)
    totals = Totals(oracle=1, native=1, matched=1 - mismatched, mismatched=mismatched)
    print(totals.format("physics_probe"), file=sys.stderr)
    print(f"{expected['environment']}\t{expected['area'] or '-'}\t"
          f"{expected['static_meshes']}\t{expected['static_actors']}\t"
          f"{expected['models']}\t{expected['missing']}\t{expected['digest']}")
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
