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
from dao_port.body_parts import VariationTables
from dao_port.cut_area import build_area_tag_index, union_template_map
from dao_port.cutscene import read_cut_bytes
from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("--limit", type=int, default=None)
    parser.add_argument("--language", default="en")
    parser.add_argument("--infer-area", action="store_true",
                        help="merge Tag->TemplateResRef from candidate areas")
    args = parser.parse_args()

    manager = ResourceManager(args.root, language=args.language, use_cache=True)
    table = AppearanceTable(manager)
    variations = VariationTables(manager)
    index = build_area_tag_index(manager) if args.infer_area else None
    if index is not None:
        print(f"tag index: {len(index)} tags", file=sys.stderr)
    cuts = [name for name in manager.index if name.endswith(".cut")]
    cuts = [name for name in cuts if "v2.2" not in name.lower()]
    cuts.sort()
    if args.limit:
        cuts = cuts[:args.limit]

    reasons: Counter[str] = Counter()
    assembled = 0
    assembled_meshes = 0
    damaged: list[str] = []
    examples: list[str] = []
    for name in cuts:
        try:
            scene = read_cut_bytes(manager.read_resolution(manager.resolve(name)))
        except Exception as error:  # noqa: BLE001 - report, do not abort the sweep
            damaged.append(f"{name}: {error}")
            continue
        templates = (union_template_map([actor.tag for actor in scene.actors], index, manager)
                     if index is not None else None)
        for binding in bind_actors(scene.actors, manager, table, templates, variations):
            reasons[binding.reason] += 1
            if binding.reason == "part-model" and binding.parts:
                assembled += 1
                assembled_meshes += sum(len(getattr(part, "meshes", ())) for part in binding.parts)
            appearance = binding.appearance
            if binding.reason == "bound" and appearance is not None and len(examples) < 5:
                examples.append(f"{binding.tag} -> {appearance.model} "
                                f"({len(binding.meshes)} meshes)")

    total = sum(reasons.values())
    print(f"cuts: {len(cuts)}, actor slots: {total}, unreadable cuts: {len(damaged)}")
    for reason, count in reasons.most_common():
        print(f"  {reason}: {count}")
    print(f"part-assembled actors: {assembled} ({assembled_meshes} meshes)")
    for example in examples:
        print("  e.g.", example)
    for entry in damaged[:5]:
        print("  damaged:", entry)
    return 0 if reasons.get("missing-utc", 0) == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
