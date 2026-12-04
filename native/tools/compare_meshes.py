#!/usr/bin/env python3
"""Compare native ``dao-mesh`` digests with the Python mesh reader.

Validation harness, not runtime. The Python oracle decodes every readable
``.msh`` winner (skipping protected V2.2 payloads) and computes an FNV-1a 64
digest of the canonical stream. The native tool does the same through
``dao::world::parse_msh``; this script compares the digests keyed by
``(container, entry)``.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_meshes.py "<root>"
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from dao_port.mesh import read_msh_bytes
from dao_port.resource_manager import ResourceManager


def python_digests(
    root: Path, limit: int | None
) -> tuple[dict[tuple[str, str], tuple[str, int]], int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], tuple[str, int]] = {}
    skipped = 0
    errors = 0
    for name in manager.list_extension(".msh"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            mesh = read_msh_bytes(manager.read_resolution(resolution))
        except Exception:  # noqa: BLE001 - report as a mismatch count
            errors += 1
            continue
        digests[(winner.container, winner.name)] = (mesh.name, mesh.digest)
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, errors


def native_digests(
    root: Path, tool: Path, limit: int | None
) -> tuple[dict[tuple[str, str], tuple[str, int]], int]:
    result = subprocess.run(
        [str(tool), str(root), "--scan", "-v"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0 and "errors\t0" not in result.stderr:
        raise SystemExit(f"dao-mesh scan failed:\n{result.stderr.strip()[:2000]}")
    digests: dict[tuple[str, str], tuple[str, int]] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 5:
            continue
        container, entry, mesh_name, chunks, digest = parts
        if chunks == "":
            continue
        digests[(container, entry)] = (mesh_name, int(digest, 16))
        if limit is not None and len(digests) >= limit:
            break
    return digests, len(digests)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native",
        type=Path,
        default=Path("native/build/dao-mesh"),
        help="native mesh tool",
    )
    parser.add_argument(
        "--limit",
        type=int,
        default=None,
        help="compare at most this many readable meshes",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    expected, skipped, errors = python_digests(root, args.limit)
    actual, _ = native_digests(root, args.native, args.limit)

    checks = 0
    failures = 0
    for key, (mesh_name, digest) in expected.items():
        checks += 1
        if key not in actual:
            failures += 1
            print(f"MISSING\t{key[0]}\t{key[1]}", file=sys.stderr)
            continue
        native_name, native_value = actual[key]
        if native_name != mesh_name or native_value != digest:
            failures += 1
            print(
                f"DIFF\t{key[0]}\t{key[1]}\t"
                f"python={mesh_name}:{digest:016x}\t"
                f"native={native_name}:{native_value:016x}",
                file=sys.stderr,
            )

    print(f"meshes\t{len(expected)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"skipped_v22\t{skipped}", file=sys.stderr)
    print(f"python_errors\t{errors}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    return 0 if failures == 0 and errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
