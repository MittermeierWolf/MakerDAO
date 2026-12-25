#!/usr/bin/env python3
"""Compare native actor binding digests against the Python oracle.

Runs ``dao-actors --scan --verbose`` once, then recomputes the same digest per
cutscene from ``dao_port.actor_binding`` and compares both keyed result sets.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from parity_common import compare_keyed

from dao_port.actor_binding import bind_actors, binding_digest
from dao_port.appearance import AppearanceTable
from dao_port.body_parts import VariationTables
from dao_port.cutscene import read_cut_bytes
from dao_port.resource_manager import ResourceManager


def native_rows(
    binary: Path, root: Path, limit: int | None
) -> dict[tuple[str, str], tuple[int, int, str]]:
    command = [str(binary), str(root), "--scan", "--verbose"]
    if limit:
        command += ["--limit", str(limit)]
    output = subprocess.run(command, capture_output=True, text=True, check=True)
    rows: dict[tuple[str, str], tuple[int, int, str]] = {}
    for line in output.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 5 or not parts[4].strip():
            continue
        container, name, slots, bound, digest = parts
        rows[(container, name.lower())] = (int(slots), int(bound), digest.strip())
    return rows


def oracle_rows(
    manager: ResourceManager,
    appearances: AppearanceTable,
    variations: VariationTables,
    limit: int | None,
) -> tuple[dict[tuple[str, str], tuple[int, int, str]], int]:
    rows: dict[tuple[str, str], tuple[int, int, str]] = {}
    errors = 0
    for name in manager.list_extension(".cut"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            continue
        try:
            scene = read_cut_bytes(manager.read_resolution(resolution))
        except (OSError, ValueError) as error:
            errors += 1
            print(f"python error {winner.name}: {error}", file=sys.stderr)
            continue
        bindings = bind_actors(scene.actors, manager, appearances, None, variations)
        bound = sum(1 for binding in bindings if binding.bound)
        rows[(winner.container, winner.name.lower())] = (
            len(bindings),
            bound,
            f"{binding_digest(bindings):016x}",
        )
        if limit is not None and len(rows) >= limit:
            break
    return rows, errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--binary", type=Path, default=Path("native/build/dao-actors"))
    parser.add_argument("--limit", type=int, default=None)
    args = parser.parse_args()

    native = native_rows(args.binary, args.root, args.limit)
    manager = ResourceManager(args.root, use_cache=True)
    appearances = AppearanceTable(manager)
    variations = VariationTables(manager)
    oracle, oracle_errors = oracle_rows(manager, appearances, variations, args.limit)

    totals = compare_keyed(
        "actors",
        oracle,
        native,
        format_key=lambda key: f"{key[0]}::{key[1]}",
        oracle_errors=oracle_errors,
    )
    print(f"checked {totals.matched + totals.mismatched}, "
          f"mismatches {totals.mismatched + totals.only_oracle + totals.only_native}")
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    sys.exit(main())
