#!/usr/bin/env python3
"""Compare native ``dao-cutplay`` digests with the Python cutscene playback oracle.

For each ``.cut`` the script compares the stage digest, the parsed cutscene
digest and the sampled playback digest (camera + actor transforms + active
animation clips) at a few times of the cutscene.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_cutplay.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import subprocess
from pathlib import Path

from dao_port.cutscene import digest as cut_digest
from dao_port.cutscene import read_cut_bytes
from dao_port.cutscene_playback import load_stage, sample, stage_world_placement
from dao_port.resource_manager import ResourceManager
from dao_port.stage import digest as stage_digest


def sample_times(duration: float) -> list[float]:
    fractions = (0.0, 0.25, 0.5, 0.75, 1.0)
    times: list[float] = []
    for fraction in fractions:
        value = round(duration * fraction, 3)
        if value not in times:
            times.append(value)
    return times


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=10)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-cutplay"))
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    names = sorted(manager.list_extension(".cut"))
    checked = 0
    mismatches = 0
    skipped = 0
    errors = 0
    for name in names:
        if args.limit and checked >= args.limit:
            break
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            scene = read_cut_bytes(manager.read_resolution(resolution))
        except Exception:  # noqa: BLE001
            errors += 1
            continue
        times = sample_times(scene.duration)
        command = [
            str(args.tool),
            str(args.root),
            "--cut",
            winner.name,
            "--times",
            ",".join(f"{t:.6f}" for t in times),
        ]
        result = subprocess.run(command, check=False, capture_output=True, text=True)
        if result.returncode != 0:
            print(f"native error {winner.name}: {result.stderr.strip()[:200]}")
            errors += 1
            continue
        native: dict[str, str] = {}
        native_samples: dict[float, str] = {}
        for line in result.stdout.splitlines():
            parts = line.split("\t")
            if parts[0] == "digest":
                native["cut"] = parts[1]
            elif parts[0] == "stage_digest":
                native["stage"] = parts[1]
            elif parts[0] == "sample":
                native_samples[float(parts[1])] = parts[2]
        stage = load_stage(manager, scene.stage)
        stage_pos, stage_ori, _ = stage_world_placement(manager, scene.area, scene.stage)
        problems: list[str] = []
        if native.get("cut") != f"{cut_digest(scene):016x}":
            problems.append("cut digest")
        if stage is not None and native.get("stage") != f"{stage_digest(stage):016x}":
            problems.append("stage digest")
        for time in times:
            key = round(float(f"{time:.6f}"), 6)
            expected = f"{sample(scene, key, stage, stage_pos, stage_ori).digest:016x}"
            got = native_samples.get(key, "<missing>")
            if expected != got:
                problems.append(f"t={key} py={expected} native={got}")
        checked += 1
        if problems:
            mismatches += 1
            print(f"mismatch {winner.name}: {'; '.join(problems[:6])}")
    print(f"checked\t{checked}")
    print(f"mismatches\t{mismatches}")
    print(f"skipped_v22\t{skipped}")
    print(f"errors\t{errors}")
    return 1 if (mismatches or errors) else 0


if __name__ == "__main__":
    raise SystemExit(main())
