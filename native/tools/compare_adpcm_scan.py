#!/usr/bin/env python3
"""Emit the same IMA ADPCM scan lines as ``dao-adpcm-scan``.

Decodes each ADPCM sample with the Python oracle and prints the PCM length plus an
FNV-1a64 digest, so the two decoders can be compared sample by sample.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_adpcm_scan.py <root> --limit 200 \
        > native/build/scratch/adpcm_python.tsv
    native/build/dao-adpcm-scan <root> --limit 200 > native/build/scratch/adpcm_native.tsv
    diff native/build/scratch/adpcm_python.tsv native/build/scratch/adpcm_native.tsv
"""

from __future__ import annotations

import argparse

from dao_port.adpcm import decode_ima_adpcm
from dao_port.fsb import FNV_OFFSET, FNV_PRIME, read_fsb_bytes
from dao_port.loose_files import LooseFileIndex


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N samples")
    parser.add_argument("--stride", type=int, default=1, help="decode every Nth bank")
    args = parser.parse_args()

    index = LooseFileIndex(args.root, extensions={"fsb"})
    names = index.names("fsb")[:: max(1, args.stride)]

    samples = 0
    pcm_total = 0
    mismatched = 0

    for name in names:
        data = index.read(name)
        bank = read_fsb_bytes(data)
        for sample in bank.samples:
            if args.limit and samples >= args.limit:
                break
            if sample.codec != "ima_adpcm":
                continue
            payload = data[sample.offset : sample.offset + sample.size]
            pcm = decode_ima_adpcm(payload, sample.channels)
            digest = FNV_OFFSET
            for value in pcm:
                low = value & 0xFF
                high = (value >> 8) & 0xFF
                digest = ((digest ^ low) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
                digest = ((digest ^ high) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
            # ``length`` counts frames (samples per channel), not interleaved samples.
            frames = len(pcm) // max(1, sample.channels)
            length_ok = frames == sample.length
            if not length_ok:
                mismatched += 1
            pcm_total += len(pcm)
            samples += 1
            print(
                f"{name}\t{sample.name}\t{sample.channels}\t{sample.frequency}\t{frames}\t"
                f"{len(pcm)}\t{1 if length_ok else 0}\t{digest:016x}"
            )
        if args.limit and samples >= args.limit:
            break

    print(f"TOTAL\tsamples {samples}\tpcm {pcm_total}\tmismatched {mismatched}")
    return 0 if mismatched == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
