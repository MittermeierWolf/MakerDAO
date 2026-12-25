"""Compare the C++ navigation-grid reader with the Python oracle.

Runs ``dao-nav-dump`` (dimensions, base, normal, walkable count, FNV-1a digest)
and recomputes the same values from the ARL in Python.

Usage:
    python native/tools/compare_nav.py "<install root>" [arl ...]
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from dao_port.gff4 import read_gff4_bytes  # noqa: E402
from dao_port.nav_grid import parse_nav_grid  # noqa: E402

DEFAULT_BINARY = Path("native/build/dao-nav-dump")
DEFAULT_ARLS = ("packages/core/env/lak401d.arl",)


def python_values(root: Path, relative: str) -> dict[str, object] | None:
    data = (root / relative).read_bytes()
    document = read_gff4_bytes(data, max_elements=5_000_000)
    wrapper = document.top_level.get(3020)
    if wrapper is None:
        return None  # area without navigation (e.g. cinematic-only layouts)
    grid_field = wrapper.value.get(3110)
    if grid_field is None:
        return None
    grid = parse_nav_grid(grid_field.value)
    return {
        "columns": grid.columns,
        "rows": grid.rows,
        "cell": round(grid.cell_size, 4),
        "clearance": round(grid.clearance, 4),
        "base": tuple(round(v, 4) for v in grid.base_position),
        "normal": tuple(round(v, 2) for v in grid.normal),
        "walkable": grid.walkable_count(),
        "digest": f"{grid.digest():016x}",
    }


def cpp_values(binary: Path, root: Path, relative: str) -> dict[str, object] | None:
    completed = subprocess.run(
        [str(binary), str(root), relative], capture_output=True, text=True, check=False
    )
    if completed.returncode != 0:
        if "no navigation wrapper" in completed.stderr or "no area grid" in completed.stderr:
            return None
        raise SystemExit(f"dao-nav-dump failed: {completed.stderr.strip()}")
    text = completed.stdout
    nav = re.search(r"columns (\d+) rows (\d+) cell ([\d.]+) clearance ([\d.]+)", text)
    base = re.search(r"base ([\d.-]+) ([\d.-]+) ([\d.-]+) normal ([\d.-]+) ([\d.-]+) ([\d.-]+)", text)
    tail = re.search(r"walkable (\d+) digest ([0-9a-f]+)", text)
    if nav is None or base is None or tail is None:
        raise SystemExit(f"unexpected dao-nav-dump output:\n{text}")
    return {
        "columns": int(nav.group(1)),
        "rows": int(nav.group(2)),
        "cell": round(float(nav.group(3)), 4),
        "clearance": round(float(nav.group(4)), 4),
        "base": tuple(round(float(base.group(i)), 4) for i in (1, 2, 3)),
        "normal": tuple(round(float(base.group(i)), 2) for i in (4, 5, 6)),
        "walkable": int(tail.group(1)),
        "digest": tail.group(2),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("arls", nargs="*", default=list(DEFAULT_ARLS))
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    arguments = parser.parse_args(argv)

    mismatched = 0
    skipped = 0
    compared = 0
    for relative in arguments.arls:
        try:
            expected = python_values(arguments.root, relative)
            actual = cpp_values(arguments.binary, arguments.root, relative)
        except (OSError, ValueError) as error:
            print(f"{relative}: ERROR {error}")
            mismatched += 1
            continue
        if expected is None and actual is None:
            print(f"{relative}: skipped (no navigation grid)")
            skipped += 1
            continue
        if expected is None or actual is None:
            print(f"{relative}: MISMATCH python {expected} cpp {actual}")
            mismatched += 1
            continue
        compared += 1
        differing = {key: (expected[key], actual[key])
                     for key in expected
                     if expected[key] != actual[key]}
        status = "ok" if not differing else "MISMATCH"
        print(f"{relative}: {status} cells {expected['columns']}x{expected['rows']} "
              f"walkable {expected['walkable']} digest {expected['digest']}")
        for key, (mine, theirs) in differing.items():
            print(f"  {key}: python {mine} cpp {theirs}")
        mismatched += 1 if differing else 0

    attempted = len(arguments.arls) - skipped
    totals = Totals(
        oracle=attempted,
        native=attempted,
        matched=compared - min(compared, mismatched),
        mismatched=mismatched,
    )
    print(f"checked {len(arguments.arls)}, mismatched {mismatched}")
    print(totals.format("nav"), file=sys.stderr)
    return 0 if mismatched == 0 and totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
