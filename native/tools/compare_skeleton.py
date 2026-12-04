#!/usr/bin/env python3
"""Compare native ``dao-skeleton`` digests with the Python skeleton/skin reader.

Validation harness, not runtime. Each side loads a model hierarchy (``.mmh``)
and its mesh (``.msh``), extracts the skeleton (node tree) and the per-vertex
blend weights/indices, and computes FNV-1a 64 digests; this script compares
them keyed by ``(container, entry)``.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_skeleton.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from dao_port.mesh import read_msh_bytes
from dao_port.model import read_mmh_bytes, read_skeleton_bytes, read_skin_data
from dao_port.resource_manager import ResourceManager


def python_digests(
    root: Path, limit: int | None
) -> tuple[dict[tuple[str, str], tuple[int, int]], int, int, int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], tuple[int, int]] = {}
    skipped = 0
    empty = 0
    unresolved = 0
    errors = 0
    for name in manager.list_extension(".mmh"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            hierarchy = read_mmh_bytes(manager.read_resolution(resolution))
            skeleton = read_skeleton_bytes(manager.read_resolution(resolution))
            if hierarchy.mesh_name == "":
                empty += 1
                continue
            msh = manager.resolve(hierarchy.mesh_name)
            if msh.winner is None or msh.winner.version == "V2.2":
                unresolved += 1
                continue
            mesh = read_msh_bytes(manager.read_resolution(msh))
            skin = read_skin_data(mesh)
        except Exception:  # noqa: BLE001 - report as a mismatch count
            errors += 1
            continue
        digests[(winner.container, winner.name)] = (skeleton.digest, skin.digest)
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, empty, unresolved, errors


def native_digests(
    root: Path, tool: Path, limit: int | None
) -> dict[tuple[str, str], tuple[int, int]]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode != 0 and "errors\t0" not in result.stderr:
        raise SystemExit(f"dao-skeleton scan failed:\n{result.stderr.strip()[:2000]}")
    digests: dict[tuple[str, str], tuple[int, int]] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 6:
            continue
        container, entry, _, _, skeleton, skin = parts
        digests[(container, entry)] = (int(skeleton, 16), int(skin, 16))
    return digests


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native", type=Path, default=Path("native/build/dao-skeleton"), help="native tool"
    )
    parser.add_argument("--limit", type=int, default=200, help="compare at most this many models")
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    expected, skipped, empty, unresolved, errors = python_digests(root, args.limit)
    actual = native_digests(root, args.native, args.limit)

    checks = 0
    failures = 0
    for key, (skeleton, skin) in expected.items():
        checks += 1
        if key not in actual:
            failures += 1
            print(f"MISSING\t{key[0]}\t{key[1]}", file=sys.stderr)
            continue
        actual_skeleton, actual_skin = actual[key]
        if actual_skeleton != skeleton or actual_skin != skin:
            failures += 1
            print(
                f"DIFF\t{key[0]}\t{key[1]}\t"
                f"python={skeleton:016x}/{skin:016x}\t"
                f"native={actual_skeleton:016x}/{actual_skin:016x}",
                file=sys.stderr,
            )

    print(f"models\t{len(expected)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"skipped_v22\t{skipped}", file=sys.stderr)
    print(f"empty_hierarchy\t{empty}", file=sys.stderr)
    print(f"unresolved_mesh\t{unresolved}", file=sys.stderr)
    print(f"python_errors\t{errors}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    return 0 if failures == 0 and errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
