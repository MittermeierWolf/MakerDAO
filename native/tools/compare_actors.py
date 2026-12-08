#!/usr/bin/env python3
"""Compare native actor binding digests against the Python oracle.

Runs ``dao-actors --scan --verbose`` once, then recomputes the same digest per
cutscene from ``dao_port.actor_binding`` and reports any mismatch.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from dao_port.actor_binding import bind_actors, binding_digest
from dao_port.appearance import AppearanceTable
from dao_port.body_parts import VariationTables
from dao_port.cutscene import read_cut_bytes
from dao_port.resource_manager import ResourceManager


def native_rows(binary: Path, root: Path, limit: int | None) -> dict[str, tuple[int, int, str]]:
    command = [str(binary), str(root), "--scan", "--verbose"]
    if limit:
        command += ["--limit", str(limit)]
    output = subprocess.run(command, capture_output=True, text=True, check=True)
    rows: dict[str, tuple[int, int, str]] = {}
    for line in output.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 5 or not parts[4].strip():
            continue
        _, name, slots, bound, digest = parts
        rows[name.lower()] = (int(slots), int(bound), digest.strip())
    return rows


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--binary", type=Path, default=Path("native/build/dao-actors"))
    parser.add_argument("--limit", type=int, default=None)
    args = parser.parse_args()

    rows = native_rows(args.binary, args.root, args.limit)
    manager = ResourceManager(args.root, use_cache=True)
    appearances = AppearanceTable(manager)
    variations = VariationTables(manager)

    checked = 0
    mismatches = 0
    for name, (slots, bound, native_digest) in sorted(rows.items()):
        resolution = manager.resolve(name)
        if resolution.winner is None:
            print(f"missing in oracle: {name}")
            mismatches += 1
            continue
        try:
            scene = read_cut_bytes(manager.read_resolution(resolution))
        except Exception as error:  # noqa: BLE001
            print(f"oracle cannot read {name}: {error}")
            mismatches += 1
            continue
        bindings = bind_actors(scene.actors, manager, appearances, None, variations)
        digest = f"{binding_digest(bindings):016x}"
        checked += 1
        if digest != native_digest or len(bindings) != slots:
            mismatches += 1
            if mismatches <= 5:
                print(f"mismatch {name}: native {native_digest}/{slots} oracle {digest}/{len(bindings)}")

    print(f"checked {checked}, mismatches {mismatches}")
    return 1 if mismatches else 0


if __name__ == "__main__":
    sys.exit(main())
