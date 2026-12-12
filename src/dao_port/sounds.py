"""Resolve the sound objects an area places to the samples that carry them.

An ``ARE`` ``SoundList`` entry stores a logical event path, not a resource name::

    global_amb_glo/sea_lakeside/3d_placeables/3d_areaeffect/amb_wallcrk_sgl

The engine matches that path against the event tree inside the ``.fev`` files, and
the samples behind an event are the ``.fsb`` entries named after the path's leaf
(``amb_wallcrk_sgl.wav``). The ``.fev`` event *objects* are still undecoded (see
``docs/native/phase-40-audio-fsb.md``), so this module resolves the part that is
verifiable today: leaf name to bank, sample index, duration and codec.

Nothing is guessed: an entry without a matching sample name stays unresolved and is
counted as such.
"""

from __future__ import annotations

import argparse
import logging
import re
from collections import Counter
from dataclasses import dataclass

logger = logging.getLogger(__name__)


@dataclass(frozen=True)
class SoundSample:
    bank: str
    sample_index: int
    sample_name: str
    duration_ms: int
    codec: str


@dataclass(frozen=True)
class SoundPlacement:
    tag: str
    path: str
    active: bool
    variants: tuple[SoundSample, ...] = ()


def leaf_of(path: str) -> str:
    return path.replace("\\", "/").rsplit("/", 1)[-1]


def family_key(name: str) -> str:
    """Normalise a wave or event name to its family.

    Events address a family, not one file: ``amb_wallcrk_sgl`` is served by
    ``amb_wallcrk1_sgl.wav`` … ``amb_wallcrk4_sgl.wav``. Dropping the digits makes
    both sides comparable; an exact name maps to itself.
    """
    text = leaf_of(name).lower()
    if text.endswith(".wav"):
        text = text[: -len(".wav")]
    # Only variant numbers count: digits glued to a letter and followed by a
    # separator or the end (``amb_wallcrk1_sgl``). Leading numbers belong to the
    # name itself (voice lines are ``416698_m``) and must stay.
    return re.sub(r"(?<=[a-z])\d+(?=[_]|$)", "", text)


def build_sample_index(
    sample_names: dict[str, list[tuple[str, int, str, int, str]]]
) -> dict[str, list[SoundSample]]:
    """Index samples by family: one event can own several numbered variants."""
    index: dict[str, list[SoundSample]] = {}
    for bank, entries in sample_names.items():
        for _bank, sample_index, name, duration_ms, codec in entries:
            key = family_key(name)
            if not key:
                continue
            index.setdefault(key, []).append(
                SoundSample(
                    bank=bank,
                    sample_index=sample_index,
                    sample_name=name,
                    duration_ms=duration_ms,
                    codec=codec,
                )
            )
    return index


def resolve_objects(objects: list, index: dict[str, list[SoundSample]]) -> tuple[SoundPlacement, ...]:
    """Match every ``sound`` object of an area against the sample families."""
    placements: list[SoundPlacement] = []
    for obj in objects:
        if obj.kind != "sound" or not obj.sound:
            continue
        placements.append(
            SoundPlacement(
                tag=obj.tag or "",
                path=obj.sound,
                active=bool(obj.active),
                variants=tuple(index.get(family_key(obj.sound), ())),
            )
        )
    return tuple(placements)


def main(argv: list[str] | None = None) -> int:
    from .area_objects import read_area_objects
    from .fsb import read_fsb_bytes
    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--area", default="", help="limit to one area (without .are)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N areas")
    args = parser.parse_args(argv)

    manager = ResourceManager(args.root, use_cache=False, index_loose=True)

    # Sample index: leaf name -> bank/index/duration. Built from the loose banks.
    entries: dict[str, list[tuple[str, int, str, int, str]]] = {}
    for bank_name in manager.list_loose_extension("fsb"):
        try:
            bank = read_fsb_bytes(manager.read_loose(bank_name))
        except (OSError, ValueError):
            continue
        table = []
        for position, sample in enumerate(bank.samples):
            duration = int(sample.length / max(1, sample.frequency) * 1000)
            table.append((bank_name, position, sample.name, duration, sample.codec))
        entries[bank_name] = table
    index = build_sample_index(entries)
    print(f"sample index {len(index)} leaves from {len(entries)} banks")

    areas = 0
    placed = 0
    resolved = 0
    variants = 0
    active = 0
    missing: Counter[str] = Counter()
    by_codec: Counter[str] = Counter()

    for name in manager.index:
        if not name.endswith(".are"):
            continue
        if args.area and not name.startswith(args.area + "."):
            continue
        try:
            data = manager.read_resolution(manager.resolve(name))
            objects = read_area_objects(data, path=None)
        except Exception:  # noqa: BLE001 - skip unreadable areas, they are counted below
            continue
        areas += 1
        for placement in resolve_objects(list(objects.objects), index):
            placed += 1
            if placement.active:
                active += 1
            if placement.variants:
                resolved += 1
                variants += len(placement.variants)
                for variant in placement.variants:
                    by_codec[variant.codec] += 1
            else:
                missing[leaf_of(placement.path)] += 1
        if args.limit and areas >= args.limit:
            break

    print(f"areas {areas} sound objects {placed} active {active} resolved {resolved} "
          f"unresolved {placed - resolved} variants {variants}")
    if by_codec:
        print("codecs", dict(by_codec.most_common()))
    for leaf, count in missing.most_common(10):
        print(f"  missing {leaf} x{count}")
    return 0


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())
