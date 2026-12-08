#!/usr/bin/env python3
"""Compare native ``dao-assemble`` plan/sample digests with the Python oracle.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_assembly.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import subprocess
from pathlib import Path

from dao_port.cutscene_assembly import assemble, digest_samples
from dao_port.resource_manager import ResourceManager


def python_digests(root: Path, limit: int | None) -> tuple[dict[tuple[str, str], tuple[int, int]], int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], tuple[int, int]] = {}
    skipped = errors = 0
    for name in manager.list_extension(".cut"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            plan = assemble(root, winner.name)
        except Exception:  # noqa: BLE001 - counted as a python error
            errors += 1
            continue
        digests[(winner.container, winner.name)] = (plan.digest, digest_samples(plan, 0.5))
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, errors


def native_digests(root: Path, tool: Path, limit: int | None) -> dict[tuple[str, str], tuple[int, int]]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    digests: dict[tuple[str, str], tuple[int, int]] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 4:
            continue
        container, entry, plan, samples = parts
        digests[(container, entry)] = (int(plan, 16), int(samples, 16))
    if result.returncode != 0:
        raise SystemExit(f"dao-assemble scan failed:\n{result.stderr.strip()[:2000]}")
    return digests


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=None)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-assemble"))
    args = parser.parse_args()

    py, skipped, py_errors = python_digests(args.root, args.limit)
    native = native_digests(args.root, args.tool, args.limit)

    shared = py.keys() & native.keys()
    mismatches = [(key, py[key], native[key]) for key in sorted(shared) if py[key] != native[key]]
    only_py = py.keys() - native.keys()
    only_native = native.keys() - py.keys()

    print(f"checks\t{len(shared)}")
    print(f"mismatches\t{len(mismatches)}")
    print(f"only_python\t{len(only_py)}")
    print(f"only_native\t{len(only_native)}")
    print(f"skipped_v22\t{skipped}")
    print(f"python_errors\t{py_errors}")
    for key, a, b in mismatches[:10]:
        print(f"  mismatch {key[0]}::{key[1]}  py={a} native={b}")
    return 1 if (mismatches or only_py or only_native) else 0


if __name__ == "__main__":
    raise SystemExit(main())
