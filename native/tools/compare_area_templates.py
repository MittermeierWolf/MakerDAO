#!/usr/bin/env python3
"""Compare native area-template GFF3 reads with the Python oracle.

This validation harness compares the full-tree digest for every resolved,
readable `.utc`, `.utp`, `.utt`, and `.utm`. Protected V2.2 payloads are counted
and skipped; they are not decrypted or treated as parse failures. Three sample
templates also compare the selected JSON projection.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_area_templates.py "<root>"
"""

from __future__ import annotations

import argparse
import json
import logging
import math
import os
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.area_templates import (
    PROTECTED_CONTAINER_VERSION,
    _scan,
    read_area_template_resolution,
    summary,
)
from dao_port.resource_manager import ResourceManager


def _same(left: object, right: object) -> bool:
    if isinstance(left, float) and isinstance(right, float):
        if math.isnan(left) or math.isnan(right):
            return math.isnan(left) and math.isnan(right)
        return left == right
    if isinstance(left, dict) and isinstance(right, dict):
        return left.keys() == right.keys() and all(_same(left[key], right[key]) for key in left)
    if isinstance(left, list) and isinstance(right, list):
        return len(left) == len(right) and all(
            _same(expected, actual) for expected, actual in zip(left, right)
        )
    return left == right


def _run(native: Path, *arguments: str) -> subprocess.CompletedProcess[str]:
    result = subprocess.run([str(native), *arguments], capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise RuntimeError(
            f"{native} {' '.join(arguments)} returned {result.returncode}: "
            f"{result.stderr.strip()}"
        )
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native", type=Path, default=Path("native/build/dao-area-templates"), help="native tool"
    )
    parser.add_argument("--no-samples", action="store_true", help="compare scan lines only")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the template sweep (1 = sequential)",
    )
    args = parser.parse_args(argv)
    root = args.root.expanduser().resolve()

    # ResourceManager warns on unresolved ties by default. This comparer checks
    # parser parity, not the engine's unknown container search order.
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    manager = ResourceManager(root)
    expected_rows, totals_doc = _scan(manager, workers=args.workers)
    try:
        actual = _run(args.native, str(root)).stdout.splitlines()
    except RuntimeError as error:
        print(f"scan\tFAIL\t{error}", file=sys.stderr)
        return 1

    failures = 0
    checks = len(expected_rows)
    if expected_rows == actual:
        print(f"scan\t{len(expected_rows)} readable templates\tok")
    else:
        failures += 1
        print("scan\tFAIL")
        expected_set = set(expected_rows)
        actual_set = set(actual)
        for row in sorted(expected_set - actual_set)[:20]:
            print(f"  missing native row: {row}", file=sys.stderr)
        for row in sorted(actual_set - expected_set)[:20]:
            print(f"  unexpected native row: {row}", file=sys.stderr)
        if len(expected_rows) != len(actual):
            print(
                f"  row count: python={len(expected_rows)} native={len(actual)}",
                file=sys.stderr,
            )

    if not args.no_samples and expected_rows:
        samples: dict[str, list[str]] = {}
        for row in expected_rows:
            fields = row.split("\t")
            samples.setdefault(fields[2], fields)
        for file_type, fields in sorted(samples.items()):
            _container, entry, _file_type, _struct_count, _digest = fields
            resolution = manager.resolve(entry)
            if resolution.winner is None or resolution.winner.version == PROTECTED_CONTAINER_VERSION:
                continue
            expected_summary = summary(read_area_template_resolution(manager, resolution))
            try:
                output = _run(args.native, str(root), "--template", entry).stdout
                native_summary = json.loads(output)
            except (RuntimeError, json.JSONDecodeError) as error:
                failures += 1
                print(f"{entry}\tprojection\tFAIL\t{error}", file=sys.stderr)
                continue
            native_summary.pop("container", None)
            checks += 1
            if _same(expected_summary, native_summary):
                print(f"{file_type}\t{entry}\tprojection\tok")
            else:
                failures += 1
                print(f"{file_type}\t{entry}\tprojection\tFAIL")
                for key in expected_summary:
                    if not _same(expected_summary[key], native_summary.get(key)):
                        print(
                            f"  {key}: python={expected_summary[key]!r} "
                            f"native={native_summary.get(key)!r}",
                            file=sys.stderr,
                        )

    expected_set = set(expected_rows)
    actual_set = set(actual)
    matched_rows = sum(
        1 for left, right in zip(expected_rows, actual) if left == right
    )
    scan_totals = Totals(
        oracle=len(expected_rows),
        native=len(actual),
        matched=matched_rows,
        mismatched=max(len(expected_rows), len(actual)) - matched_rows,
        only_oracle=len(expected_set - actual_set),
        only_native=len(actual_set - expected_set),
    )
    totals = Totals(
        oracle=scan_totals.oracle,
        native=scan_totals.native,
        matched=scan_totals.matched,
        mismatched=max(scan_totals.mismatched, failures),
        only_oracle=scan_totals.only_oracle,
        only_native=scan_totals.only_native,
        oracle_errors=0,
        native_errors=0,
    )
    print(f"resources\t{totals_doc['resources']}", file=sys.stderr)
    print(f"readable\t{totals_doc['readable']}", file=sys.stderr)
    print(f"protected_v22\t{totals_doc['protected_v22']}", file=sys.stderr)
    print(f"errors\t{totals_doc['errors']}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    print(totals.format("area_templates"), file=sys.stderr)
    return 0 if failures == 0 and totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
