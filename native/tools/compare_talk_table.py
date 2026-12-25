#!/usr/bin/env python3
"""Compare ``dao-talk-table`` with the Python talk-table oracle.

Validation harness, not runtime. It scans every ``.tlk`` under an installation
root and compares the native per-file line (entry count, unique ids and an
FNV-1a digest of every ``(id, utf8 text)`` pair) with the Python reader. It also
compares the JSON summary and a few id lookups for the first, middle and last
file, so the field names and duplicate semantics are checked too.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_talk_table.py "<root>"
"""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.talk_table import (
    MISSING_STRING_REF,
    TalkTable,
    read_talk_table,
    summary,
    table_digest,
)


def same(left: object, right: object) -> bool:
    if isinstance(left, float) and isinstance(right, float):
        if math.isnan(left) or math.isnan(right):
            return math.isnan(left) and math.isnan(right)
        return left == right
    if isinstance(left, dict) and isinstance(right, dict):
        return left.keys() == right.keys() and all(
            same(left[key], right[key]) for key in left
        )
    if isinstance(left, list) and isinstance(right, list):
        return len(left) == len(right) and all(
            same(expected, actual) for expected, actual in zip(left, right)
        )
    return left == right


def run_native(native: Path, *arguments: str) -> str:
    result = subprocess.run(
        [str(native), *arguments],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"{native} {' '.join(arguments)} failed with {result.returncode}: "
            f"{result.stderr.strip()}"
        )
    return result.stdout


def parse_scan(output: str) -> dict[str, str]:
    lines: dict[str, str] = {}
    for line in output.splitlines():
        if not line:
            continue
        label = line.split("\t", 1)[0]
        lines[label] = line
    return lines


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native",
        type=Path,
        default=Path("native/build/dao-talk-table"),
        help="native talk-table tool",
    )
    parser.add_argument(
        "--no-samples",
        action="store_true",
        help="only compare the per-file scan lines",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()

    files = sorted(
        (path for path in root.rglob("*.tlk")),
        key=lambda path: path.relative_to(root).as_posix(),
    )
    if not files:
        raise SystemExit(f"no .tlk files under {root}")

    expected: dict[str, str] = {}
    tables: dict[Path, TalkTable] = {}
    for path in files:
        table = read_talk_table(path)
        tables[path] = table
        label = path.relative_to(root).as_posix()
        expected[label] = (
            f"{label}\t{len(table.entries)}\t{table.unique_ids()}\t"
            f"{table_digest(table):016x}"
        )

    failures = 0
    try:
        actual = parse_scan(run_native(args.native, str(root)))
    except RuntimeError as error:
        print(f"scan\tFAIL\t{error}", file=sys.stderr)
        return 1

    checks = len(files)
    missing = sorted(set(expected) - set(actual))
    extra = sorted(set(actual) - set(expected))
    only_oracle = len(missing)
    only_native = len(extra)
    line_mismatches = 0
    for label in missing:
        failures += 1
        print(f"{label}\tMISSING")
    for label in extra:
        failures += 1
        print(f"{label}\tUNEXPECTED")
    for label, line in expected.items():
        if label in actual and actual[label] != line:
            failures += 1
            line_mismatches += 1
            print(f"{label}\tMISMATCH")
            print(f"  python: {line}", file=sys.stderr)
            print(f"  native: {actual[label]}", file=sys.stderr)

    if not failures:
        print(f"scan\t{len(files)} files\tok")

    if not args.no_samples:
        sample_indexes = sorted({0, len(files) // 2, len(files) - 1})
        for index in sample_indexes:
            path = files[index]
            table = tables[path]
            label = path.relative_to(root).as_posix()
            checks += 1
            try:
                native_summary = json.loads(run_native(args.native, str(path), "--summary"))
            except (RuntimeError, json.JSONDecodeError) as error:
                failures += 1
                print(f"{label}\tsummary\tFAIL\t{error}", file=sys.stderr)
                continue
            expected_summary = summary(table)
            if same(expected_summary, native_summary):
                print(f"{label}\tsummary\tok")
            else:
                failures += 1
                print(f"{label}\tsummary\tFAIL")
                for key in expected_summary:
                    left = expected_summary.get(key)
                    right = native_summary.get(key)
                    if not same(left, right):
                        print(f"  {key}: python={left!r} native={right!r}", file=sys.stderr)

            entry_ids = []
            if table.entries:
                entry_ids.append(table.entries[0].string_id)
                entry_ids.append(table.entries[-1].string_id)
            if table.lookup(MISSING_STRING_REF) is not None:
                entry_ids.append(MISSING_STRING_REF)
            for string_id in dict.fromkeys(entry_ids):
                checks += 1
                try:
                    native_lookup = json.loads(
                        run_native(args.native, str(path), "--id", str(string_id))
                    )
                except (RuntimeError, json.JSONDecodeError) as error:
                    failures += 1
                    print(f"{label}\tid {string_id}\tFAIL\t{error}", file=sys.stderr)
                    continue
                expected_lookup = {
                    "id": string_id,
                    "found": table.lookup(string_id) is not None,
                    "text": table.lookup(string_id),
                }
                if same(expected_lookup, native_lookup):
                    print(f"{label}\tid {string_id}\tok")
                else:
                    failures += 1
                    print(f"{label}\tid {string_id}\tFAIL")
                    print(f"  python: {expected_lookup!r}", file=sys.stderr)
                    print(f"  native: {native_lookup!r}", file=sys.stderr)

    other_failures = failures - only_oracle - only_native - line_mismatches
    totals = Totals(
        oracle=len(expected),
        native=len(actual),
        matched=len(expected.keys() & actual.keys()) - line_mismatches,
        mismatched=line_mismatches + other_failures,
        only_oracle=only_oracle,
        only_native=only_native,
    )
    print(f"files\t{len(files)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    print(totals.format("talk_table"), file=sys.stderr)
    return 0 if failures == 0 and totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
