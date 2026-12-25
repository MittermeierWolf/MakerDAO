#!/usr/bin/env python3
"""Compare native ``dao-dialog`` digests with the Python ``.dlg`` oracle.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_dialog.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from parity_common import compare_keyed

from dao_port.dialog import digest as dlg_digest
from dao_port.dialog import read_dlg_bytes
from dao_port.resource_manager import ResourceManager


def python_digests(root: Path, limit: int | None) -> tuple[dict[tuple[str, str], int], int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], int] = {}
    skipped = errors = 0
    for name in manager.list_extension(".dlg"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            dialog = read_dlg_bytes(manager.read_resolution(resolution))
        except (OSError, ValueError) as error:
            errors += 1
            print(f"python error {winner.name}: {error}", file=sys.stderr)
            continue
        digests[(winner.container, winner.name)] = dlg_digest(dialog)
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, errors


def native_digests(root: Path, tool: Path, limit: int | None) -> dict[tuple[str, str], int]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    digests: dict[tuple[str, str], int] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 4:
            continue
        container, entry, _lines, digest = parts
        digests[(container, entry)] = int(digest, 16)
    if result.returncode != 0:
        raise SystemExit(f"dao-dialog scan failed:\n{result.stderr.strip()[:2000]}")
    return digests


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=None)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-dialog"))
    args = parser.parse_args()

    py, skipped, py_errors = python_digests(args.root, args.limit)
    native = native_digests(args.root, args.tool, args.limit)

    totals = compare_keyed("dialog", py, native, oracle_errors=py_errors)
    print(f"checks\t{totals.oracle}")
    print(f"mismatches\t{totals.mismatched}")
    print(f"only_python\t{totals.only_oracle}")
    print(f"only_native\t{totals.only_native}")
    print(f"skipped_v22\t{skipped}")
    print(f"python_errors\t{py_errors}")
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
