#!/usr/bin/env python3
"""Compare native ``dao-plot-table`` with the Python PLTS plot-table oracle.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_plot_table.py "<root>"
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.plot_table import PlotTable
from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-plot-table"))
    args = parser.parse_args()

    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    manager = ResourceManager(args.root, use_cache=True)
    table = PlotTable.load(manager)
    python_lines = table.canonical_lines()

    result = subprocess.run(
        [str(args.tool), str(args.root)], check=False, capture_output=True, text=True
    )
    if result.returncode != 0:
        print(f"native tool failed: {result.stderr.strip()[:2000]}")
        return 1
    native_lines = result.stdout.splitlines()

    python_set = set(python_lines)
    native_set = set(native_lines)
    only_python = python_set - native_set
    only_native = native_set - python_set
    print(f"python_plots\t{len(python_lines)}")
    print(f"native_plots\t{len(native_lines)}")
    print(f"python_resources\t{table.parsed_resources}")
    print(f"python_skipped_protected\t{table.skipped_protected}")
    print(f"python_failed\t{table.failed_resources}")
    print(f"only_python\t{len(only_python)}")
    print(f"only_native\t{len(only_native)}")
    summary = result.stderr.strip().replace("\t", " ")
    print(f"native_summary\t{summary}")
    for line in sorted(only_python)[:5]:
        print(f"  python only: {line[:200]}")
    for line in sorted(only_native)[:5]:
        print(f"  native only: {line[:200]}")

    # The summary line is also a hard assertion: counts must agree.
    expected = (
        f"plots {len(table.entries)} resources {table.parsed_resources} "
        f"skipped {table.skipped_resources} protected {table.skipped_protected} "
        f"failed {table.failed_resources}"
    )
    summary_ok = summary == expected
    if not summary_ok:
        print(f"summary_mismatch\tpython='{expected}' native='{summary}'")
    matched = sum(1 for left, right in zip(python_lines, native_lines) if left == right)
    totals = Totals(
        oracle=len(python_lines),
        native=len(native_lines),
        matched=matched,
        mismatched=max(len(python_lines), len(native_lines)) - matched,
        only_oracle=len(only_python),
        only_native=len(only_native),
        native_errors=0 if summary_ok else 1,
        oracle_errors=table.failed_resources,
    )
    print(totals.format("plot_table"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
