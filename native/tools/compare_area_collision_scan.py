#!/usr/bin/env python3
"""Emit the same area collision lines as ``dao-area-collision-scan``.

Validation harness, not runtime. It walks every ``.arl`` of the installation,
assembles the static ``.opf`` collision and the world-placed ``.phy`` models
with the Python oracle, and prints one tab-separated line per environment.

The resource index is built once and shared by every area so the comparison
stays practical.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_area_collision_scan.py \
        <root> > /tmp/python.tsv
    native/build/dao-area-collision-scan <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import logging
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from dao_port.area_collision import AreaCollisionError, read_area_collision
from dao_port.index_cache import load_index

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

    def u64(self, value: int) -> None:
        self.add(struct.pack("<Q", value & 0xFFFFFFFFFFFFFFFF))

    def i64(self, value: int) -> None:
        self.add(struct.pack("<q", value))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)

    def f32(self, value: float) -> None:
        self.add(struct.pack("<f", float(value)))


def hash_optional_number(hasher: Hasher, value: float | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        hasher.f64(value)


def hash_optional_vector(hasher: Hasher, value: tuple[float, ...] | None) -> None:
    hasher.u8(0 if value is None else 1)
    if value is not None:
        for component in value:
            hasher.f64(component)


def hash_pose(hasher: Hasher, pose: tuple[float, ...]) -> None:
    for component in pose:
        hasher.f64(component)


def hash_soup(hasher: Hasher, soup) -> None:
    hasher.u32(len(soup.vertices))
    for value in soup.vertices:
        hasher.f32(value)
    hasher.u32(len(soup.triangles))
    for value in soup.triangles:
        hasher.u32(value)
    hasher.u32(len(soup.groups))
    for value in soup.groups:
        hasher.u32(value)
    hash_optional_vector(hasher, soup.bounds_min)
    hash_optional_vector(hasher, soup.bounds_max)


def relative_to(path: str | Path, root: Path) -> str:
    return Path(path).relative_to(root).as_posix()


def digest(collision, root: Path) -> int:
    hasher = Hasher()
    hasher.text(collision.environment)
    hasher.u8(0 if collision.area is None else 1)
    if collision.area is not None:
        hasher.text(collision.area)
    hasher.u8(0 if collision.static_path is None else 1)
    if collision.static_path is not None:
        hasher.text(relative_to(collision.static_path, root))

    static = collision.static
    static_triangles = 0 if static is None else static.triangle_count
    model_triangles = sum(instance.collision.triangle_count for instance in collision.models)
    model_names = {instance.model for instance in collision.models}

    hasher.u32(static_triangles)
    hasher.u32(len(collision.models))
    hasher.u32(len(model_names))
    hasher.u32(model_triangles)
    hasher.u32(collision.vertices)
    hasher.u32(collision.triangle_count)
    hasher.u32(collision.primitive_count)
    hasher.u32(collision.empty_instances)
    hash_optional_vector(hasher, collision.soup.bounds_min)
    hash_optional_vector(hasher, collision.soup.bounds_max)

    hasher.u32(len(collision.missing))
    for name in collision.missing:
        hasher.text(name)

    if static is not None:
        hasher.u8(1)
        hash_soup(hasher, static)
    else:
        hasher.u8(0)
    hasher.u8(1)
    hash_soup(hasher, collision.soup)

    hasher.u32(len(collision.models))
    for instance in collision.models:
        hasher.text(instance.room)
        hasher.text(instance.model)
        hasher.text(instance.entry)
        hasher.text(relative_to(instance.container, root))
        hash_pose(hasher, instance.collision.pose)
        hasher.u32(len(instance.collision.meshes))
        for mesh in instance.collision.meshes:
            hasher.u32(len(mesh.vertices))
            for value in mesh.vertices:
                hasher.f32(value)
            hasher.u32(len(mesh.triangles))
            for value in mesh.triangles:
                hasher.u32(value)
            hasher.u32(mesh.flags)
        hasher.u32(len(instance.collision.primitives))
        for primitive in instance.collision.primitives:
            hasher.text(primitive.kind)
            hash_pose(hasher, primitive.pose)
            hash_optional_number(hasher, primitive.radius)
            hash_optional_number(hasher, primitive.height)
            hash_optional_vector(hasher, primitive.dimensions)
        hash_optional_vector(hasher, instance.collision.bounds_min)
        hash_optional_vector(hasher, instance.collision.bounds_max)
    return hasher.value


def format_number(value: float) -> str:
    return "nan" if value != value else f"{value:.6f}"


def optional_vector(value: tuple[float, ...] | None) -> str:
    return "-" if value is None else " ".join(format_number(item) for item in value)


def line_for(relative: str, collision, root: Path) -> str:
    static = collision.static
    static_triangles = 0 if static is None else static.triangle_count
    model_triangles = sum(instance.collision.triangle_count for instance in collision.models)
    model_names = {instance.model for instance in collision.models}
    columns = [
        relative,
        collision.environment,
        "-" if collision.area is None else collision.area,
        "-" if collision.static_path is None else relative_to(collision.static_path, root),
        str(static_triangles),
        str(len(collision.models)),
        str(len(model_names)),
        str(model_triangles),
        str(collision.vertices),
        str(collision.triangle_count),
        str(collision.primitive_count),
        str(collision.empty_instances),
        optional_vector(collision.soup.bounds_min),
        optional_vector(collision.soup.bounds_max),
        str(len(collision.missing)),
        ",".join(collision.missing),
        f"{digest(collision, root):016x}",
    ]
    return "\t".join(columns)


_WORKER_ROOT: Path | None = None
_WORKER_INDEX = None
_WORKER_INCLUDE_STATIC = True
_WORKER_INCLUDE_MODELS = True


def _init_worker(root_text: str, include_static: bool, include_models: bool) -> None:
    global _WORKER_ROOT, _WORKER_INDEX, _WORKER_INCLUDE_STATIC, _WORKER_INCLUDE_MODELS
    logging.getLogger("dao_port").setLevel(logging.ERROR)
    _WORKER_ROOT = Path(root_text)
    index, _source = load_index(_WORKER_ROOT, use_cache=True)
    _WORKER_INDEX = index
    _WORKER_INCLUDE_STATIC = include_static
    _WORKER_INCLUDE_MODELS = include_models


def _scan_one(
    path: Path,
    root: Path,
    index,
    include_static: bool,
    include_models: bool,
) -> tuple[str, str | None, str | None, int, int]:
    relative = path.relative_to(root).as_posix()
    try:
        collision = read_area_collision(
            path,
            root=root,
            index=index,
            include_static=include_static,
            include_models=include_models,
        )
        return (
            relative,
            line_for(relative, collision, root),
            None,
            len(collision.models),
            collision.triangle_count,
        )
    except (AreaCollisionError, OSError, ValueError) as error:
        return relative, None, str(error), 0, 0


def _worker_scan_area(path_text: str):
    assert _WORKER_ROOT is not None
    return _scan_one(
        Path(path_text),
        _WORKER_ROOT,
        _WORKER_INDEX,
        _WORKER_INCLUDE_STATIC,
        _WORKER_INCLUDE_MODELS,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--target",
        type=Path,
        action="append",
        default=[],
        help="only scan this environment directory, .arl or .opf (repeatable)",
    )
    parser.add_argument("--no-static", action="store_true", help="skip the .opf")
    parser.add_argument("--no-models", action="store_true", help="skip the .phy models")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the full sweep (1 = sequential)",
    )
    args = parser.parse_args(argv)
    logging.getLogger("dao_port").setLevel(logging.ERROR)

    root = args.root.resolve()
    if args.target:
        paths = sorted(
            (target if target.is_absolute() else root / target).resolve()
            for target in args.target
        )
    else:
        paths = sorted(
            path
            for path in root.rglob("*")
            if path.is_file() and path.suffix.lower() == ".arl"
        )
    index, _source = load_index(root, use_cache=True)

    lines: list[str] = []
    errors = 0
    instances = 0
    triangles = 0
    include_static = not args.no_static
    include_models = not args.no_models

    def consume(results) -> None:
        nonlocal errors, instances, triangles
        for relative, line, error, instance_count, triangle_count in results:
            if error is not None:
                errors += 1
                print(f"{relative}: {error}", file=sys.stderr)
                continue
            assert line is not None
            instances += instance_count
            triangles += triangle_count
            lines.append(line)

    if args.workers <= 1 or len(paths) <= 1:
        consume(
            _scan_one(path, root, index, include_static, include_models)
            for path in paths
        )
    else:
        del index  # workers load the warmed on-disk index themselves
        worker_count = max(1, min(args.workers, len(paths)))
        with ProcessPoolExecutor(
            max_workers=worker_count,
            initializer=_init_worker,
            initargs=(str(root), include_static, include_models),
        ) as pool:
            consume(pool.map(_worker_scan_area, (str(path) for path in paths)))

    for line in sorted(lines):
        sys.stdout.write(line + "\n")
    print(f"files\t{len(paths)}", file=sys.stderr)
    print(f"read\t{len(lines)}", file=sys.stderr)
    print(f"instances\t{instances}", file=sys.stderr)
    print(f"triangles\t{triangles}", file=sys.stderr)
    print(f"errors\t{errors}", file=sys.stderr)
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
