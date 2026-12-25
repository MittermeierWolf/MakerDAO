#!/usr/bin/env python3
"""Compare ``dao-campaign`` with the Python CIF oracle.

Validation harness, not runtime. For every ``.cif`` it runs the native tool in
the three documented modes and compares the parsed JSON with
``dao_port.module_config``:

* the full campaign dictionary (``--root`` omitted);
* the aggregate counts (``--summary``);
* the area RIM validation (``--root`` + ``--validate``) when a root is known.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_campaign.py \\
        "<root>/modules/single player/singleplayer.cif" \\
        --root "<root>"

Pass an installation root instead of a CIF path to check every campaign.
"""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.module_config import read_campaign, summary, to_dict, validate_areas


def run_native(native: Path, *arguments: str) -> object:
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
    return json.loads(result.stdout)


def same(left: object, right: object) -> bool:
    """Structural equality that treats NaN as equal (NaN != NaN in Python)."""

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


def compare(name: str, expected: object, actual: object, label: str) -> bool:
    if same(expected, actual):
        return True
    print(f"{name}\t{label}\tMISMATCH", file=sys.stderr)
    if isinstance(expected, dict) and isinstance(actual, dict):
        for key in expected:
            if expected.get(key) != actual.get(key):
                print(f"  {key}:", file=sys.stderr)
                print(f"    python: {expected.get(key)!r}"[:400], file=sys.stderr)
                print(f"    native: {actual.get(key)!r}"[:400], file=sys.stderr)
                break
    else:
        print(f"    python: {expected!r}"[:400], file=sys.stderr)
        print(f"    native: {actual!r}"[:400], file=sys.stderr)
    return False


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("path", type=Path, help="CIF file or installation root")
    parser.add_argument("--root", type=Path, help="installation root for --validate")
    parser.add_argument(
        "--native",
        type=Path,
        default=Path("native/build/dao-campaign"),
        help="native campaign tool",
    )
    parser.add_argument("--no-validate", action="store_true", help="skip RIM validation")
    args = parser.parse_args(argv)

    if args.path.is_dir():
        root: Path | None = args.path
        campaigns = sorted(args.path.rglob("*.cif"))
    else:
        root = args.root
        campaigns = [args.path]
    if not campaigns:
        raise SystemExit(f"no CIF files under {args.path}")

    checks = 0
    failures = 0
    native_errors = 0
    for campaign in campaigns:
        config = read_campaign(campaign)
        modes = ["campaign", "summary"]
        if root is not None and not args.no_validate:
            modes.append("validate")

        results: list[str] = []
        for mode in modes:
            if mode == "campaign":
                expected = to_dict(config)
            elif mode == "summary":
                expected = summary(config)
            else:
                assert root is not None
                expected = validate_areas(root, config)

            arguments = [str(campaign)]
            if mode == "summary":
                arguments.append("--summary")
            elif mode == "validate":
                arguments.extend(["--root", str(root), "--validate"])

            checks += 1
            try:
                actual = run_native(args.native, *arguments)
            except (RuntimeError, json.JSONDecodeError) as error:
                failures += 1
                native_errors += 1
                results.append(f"{mode}=ERROR")
                print(f"{campaign}\t{mode}\t{error}", file=sys.stderr)
                continue
            if compare(str(campaign), expected, actual, mode):
                results.append(f"{mode}=ok")
            else:
                failures += 1
                results.append(f"{mode}=FAIL")

        print(f"{campaign}\t" + "\t".join(results))

    totals = Totals(
        oracle=checks,
        native=checks - native_errors,
        matched=checks - failures,
        mismatched=failures - native_errors,
        native_errors=native_errors,
    )
    print(f"campaigns\t{len(campaigns)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    print(totals.format("campaign"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
