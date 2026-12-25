#!/usr/bin/env python3
"""Compare native ``dao-model`` digests with the Python model assembly.

Validation harness, not runtime. Each side loads a model hierarchy (``.mmh``)
and its mesh (``.msh``), assembles the renderable geometry and computes an
FNV-1a 64 digest; this script compares the digests keyed by ``(container,
entry)`` of the hierarchy.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_model.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from parity_common import compare_keyed

from dao_port.model import read_mmh_bytes, read_render_model
from dao_port.resource_manager import ResourceManager


def python_digests(
    root: Path, limit: int | None
) -> tuple[dict[tuple[str, str], int], int, int, int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], int] = {}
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
            if hierarchy.mesh_name == "":
                empty += 1
                continue
            msh = manager.resolve(hierarchy.mesh_name)
            if msh.winner is None or msh.winner.version == "V2.2":
                unresolved += 1
                continue
            model = read_render_model(
                manager.read_resolution(resolution), manager.read_resolution(msh)
            )
        except (OSError, ValueError) as error:
            errors += 1
            print(f"python error {winner.name}: {error}", file=sys.stderr)
            continue
        digests[(winner.container, winner.name)] = model.digest
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, empty, unresolved, errors


def native_digests(
    root: Path, tool: Path, limit: int | None
) -> dict[tuple[str, str], int]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode != 0 and "errors\t0" not in result.stderr:
        raise SystemExit(f"dao-model scan failed:\n{result.stderr.strip()[:2000]}")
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
        "--native", type=Path, default=Path("native/build/dao-model"), help="native model tool"
    )
    parser.add_argument("--limit", type=int, default=200, help="compare at most this many models")
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    expected, skipped, empty, unresolved, errors = python_digests(root, args.limit)
    actual = native_digests(root, args.native, args.limit)

    totals = compare_keyed("model", expected, actual, oracle_errors=errors)
    print(f"models\t{totals.oracle}", file=sys.stderr)
    print(f"checks\t{totals.oracle}", file=sys.stderr)
    print(f"skipped_v22\t{skipped}", file=sys.stderr)
    print(f"empty_hierarchy\t{empty}", file=sys.stderr)
    print(f"unresolved_mesh\t{unresolved}", file=sys.stderr)
    print(f"python_errors\t{errors}", file=sys.stderr)
    print(f"failures\t{totals.mismatched + totals.only_oracle + totals.only_native}",
          file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
