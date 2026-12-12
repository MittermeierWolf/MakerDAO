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

from dao_port.fev import (
    FNV_OFFSET,
    FNV_PRIME,
    canonical_bytes,
    extract_sound_table,
    fev_digest,
    read_fev_bytes,
    sound_table_bytes,
)
from dao_port.fsb import read_fsb_bytes
from dao_port.loose_files import LooseFileIndex


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N files")
    parser.add_argument("--sounds", action="store_true", help="include the wave -> event table")
    args = parser.parse_args()

    # The bank lookups need the .fsb files too, so index everything and filter.
    index = LooseFileIndex(args.root)
    names = index.names("fev")
    if args.limit:
        names = names[: args.limit]

    scanned = 0
    failed = 0
    categories = 0
    tables = 0
    sound_entries = 0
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
        bank_name = "-"
        entry_count = 0
        table_digest = 0
        if args.sounds and fev.wave_banks:
            banks: dict[str, list[str]] = {}
            for wave_bank in fev.wave_banks:
                try:
                    parsed = read_fsb_bytes(index.read(wave_bank.name + ".fsb"))
                except (OSError, ValueError):
                    continue
                if parsed.samples:
                    banks[wave_bank.name] = [sample.name for sample in parsed.samples]
            if banks:
                entries, used = extract_sound_table(index.read(name), banks)
                if entries:
                    bank_name = used or "-"
                    entry_count = len(entries)
                    projected = sound_table_bytes(entries, used or "")
                    digest = FNV_OFFSET
                    for byte in projected:
                        digest = ((digest ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
                    table_digest = digest
                    tables += 1
                    sound_entries += len(entries)
        print(
            f"{name}\t{len(fev.wave_banks)}\t{len(fev.all_categories())}\t"
            f"{fev.unparsed_bytes}\t{fev_digest(fev)}\t{bank_name}\t{entry_count}\t"
            f"{table_digest:016x}"
        )
        scanned += 1

    total_line = f"TOTAL\tfiles {scanned}\tcategories {categories}\tfailed {failed}\tdigest {total:016x}"
    if args.sounds:
        total_line += f"\tsound tables {tables}\tentries {sound_entries}"
    print(total_line)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
