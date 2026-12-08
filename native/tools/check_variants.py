#!/usr/bin/env python3
"""Verify that low-LOD variants are reachable through the resolver.

``_ll`` hierarchies (2.581) and ``_lowlod`` textures (2.928) never have a plain
counterpart on the retail install, so they can only be loaded through the
variant fallback. This sweep resolves every one of them from its base name and
fails when the winner is not the variant itself.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from dao_port.resource_manager import ResourceManager

VARIANT_SUFFIXES = ("_ll.mmh", "_ll.phy", "_lowlod.dds")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("--limit", type=int, default=None)
    parser.add_argument("--language", default="en")
    args = parser.parse_args()

    manager = ResourceManager(args.root, language=args.language, use_cache=True)
    total = failures = 0
    samples: list[str] = []
    for suffix in VARIANT_SUFFIXES:
        extension = suffix[suffix.index("."):]
        names = [name for name in manager.index if name.endswith(suffix)]
        if args.limit:
            names = names[:args.limit]
        for name in names:
            base = name[: -len(suffix)] + extension
            resolution = manager.resolve_variant(base, lod="low")
            total += 1
            winner = resolution.winner
            if winner is None or winner.name.lower() != name:
                failures += 1
                if len(samples) < 5:
                    samples.append(f"{base} -> {winner.name if winner else None} (want {name})")
        print(f"{suffix}: {len(names)} checked")

    print(f"variant checks: {total}, mismatches: {failures}")
    for sample in samples:
        print("  ", sample)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
