"""Infer which area a cutscene plays in, from object tags.

An ``ARE`` has no cutscene list and a ``.cut`` records no area, so the
association has to come from the data that *is* there: cutscene actors that
reference placed objects (``urn200cr_cultist_patrol_1``) only exist in one
area's object lists. Building ``tag -> areas`` once over all ``.are`` files and
scoring each cut by tag overlap recovers the area well enough to resolve those
actors through ``Tag -> TemplateResRef``.

Areas that share an environment are still distinct here: the objects live in
the ``.are``, not the layout.
"""

from __future__ import annotations

import argparse
import json
import logging
import re
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .area_objects import AreaObjects, read_area_objects

if TYPE_CHECKING:  # pragma: no cover - typing only
    from .resource_manager import ResourceManager

logger = logging.getLogger(__name__)

OBJECT_TAG = re.compile(r"^[a-z]{3}\d{2,3}[a-z0-9_]*")


@dataclass(frozen=True)
class AreaMatch:
    """Best area for one cutscene and how many actor tags it explains."""

    area: str
    matches: int
    ranked: tuple[tuple[str, int], ...]


def object_tags(tags: list[str]) -> list[str]:
    """Tags that look like placed objects (``gen00fl_dog``, ``urn200cr_x``)."""
    found: list[str] = []
    for tag in tags:
        candidate = tag.split(":", 1)[-1].strip().lower()
        if OBJECT_TAG.match(candidate):
            found.append(candidate)
    return found


def build_area_tag_index(manager: ResourceManager) -> dict[str, frozenset[str]]:
    """Map every placed-object tag to the areas that contain it."""
    areas: dict[str, set[str]] = {}
    names = sorted(name for name in manager.index if name.endswith(".are"))
    for name in names:
        resolution = manager.resolve(name)
        if resolution.winner is None:
            continue
        try:
            objects = read_area_objects(manager.read_resolution(resolution))
        except Exception as error:  # noqa: BLE001 - keep sweeping the corpus
            logger.debug("area %s unreadable: %s", name, error)
            continue
        for item in objects.objects:
            if item.tag:
                areas.setdefault(item.tag.lower(), set()).add(name)
    return {tag: frozenset(found) for tag, found in areas.items()}


def infer_area(tags: list[str], index: dict[str, frozenset[str]]) -> AreaMatch | None:
    """Pick the area that contains the most of ``tags``."""
    scores: Counter[str] = Counter()
    for tag in object_tags(tags):
        for area in index.get(tag, ()):
            scores[area] += 1
    if not scores:
        return None
    ranked = tuple(scores.most_common())
    return AreaMatch(area=ranked[0][0], matches=ranked[0][1], ranked=ranked[:5])


def candidate_areas(tags: list[str], index: dict[str, frozenset[str]],
                    limit: int = 5) -> tuple[str, ...]:
    """Ranked areas for ``tags`` (all areas that share the most matches)."""
    scores: Counter[str] = Counter()
    for tag in object_tags(tags):
        for area in index.get(tag, ()):
            scores[area] += 1
    return tuple(name for name, _ in scores.most_common(limit))


def union_template_map(tags: list[str], index: dict[str, frozenset[str]],
                       manager: ResourceManager,
                       limit: int = 5) -> dict[str, str]:
    """Merge ``Tag -> TemplateResRef`` over the candidate areas.

    Instance tags are duplicated across areas but always with the same
    template, so the merge is safe and avoids having to choose one area when
    the tag evidence is ambiguous.
    """
    mapping: dict[str, str] = {}
    for area in candidate_areas(tags, index, limit):
        objects = area_objects_for(manager, area)
        if objects is None:
            continue
        for item in objects.objects:
            if item.tag and item.template_resref:
                mapping.setdefault(item.tag.lower(), item.template_resref)
    return mapping


def area_objects_for(manager: ResourceManager, area: str) -> AreaObjects | None:
    resolution = manager.resolve(area)
    if resolution.winner is None:
        return None
    return read_area_objects(manager.read_resolution(resolution))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("cut", nargs="+", help="one or more .cut names")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    from .cutscene import read_cut_bytes
    from .resource_manager import ResourceManager

    manager = ResourceManager(args.root, use_cache=True)
    index = build_area_tag_index(manager)
    print(f"tag index: {len(index)} tags", file=__import__("sys").stderr)
    results = {}
    for name in args.cut:
        scene = read_cut_bytes(manager.read_resolution(manager.resolve(name)))
        match = infer_area([actor.tag for actor in scene.actors], index)
        results[name] = None if match is None else {
            "area": match.area,
            "matches": match.matches,
            "ranked": list(match.ranked),
        }
    print(json.dumps(results, indent=2) if args.json else results)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
