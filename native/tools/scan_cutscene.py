"""Sweep every ``.cut`` in an install through the Python oracle.

Checks structural invariants (track start <= end, non-negative duration) and
reports aggregate counts plus a combined digest for determinism.
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path

from dao_port.cutscene import digest, read_cut_bytes
from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    names = list(manager.list_extension(".cut"))
    if args.limit:
        names = names[: args.limit]

    files = errors = skipped_v22 = 0
    actors = tracks = 0
    bad_range = bad_duration = 0
    aggregate = hashlib.sha256()

    for name in names:
        resolution = manager.resolve(name)
        if not resolution.winner:
            continue
        if resolution.winner.version == "V2.2":
            skipped_v22 += 1
            continue
        try:
            scene = read_cut_bytes(manager.read_resolution(resolution))
        except Exception as error:  # noqa: BLE001 - report and continue
            errors += 1
            print(f"error {name}: {error}")
            continue
        files += 1
        if scene.duration < 0.0:
            bad_duration += 1
        for actor in scene.actors:
            actors += 1
            for track in actor.tracks:
                tracks += 1
                if track.start > track.end:
                    bad_range += 1
        aggregate.update(digest(scene).to_bytes(8, "big"))
        aggregate.update(b"\n")

    print(
        f"files {files}  errors {errors}  skipped_v22 {skipped_v22}  "
        f"actors {actors}  tracks {tracks}"
    )
    print(f"bad_range {bad_range}  bad_duration {bad_duration}")
    print(f"aggregate_sha256 {aggregate.hexdigest()}")
    return 1 if (errors or bad_range or bad_duration) else 0


if __name__ == "__main__":
    raise SystemExit(main())
