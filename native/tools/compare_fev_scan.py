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
    event_table_bytes,
    extract_event_table,
    extract_sound_table,
    fev_digest,
    read_fev_bytes,
    sound_table_bytes,
)
from dao_port.fsb import read_fsb_bytes
from dao_port.loose_files import LooseFileIndex


def _preferred_rank(relative: str) -> int:
    lowered = relative.lower()
    if lowered.startswith("packages/core/audio/sound/"):
        return 0
    if lowered.startswith("modules/single player/audio/sound/"):
        return 1
    if "/audio/vo/en-us/" in lowered or lowered.startswith("modules/single player/audio/vo/"):
        return 2
    if lowered.startswith("packages/core/audio/"):
        return 4
    if "addins/" in lowered:
        return 6
    return 5


def _read_fsb_table(root, relative: str):
    import struct

    with open(root / relative, "rb") as stream:
        header = stream.read(48)
        if len(header) < 48:
            raise ValueError("short FSB header")
        info_size = struct.unpack_from("<I", header, 8)[0]
        if info_size >= (1 << 24):
            raise ValueError("implausible FSB info size")
        rest = stream.read(info_size)
    return read_fsb_bytes(header + rest)


def _fsb_best_paths(index: LooseFileIndex) -> dict[str, str]:
    best: dict[str, str] = {}
    for name, entries in index._by_basename.items():
        if not name.endswith(".fsb"):
            continue
        ranked = sorted(
            (entry.relative for entry in entries),
            key=lambda rel: (_preferred_rank(rel), len(rel), rel),
        )
        if ranked:
            best[name] = ranked[0]
    return best


def _read_fev_bank_samples(index: LooseFileIndex, best: dict[str, str], cache: dict,
                           wave_banks) -> list[tuple[str, list[str]]]:
    banks: list[tuple[str, list[str]]] = []
    for wave_bank in wave_banks:
        key = (wave_bank.name + ".fsb").lower()
        relative = best.get(key)
        if relative is None:
            continue
        if relative not in cache:
            try:
                cache[relative] = _read_fsb_table(index.root, relative)
            except (OSError, ValueError):
                cache[relative] = None
        parsed = cache[relative]
        if parsed is not None and parsed.samples:
            banks.append((wave_bank.name, [sample.name for sample in parsed.samples]))
    return banks


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N files")
    parser.add_argument("--sounds", action="store_true", help="include the wave -> event table")
    parser.add_argument("--events", action="store_true", help="include the decoded event table")
    args = parser.parse_args(argv)

    # The bank lookups need the .fsb files too, so index everything and filter.
    index = LooseFileIndex(args.root)
    names = index.names("fev")
    if args.limit:
        names = names[: args.limit]
    best_fsb = _fsb_best_paths(index) if args.events else {}
    fsb_table_cache: dict[str, object] = {}

    scanned = 0
    failed = 0
    categories = 0
    tables = 0
    sound_entries = 0
    total = FNV_OFFSET
    events_total = 0
    waves_total = 0

    for name in names:
        try:
            fev = read_fev_bytes(index.read(name))
        except (OSError, ValueError) as error:
            failed += 1
            print(f"failed {name}: {error}", flush=True)
            continue
        for byte in canonical_bytes(fev):
            total = ((total ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
        categories += len(fev.all_categories())
        bank_name = "-"
        entry_count = 0
        table_digest = 0
        event_count = 0
        wave_count = 0
        event_digest = 0
        if args.events:
            event_banks = _read_fev_bank_samples(index, best_fsb, fsb_table_cache,
                                                 fev.wave_banks)
            events = extract_event_table(index.read(name), dict(event_banks))
            event_count = len(events)
            wave_count = sum(len(event.waves) for event in events)
            digest = FNV_OFFSET
            for byte in event_table_bytes(events):
                digest = ((digest ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
            event_digest = digest
            events_total += event_count
            waves_total += wave_count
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
        line = (
            f"{name}\t{len(fev.wave_banks)}\t{len(fev.all_categories())}\t"
            f"{fev.unparsed_bytes}\t{fev_digest(fev)}\t{bank_name}\t{entry_count}\t"
            f"{table_digest:016x}"
        )
        if args.events:
            line += f"\t{event_count}\t{wave_count}\t{event_digest:016x}"
        print(line)
        scanned += 1

    total_line = f"TOTAL\tfiles {scanned}\tcategories {categories}\tfailed {failed}\tdigest {total:016x}"
    if args.sounds:
        total_line += f"\tsound tables {tables}\tentries {sound_entries}"
    if args.events:
        total_line += f"\tevents {events_total}\twaves {waves_total}"
    print(total_line)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
