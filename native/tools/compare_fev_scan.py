#!/usr/bin/env python3
"""Emit the same ``.fev`` scan lines as ``dao-fev-scan``.

Validation harness, not runtime. Covers the verified part of the format: header,
wave-bank table and category tree. It intentionally does *not* include the unparsed
event bytes, matching the native scanner.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_fev_scan.py <root> \
        > native/build/scratch/fev_python.tsv
    native/build/dao-fev-scan <root> > native/build/scratch/fev_native.tsv
    diff native/build/scratch/fev_python.tsv native/build/scratch/fev_native.tsv
"""

from __future__ import annotations

import argparse

from dao_port.fev import FNV_OFFSET, FNV_PRIME, canonical_bytes, fev_digest, read_fev_bytes
from dao_port.loose_files import LooseFileIndex


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N files")
    args = parser.parse_args()

    index = LooseFileIndex(args.root, extensions={"fev"})
    names = index.names("fev")
    if args.limit:
        names = names[: args.limit]

    scanned = 0
    failed = 0
    categories = 0
    total = FNV_OFFSET

    for name in names:
        try:
            fev = read_fev_bytes(index.read(name))
        except Exception as error:  # noqa: BLE001 - report and keep scanning
            failed += 1
            print(f"failed {name}: {error}", flush=True)
            continue
        for byte in canonical_bytes(fev):
            total = ((total ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
        categories += len(fev.all_categories())
        print(
            f"{name}\t{len(fev.wave_banks)}\t{len(fev.all_categories())}\t"
            f"{fev.unparsed_bytes}\t{fev_digest(fev)}"
        )
        scanned += 1

    print(f"TOTAL\tfiles {scanned}\tcategories {categories}\tfailed {failed}\tdigest {total:016x}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
