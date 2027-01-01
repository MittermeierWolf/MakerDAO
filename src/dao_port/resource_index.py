"""Build a metadata-only resource candidate index.

The precedence in this first index is an explicit heuristic for investigation,
not a claim that it exactly reproduces the original engine's override rules.
"""

from __future__ import annotations

import argparse
import json
import os
import re
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from dataclasses import asdict, dataclass
from pathlib import Path

from .content_catalog import load_catalog, parse_manifest
from .content_overlay import ContentOverlay, has_container_suffix, is_loose_override_path
from .resource_inventory import inspect_table, inventory

# ``audio/vo`` and ``loc`` appear in the shipped installation. The bare
# two-letter-region segment is a fallback because some localized containers
# live in differently named directories.
_LANGUAGE_IN_VOICE_PATH = re.compile(
    r"(?:^|/)(?:audio/vo|vo|loc|localization)/([a-z]{2}-[a-z]{2})(?:/|$)", re.IGNORECASE
)
_LANGUAGE_SEGMENT = re.compile(r"(?:^|/)([a-z]{2}-[a-z]{2})(?:/|$)", re.IGNORECASE)


@dataclass(frozen=True)
class ResourceCandidate:
    name: str
    container: str
    version: str | None
    offset: int
    stored_bytes: int
    unpacked_bytes: int | None
    layer: str
    precedence: int
    content_uid: str | None
    manifest_priority: int | None
    content_enabled: bool | None
    language: str | None
    content_module: str | None
    extends_module: str | None
    mod_priority: int = 0
    loose: bool = False


def detect_language(path: Path) -> str | None:
    """Return the normalized language tag found in a container path.

    The path layout is observed data, not a documented engine contract. A
    ``None`` result means the container is not language-scoped by its path.
    """

    text = path.as_posix()
    for pattern in (_LANGUAGE_IN_VOICE_PATH, _LANGUAGE_SEGMENT):
        match = pattern.search(text)
        if match:
            return match.group(1).lower()
    return None


def select_for_language(
    candidates: list[ResourceCandidate], language: str
) -> list[ResourceCandidate]:
    """Drop candidates localized in a language other than ``language``.

    Neutral candidates are always kept. This models a first approximation of
    language selection; the real fallback order still needs runtime evidence.
    """

    wanted = language.lower()
    return [
        candidate
        for candidate in candidates
        if candidate.language is None or candidate.language == wanted
    ]


_PATCH_NUMBER = re.compile(r"patch(\d+)", re.IGNORECASE)


def patch_number(container: str) -> int:
    """Patch index of a container path, or ``-1`` when it is not a patch ``.erf``.

    Patches are cumulative: ``patch003.erf`` carries the newest copy of every
    file it ships and must win over ``patch002.erf``. Measured on the install,
    169 of 201 sampled names that appear in more than one patch have different
    payloads between the oldest and newest copy, so the order is load-bearing.
    """

    match = _PATCH_NUMBER.search(Path(container).name)
    return int(match.group(1)) if match else -1


def candidate_order(
    candidate: ResourceCandidate,
) -> tuple[int, int, int, int, int, str]:
    """Ordering key used by the heuristic resolution.

    Readable containers win over opaque V2.2 containers first (the port cannot
    decrypt V2.2 payloads, so a readable copy with the same name is preferred
    rather than shadowing it with unreadable bytes). Then higher layer
    precedence wins, then the higher manifest ``Priority``, then the newest
    patch, then the higher mod-stack priority (MO2 profile order; base install
    is 0), then a stable path order. This is deliberately centralized so a
    later runtime can replace one policy instead of duplicating sort logic.
    """

    return (
        1 if candidate.version == "V2.2" else 0,
        -candidate.precedence,
        -(candidate.manifest_priority if candidate.manifest_priority is not None else -1),
        -patch_number(candidate.container),
        -candidate.mod_priority,
        candidate.container.lower(),
    )


def candidate_is_loadable(
    candidate: ResourceCandidate,
    language: str | None = None,
    include_disabled: bool = False,
) -> bool:
    """Return whether a candidate survives the current selection heuristics."""

    if not include_disabled and candidate.content_enabled is False:
        return False
    if (
        language is not None
        and candidate.language is not None
        and candidate.language != language.lower()
    ):
        return False
    return True


def resolve_candidates(
    candidates: list[ResourceCandidate],
    language: str | None = None,
    include_disabled: bool = False,
) -> list[ResourceCandidate]:
    """Return loadable candidates in precedence order.

    All rejected candidates are simply omitted from this list; callers that need
    an audit trail should compare against the original candidate list. The first
    element is the provisional winner, not a proven engine decision.
    """

    kept = [
        candidate
        for candidate in candidates
        if candidate_is_loadable(candidate, language, include_disabled)
    ]
    kept.sort(key=candidate_order)
    return kept


def layer_for(path: Path) -> tuple[str, int]:
    parts = [part.lower() for part in path.parts]
    if "override" in parts:
        return "override", 400
    if "addins" in parts:
        return "addins", 300
    if "modules" in parts and "patch" in parts:
        return "modules_patch", 250
    if "modules" in parts:
        return "modules", 200
    if "packages" in parts and "patch" in parts:
        return "packages_patch", 150
    if "packages" in parts:
        return "packages", 100
    return "other", 0


def _addin_metadata(catalog) -> dict:
    return {
        Path(item.manifest).parent.name.lower(): item
        for item in catalog.items
        if item.kind == "addin"
    }


def _candidates_for_table(
    container_text: str,
    relative_text: str,
    version: str | None,
    entries,
    addin_metadata: dict,
    mod_priority: int = 0,
) -> list[ResourceCandidate]:
    relative = Path(relative_text)
    layer, precedence = layer_for(relative)
    content = None
    if layer == "addins":
        parts = relative.parts
        if len(parts) > 1:
            content = addin_metadata.get(parts[1].lower())
    language = detect_language(relative)
    # A mod row in modlist.txt is the user's enable state; only base-install
    # addin manifests keep their shipped Enabled attribute.
    content_enabled = content.enabled if content else None
    if content is not None and mod_priority > 0:
        content_enabled = None
    candidates: list[ResourceCandidate] = []
    for entry in entries:
        if not entry.name:
            continue
        candidates.append(
            ResourceCandidate(
                name=entry.name,
                container=container_text,
                version=version,
                offset=entry.offset,
                stored_bytes=entry.stored_bytes,
                unpacked_bytes=entry.unpacked_bytes,
                layer=layer,
                precedence=precedence,
                content_uid=content.uid if content else None,
                manifest_priority=content.priority if content else None,
                content_enabled=content_enabled,
                language=language,
                content_module=content.uid if content else None,
                extends_module=content.extended_module_uid if content else None,
                mod_priority=mod_priority,
            )
        )
    return candidates


def _candidates_for_header(
    root_path: Path,
    header,
    addin_metadata: dict,
    max_entries: int,
) -> list[ResourceCandidate]:
    if not header.recognized:
        return []
    container = root_path / header.path
    table = inspect_table(container, root_path, max_entries)
    if not table.supported:
        return []
    relative = container.relative_to(root_path).as_posix()
    return _candidates_for_table(
        header.path, relative, header.version, table.entries, addin_metadata
    )


def _loose_override_candidate(relative: str, size: int, mod_priority: int) -> ResourceCandidate:
    return ResourceCandidate(
        name=relative.rsplit("/", 1)[-1],
        container=relative,
        version=None,
        offset=0,
        stored_bytes=size,
        unpacked_bytes=None,
        layer="override",
        precedence=400,
        content_uid=None,
        manifest_priority=None,
        content_enabled=None,
        language=detect_language(Path(relative)),
        content_module=None,
        extends_module=None,
        mod_priority=mod_priority,
        loose=True,
    )


def _append_loose_override_files(
    index: dict[str, list[ResourceCandidate]],
    root_path: Path,
) -> None:
    for directory, dirnames, filenames in os.walk(root_path):
        dirnames.sort()
        filenames.sort()
        for filename in filenames:
            path = Path(directory) / filename
            try:
                if not path.is_file():
                    continue
                relative = path.relative_to(root_path).as_posix()
                if has_container_suffix(relative) or not is_loose_override_path(relative):
                    continue
                size = path.stat().st_size
            except OSError:
                continue
            candidate = _loose_override_candidate(relative, size, 0)
            index[candidate.name].append(candidate)


def _overlay_addin_metadata(overlay: ContentOverlay) -> dict:
    metadata: dict = {}
    for key in sorted(overlay.files):
        entry = overlay.files[key]
        parts = key.split("/")
        if len(parts) != 3 or parts[0] not in {"addins", "offers"} or parts[2] != "manifest.xml":
            continue
        items, _ = parse_manifest(entry.physical)
        for item in items:
            if item.kind == "addin":
                metadata[parts[1]] = item
    return metadata


def build_overlay_index(
    overlay: ContentOverlay,
    max_entries: int = 100_000,
) -> dict[str, list[ResourceCandidate]]:
    """Build the resource index over a merged MO2-style content overlay."""

    index: dict[str, list[ResourceCandidate]] = defaultdict(list)
    addin_metadata = _overlay_addin_metadata(overlay)
    for key in sorted(overlay.files):
        entry = overlay.files[key]
        relative = entry.relative
        if has_container_suffix(relative):
            try:
                table = inspect_table(entry.physical, None, max_entries)
            except OSError:
                continue
            if not table.supported or not table.header.recognized:
                continue
            for candidate in _candidates_for_table(
                relative,
                relative,
                table.header.version,
                table.entries,
                addin_metadata,
                entry.priority,
            ):
                index[candidate.name].append(candidate)
        elif is_loose_override_path(relative):
            try:
                size = entry.physical.stat().st_size
            except OSError:
                continue
            candidate = _loose_override_candidate(relative, size, entry.priority)
            index[candidate.name].append(candidate)
    for candidates in index.values():
        candidates.sort(key=candidate_order)
    return dict(index)


_INDEX_ROOT: Path | None = None
_INDEX_ADDIN_METADATA: dict = {}
_INDEX_MAX_ENTRIES = 100_000


def _init_index_worker(root_text: str, max_entries: int) -> None:
    global _INDEX_ROOT, _INDEX_ADDIN_METADATA, _INDEX_MAX_ENTRIES
    _INDEX_ROOT = Path(root_text)
    _INDEX_ADDIN_METADATA = _addin_metadata(load_catalog(_INDEX_ROOT))
    _INDEX_MAX_ENTRIES = max_entries


def _worker_index_headers(headers: list) -> list[ResourceCandidate]:
    assert _INDEX_ROOT is not None
    candidates: list[ResourceCandidate] = []
    for header in headers:
        candidates.extend(
            _candidates_for_header(_INDEX_ROOT, header, _INDEX_ADDIN_METADATA, _INDEX_MAX_ENTRIES)
        )
    return candidates


def build_index(
    root: str | Path,
    max_entries: int = 100_000,
    workers: int = 1,
) -> dict[str, list[ResourceCandidate]]:
    root_path = Path(root).expanduser().resolve()
    index: dict[str, list[ResourceCandidate]] = defaultdict(list)
    addin_metadata = _addin_metadata(load_catalog(root_path))
    headers = inventory(root_path)

    if workers <= 1 or len(headers) <= 1:
        for header in headers:
            for candidate in _candidates_for_header(root_path, header, addin_metadata, max_entries):
                index[candidate.name].append(candidate)
    else:
        chunks = [headers[pos : pos + 32] for pos in range(0, len(headers), 32)]
        worker_count = max(1, min(workers, len(chunks)))
        with ProcessPoolExecutor(
            max_workers=worker_count,
            initializer=_init_index_worker,
            initargs=(str(root_path), max_entries),
        ) as pool:
            for candidates in pool.map(_worker_index_headers, chunks):
                for candidate in candidates:
                    index[candidate.name].append(candidate)

    _append_loose_override_files(index, root_path)
    for candidates in index.values():
        candidates.sort(key=candidate_order)
    return dict(index)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build a metadata-only ERF/RIM resource index")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--name", help="show candidates for one exact resource name")
    parser.add_argument("--language", help="only keep neutral or this language")
    parser.add_argument(
        "--include-disabled",
        action="store_true",
        help="keep candidates whose AddIn manifest has Enabled=0",
    )
    parser.add_argument(
        "--resolve-summary",
        action="store_true",
        help="report winners and how many resources collapse to one loadable candidate",
    )
    parser.add_argument(
        "--summary", action="store_true", help="show counts instead of all candidates"
    )
    parser.add_argument("--pretty", action="store_true")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the container sweep (1 = sequential)",
    )
    args = parser.parse_args(argv)
    index = build_index(args.root, workers=args.workers)
    language = args.language.lower() if args.language else None
    if args.name:
        candidates = resolve_candidates(index.get(args.name, []), language, args.include_disabled)
        payload = {"name": args.name, "candidates": [asdict(item) for item in candidates]}
    elif args.resolve_summary:
        winners = Counter()
        sizes = Counter()
        changed = 0
        for name, items in index.items():
            resolved = resolve_candidates(items, language, args.include_disabled)
            sizes[min(len(resolved), 2)] += 1
            if not resolved:
                winners["none"] += 1
                continue
            winners[resolved[0].layer] += 1
            if resolved[0] != items[0]:
                changed += 1
        payload = {
            "language": language,
            "include_disabled": args.include_disabled,
            "resources": len(index),
            "resources_by_loadable_candidates": {
                "0": sizes[0],
                "1": sizes[1],
                "2+": sizes[2],
            },
            "winners_by_layer": dict(winners.most_common()),
            "winner_changed_by_filter": changed,
        }
    elif args.summary:
        collisions = sum(len(items) > 1 for items in index.values())
        layer_counts = Counter(candidate.layer for items in index.values() for candidate in items)
        layer_combinations = Counter(
            "+".join(sorted({candidate.layer for candidate in items}))
            for items in index.values()
            if len(items) > 1
        )
        language_counts = Counter(
            candidate.language
            for items in index.values()
            for candidate in items
            if candidate.language
        )
        module_counts = Counter(
            candidate.extends_module
            for items in index.values()
            for candidate in items
            if candidate.extends_module
        )
        language_only_collisions = sum(
            1
            for items in index.values()
            if len(items) > 1
            and all(candidate.language is not None for candidate in items)
            and len({candidate.language for candidate in items}) > 1
        )
        payload = {
            "resources": len(index),
            "collisions": collisions,
            "candidates": sum(len(items) for items in index.values()),
            "candidates_by_layer": dict(sorted(layer_counts.items())),
            "candidates_by_language": dict(language_counts.most_common()),
            "candidates_by_extends_module": dict(module_counts.most_common()),
            "language_only_collisions": language_only_collisions,
            "collision_layer_combinations": dict(layer_combinations.most_common()),
        }
    else:
        payload = {name: [asdict(item) for item in items] for name, items in sorted(index.items())}
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
