"""Compare C++ and Python resolution of placed props (``.utp`` -> appearance).

The C++ side dumps one ``PROP <tag> <appearance> <model>`` line per placeable it
resolves (``DAO_DUMP_PROPS=1 dao-area-view ... --props``); the Python oracle
walks the same area and must produce identical lines, in the same order.

Usage:
    python native/tools/compare_placeables.py "<install root>" [area ...]
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from collections import Counter
from pathlib import Path

from parity_common import Totals

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from dao_port.area_objects import read_area_objects  # noqa: E402
from dao_port.gff3 import read_gff3_bytes  # noqa: E402
from dao_port.placeables import PlaceableTable, appearance_of  # noqa: E402
from dao_port.resource_container import read_entry_payload  # noqa: E402
from dao_port.resource_manager import ResourceManager  # noqa: E402

DEFAULT_BINARY = Path("native/build/dao-area-view")
DEFAULT_AREAS = ("urn200ar_ruined_temple",)


def python_props(manager: ResourceManager, table: PlaceableTable, area: str) -> list[str]:
    resolution = manager.resolve(area if area.endswith(".are") else f"{area}.are")
    if resolution.winner is None:
        return []
    winner = resolution.winner
    payload = read_entry_payload(manager.root / winner.container, winner.name)
    objects = read_area_objects(payload)

    lines: list[str] = []
    for entry in objects.objects:
        if entry.kind != "placeable" or not entry.template_resref:
            continue
        template = manager.resolve(f"{entry.template_resref}.utp")
        if template.winner is None:
            continue
        utp = read_gff3_bytes(
            read_entry_payload(manager.root / template.winner.container, template.winner.name)
        )
        appearance = appearance_of(utp)
        row = table.lookup(appearance) if appearance is not None else None
        if row is None:
            continue
        lines.append(f"PROP {entry.tag or '-'} {appearance} {row.model}")
    return lines


def cpp_props(binary: Path, root: Path, area: str, limit: int) -> list[str]:
    environment = dict(os.environ, DAO_DUMP_PROPS="1")
    completed = subprocess.run(
        [
            str(binary),
            str(root),
            "--area",
            area,
            "--props",
            "--limit",
            str(limit),
            "--offscreen",
            os.devnull,
        ],
        capture_output=True,
        text=True,
        env=environment,
        check=False,
    )
    return [line for line in completed.stdout.splitlines() if line.startswith("PROP ")]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("areas", nargs="*", default=list(DEFAULT_AREAS))
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--limit", type=int, default=500)
    arguments = parser.parse_args(argv)

    manager = ResourceManager(str(arguments.root))
    table = PlaceableTable.from_manager(manager)

    checked = 0
    mismatched = 0
    oracle_rows = 0
    native_rows = 0
    matched_rows = 0
    only_oracle_total = 0
    only_native_total = 0
    for area in arguments.areas:
        expected = python_props(manager, table, area)
        actual = cpp_props(arguments.binary, arguments.root, area, arguments.limit)
        expected_counter = Counter(expected)
        actual_counter = Counter(actual)
        only_python = list((expected_counter - actual_counter).elements())
        only_cpp = list((actual_counter - expected_counter).elements())
        oracle_rows += len(expected)
        native_rows += len(actual)
        matched_rows += sum((expected_counter & actual_counter).values())
        only_oracle_total += len(only_python)
        only_native_total += len(only_cpp)
        checked += len(expected)
        mismatched += len(only_python) + len(only_cpp)
        status = "ok" if not only_python and not only_cpp else "MISMATCH"
        print(f"{area}: python {len(expected)} cpp {len(actual)} {status}")
        for line in only_python[:4]:
            print(f"  only python: {line}")
        for line in only_cpp[:4]:
            print(f"  only cpp:    {line}")

    totals = Totals(
        oracle=oracle_rows,
        native=native_rows,
        matched=matched_rows,
        mismatched=mismatched,
        only_oracle=only_oracle_total,
        only_native=only_native_total,
    )
    print(f"checked {checked}, mismatched {mismatched}")
    print(totals.format("placeables"), file=sys.stderr)
    return 0 if mismatched == 0 and totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
