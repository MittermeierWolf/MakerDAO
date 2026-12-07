#!/usr/bin/env python3
"""Compare native ``dao-skin`` digests with the Python skinning oracle.

Validation harness, not runtime. Each side loads a skinned model hierarchy
(``.mmh``) and its mesh (``.msh``), deforms the vertices at the bind pose and
under a fixed demo pose, and computes an FNV-1a 64 digest over the deformed
float32 positions; this script compares the digests keyed by ``(container,
entry)`` of the hierarchy.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_skinning.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from dao_port.mesh import read_msh_bytes
from dao_port.model import read_mmh_bytes, read_render_model, read_skeleton_bytes, read_skin_data
from dao_port.resource_manager import ResourceManager
from dao_port.skinning import deform, demo_pose_local, digest_deformed, node_world_poses


def python_digests(
    root: Path, limit: int | None
) -> tuple[dict[tuple[str, str], int], int, int, int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], int] = {}
    skipped = 0
    static = 0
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
            mmh_bytes = manager.read_resolution(resolution)
            skeleton = read_skeleton_bytes(mmh_bytes)
            hierarchy = read_mmh_bytes(mmh_bytes)
            if skeleton.bone_count == 0:
                static += 1
                continue
            if hierarchy.mesh_name == "":
                unresolved += 1
                continue
            mesh_resolution = manager.resolve(hierarchy.mesh_name)
            if mesh_resolution.winner is None or mesh_resolution.winner.version == "V2.2":
                unresolved += 1
                continue
            msh_bytes = manager.read_resolution(mesh_resolution)
            mesh = read_msh_bytes(msh_bytes)
            skin = read_skin_data(mesh)
            model = read_render_model(mmh_bytes, msh_bytes)
        except Exception:  # noqa: BLE001 - report as a mismatch count
            errors += 1
            continue
        bind = deform(model, skin, hierarchy, skeleton)
        demo_worlds = node_world_poses(skeleton, demo_pose_local(skeleton))
        demo = deform(model, skin, hierarchy, skeleton, demo_worlds)
        names = [submesh.name for submesh in model.submeshes]
        digests[(winner.container, winner.name)] = digest_deformed(names, bind, demo)
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, static, unresolved, errors


def native_digests(
    root: Path, tool: Path, limit: int | None
) -> dict[tuple[str, str], int]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode != 0 and "errors\t0" not in result.stderr:
        raise SystemExit(f"dao-skin scan failed:\n{result.stderr.strip()[:2000]}")
    digests: dict[tuple[str, str], int] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 7:
            continue
        container, entry, _, _, _, _, digest = parts
        digests[(container, entry)] = int(digest, 16)
    return digests


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native", type=Path, default=Path("native/build/dao-skin"), help="native skin tool"
    )
    parser.add_argument("--limit", type=int, default=200, help="compare at most this many models")
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    expected, skipped, static, unresolved, errors = python_digests(root, args.limit)
    actual = native_digests(root, args.native, args.limit)

    checks = 0
    failures = 0
    for key, digest in expected.items():
        checks += 1
        if key not in actual:
            failures += 1
            print(f"MISSING\t{key[0]}\t{key[1]}", file=sys.stderr)
            continue
        if actual[key] != digest:
            failures += 1
            print(
                f"DIFF\t{key[0]}\t{key[1]}\tpython={digest:016x}\tnative={actual[key]:016x}",
                file=sys.stderr,
            )

    print(f"models\t{len(expected)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"skipped_v22\t{skipped}", file=sys.stderr)
    print(f"static_models\t{static}", file=sys.stderr)
    print(f"unresolved_mesh\t{unresolved}", file=sys.stderr)
    print(f"python_errors\t{errors}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    return 0 if failures == 0 and errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
