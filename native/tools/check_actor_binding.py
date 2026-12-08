#!/usr/bin/env python3
"""Bind every cutscene actor slot on the installation and summarise how.

Role slots (``MASTER``/``PLAYER``/``HENCHMAN n``/camera) need no asset; named
slots resolve ``.utc`` → ``apr_base.gda`` → ``<model>_<n>.mmh``. The sweep
fails only when a named slot that has a template on disk cannot reach a mesh.
"""

from __future__ import annotations

import argparse
import sys
from collections import Counter
from pathlib import Path

from dao_port.actor_binding import bind_actors
from dao_port.appearance import AppearanceTable
from dao_port.cutscene import read_cut_bytes
from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("--limit", type=int, default=None)
    parser.add_argument("--language", default="en")
    args = parser.parse_args()

    manager = ResourceManager(args.root, language=args.language, use_cache=True)
    table = AppearanceTable(manager)
    cuts = [name for name in manager.index if name.endswith(".cut")]
    cuts = [name for name in cuts if "v2.2" not in name.lower()]
    cuts.sort()
    if args.limit:
        cuts = cuts[:args.limit]

    reasons: Counter[str] = Counter()
    damaged: list[str] = []
    examples: list[str] = []
    for name in cuts:
        try:
            scene = read_cut_bytes(manager.read_resolution(manager.resolve(name)))
        except Exception as error:  # noqa: BLE001 - report, do not abort the sweep
            damaged.append(f"{name}: {error}")
            continue
        for binding in bind_actors(scene.actors, manager, table):
            reasons[binding.reason] += 1
            appearance = binding.appearance
            if binding.reason == "bound" and appearance is not None and len(examples) < 5:
                examples.append(f"{binding.tag} -> {appearance.model} "
                                f"({len(binding.meshes)} meshes)")

    total = sum(reasons.values())
    print(f"cuts: {len(cuts)}, actor slots: {total}, unreadable cuts: {len(damaged)}")
    for reason, count in reasons.most_common():
        print(f"  {reason}: {count}")
    for example in examples:
        print("  e.g.", example)
    for entry in damaged[:5]:
        print("  damaged:", entry)
    return 0 if reasons.get("missing-utc", 0) == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
