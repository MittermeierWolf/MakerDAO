#!/usr/bin/env python3
"""Emit the same ``.fsb`` scan lines as ``dao-fsb-scan``.

Validation harness, not runtime: it uses the Python oracle and the loose-file index
to print one tab-separated line per sample bank, then the same TOTAL line the native
scanner prints.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_fsb_scan.py <root> \
        > native/build/scratch/fsb_python.tsv
    native/build/dao-fsb-scan <root> > native/build/scratch/fsb_native.tsv
    diff native/build/scratch/fsb_python.tsv native/build/scratch/fsb_native.tsv
"""

from __future__ import annotations

import argparse

from dao_port.fsb import FNV_OFFSET, FNV_PRIME, bank_digest, canonical_bytes, read_fsb_bytes
from dao_port.loose_files import LooseFileIndex


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N banks")
    args = parser.parse_args()

    index = LooseFileIndex(args.root, extensions={"fsb"})
    names = index.names("fsb")
    if args.limit:
        names = names[: args.limit]

    scanned = 0
    failed = 0
    samples = 0
    total = FNV_OFFSET

    for name in names:
        try:
            bank = read_fsb_bytes(index.read(name))
        except Exception as error:  # noqa: BLE001 - report and keep scanning
            failed += 1
            print(f"failed {name}: {error}", flush=True)
            continue
        canonical = canonical_bytes(bank)
        for byte in canonical:
            total = ((total ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
        samples += len(bank.samples)
        print(f"{name}\t{bank.sample_count}\t{len(bank.samples)}\t{bank_digest(bank)}")
        scanned += 1

    print(f"TOTAL\tbanks {scanned}\tsamples {samples}\tfailed {failed}\tdigest {total:016x}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
