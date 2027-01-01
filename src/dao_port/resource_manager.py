"""Resolve and read game resources through the metadata-only index.

``resource_index`` builds the candidate map; this module is the runtime-facing
lookup: it normalizes names, applies the current selection policy (layer,
manifest priority, language, ``Enabled``, active addins) and reads the winning
payload from the container in memory.

The policy is still heuristic and must not be described as the engine's final
order. Layer and manifest priority leave 30.767 names tied on the real
installation, so the remaining order (container search order inside a package,
texture quality, module activation) is not modelled yet. Every resolution is
logged so a mismatch can be traced to the chosen candidate.
"""

from __future__ import annotations

import argparse
import json
import logging
from collections.abc import Collection
from dataclasses import dataclass
from pathlib import Path

from .content_overlay import ContentOverlay
from .index_cache import load_index
from .mod_stack import ModProfile, load_mo2_instance, load_modlist_profile
from .resource_container import ResourcePayloadError, read_entry_payload
from .resource_index import (
    ResourceCandidate,
    build_overlay_index,
    candidate_order,
    resolve_candidates,
)

logger = logging.getLogger(__name__)


class ResourceManagerError(ValueError):
    """Raised when a resource cannot be resolved or read."""


@dataclass(frozen=True)
class Resolution:
    name: str
    winner: ResourceCandidate | None
    candidates: tuple[ResourceCandidate, ...]
    ambiguous: bool
    tied: bool = False

    @property
    def missing(self) -> bool:
        return self.winner is None

    def to_dict(self) -> dict[str, object]:
        winner = None
        if self.winner is not None:
            winner = {
                "container": self.winner.container,
                "entry": self.winner.name,
                "layer": self.winner.layer,
                "precedence": self.winner.precedence,
                "language": self.winner.language,
                "content_enabled": self.winner.content_enabled,
                "manifest_priority": self.winner.manifest_priority,
            }
        return {
            "name": self.name,
            "winner": winner,
            "candidate_count": len(self.candidates),
            "ambiguous": self.ambiguous,
            "tied": self.tied,
            "candidates": [
                {
                    "container": candidate.container,
                    "entry": candidate.name,
                    "layer": candidate.layer,
                    "precedence": candidate.precedence,
                    "language": candidate.language,
                    "content_enabled": candidate.content_enabled,
                }
                for candidate in self.candidates
            ],
        }


def addin_of(container: str) -> str | None:
    """Return the addin directory name of a container path, if it is one.

    Addin content lives under ``Addins/<addin>/...``. The directory name is the
    only stable identity observed in the installation; the CIF manifest lives in
    the same directory.
    """

    parts = container.replace("\\", "/").split("/")
    if len(parts) > 1 and parts[0].lower() == "addins":
        return parts[1].lower()
    return None


def _scope_key(candidate: ResourceCandidate) -> tuple[int, int, int]:
    """Sort key prefix that decides a winner: layer, priority, mod order."""

    return (
        -candidate.precedence,
        -(candidate.manifest_priority if candidate.manifest_priority is not None else -1),
        -candidate.mod_priority,
    )


def _normalize(index: dict[str, list[ResourceCandidate]]) -> dict[str, list[ResourceCandidate]]:
    """Return a case-insensitive copy of an index, preserving candidate order."""

    normalized: dict[str, list[ResourceCandidate]] = {}
    for key, candidates in index.items():
        normalized.setdefault(key.lower(), []).extend(candidates)
    for candidates in normalized.values():
        candidates.sort(key=candidate_order)
    return normalized


_LOW_LOD_SUFFIXES = ("_ll", "_lowlod")


def variant_candidates(
    name: str, gender: str | None = None, lod: str | None = None
) -> tuple[str, ...]:
    """Ordered names to try for a resource, most specific variant first.

    ``_ll``/``_lowlod`` are the low-LOD spellings (2.581 ``.mmh`` + 2.581
    ``.phy`` and 2.928 ``.dds`` entries on the retail install) and ``_m``/``_f``
    the gendered ones. An explicit request for a variant must win over the
    generic asset, so the suffixed name comes first and the plain name last.
    """
    stem, dot, extension = name.rpartition(".")
    if not dot:
        return (name,)
    gender_suffix = f"_{gender[0].lower()}" if gender else ""
    lod_suffixes = _LOW_LOD_SUFFIXES if lod and lod.lower().startswith("low") else ()
    ordered: list[str] = []
    for lod_suffix in lod_suffixes:
        if gender_suffix:
            ordered.append(f"{stem}{lod_suffix}{gender_suffix}.{extension}")
        ordered.append(f"{stem}{lod_suffix}.{extension}")
    if gender_suffix:
        ordered.append(f"{stem}{gender_suffix}.{extension}")
    ordered.append(name)
    seen: set[str] = set()
    unique: list[str] = []
    for candidate in ordered:
        if candidate not in seen:
            seen.add(candidate)
            unique.append(candidate)
    return tuple(unique)


class ResourceManager:
    """Resolve resource names and read the winning payload in memory."""

    def __init__(
        self,
        root: str | Path,
        index: dict[str, list[ResourceCandidate]] | None = None,
        language: str | None = None,
        include_disabled: bool = False,
        active_addins: Collection[str] | None = None,
        max_entries: int = 100_000,
        use_cache: bool = True,
        cache_dir: Path | None = None,
        index_loose: bool = True,
        mod_profile: ModProfile | None = None,
    ) -> None:
        self.root = Path(root).expanduser().resolve()
        self._loose = None
        self._index_loose = index_loose
        self.language = None if language is None else language.lower()
        self.include_disabled = include_disabled
        self.active_addins = (
            None if active_addins is None else {name.lower() for name in active_addins}
        )
        self.overlay: ContentOverlay | None = None
        if mod_profile is not None:
            if index is not None:
                raise ValueError("an explicit index cannot be combined with a mod profile")
            logger.debug("building overlay resource index for %s", self.root)
            self.overlay = ContentOverlay.from_profile(self.root, mod_profile)
            index = build_overlay_index(self.overlay, max_entries=max_entries)
            source = "overlay"
        elif index is None:
            logger.debug("building resource index for %s", self.root)
            index, source = load_index(
                self.root,
                max_entries,
                use_cache=use_cache,
                cache_dir=cache_dir,
            )
        else:
            source = "explicit"
        logger.debug("resource index source: %s", source)
        self.index = _normalize(index)
        logger.debug(
            "resource manager: %d names, language %s, include_disabled %s, active addins %s",
            len(self.index),
            self.language,
            self.include_disabled,
            "all" if self.active_addins is None else sorted(self.active_addins),
        )

    @property
    def loose(self):
        """Loose-file index (media lives on disk, not in containers). Lazy."""
        if not self._index_loose:
            raise RuntimeError("this ResourceManager was built with index_loose=False")
        if self._loose is None:
            from .loose_files import LooseFileIndex

            self._loose = LooseFileIndex(self.root)
        return self._loose

    def read_loose(self, name: str) -> bytes:
        """Read a file that ships loose on disk."""
        return self.loose.read(name)

    def find_loose(self, name: str):
        return self.loose.find(name)

    def list_loose_extension(self, extension: str) -> list[str]:
        return self.loose.names(extension)

    def _in_scope(self, candidate: ResourceCandidate) -> bool:
        if self.active_addins is None:
            return True
        addin = addin_of(candidate.container)
        return addin is None or addin in self.active_addins

    def resolve(self, name: str) -> Resolution:
        key = name.lower()
        candidates = [
            candidate for candidate in self.index.get(key, []) if self._in_scope(candidate)
        ]
        kept = tuple(resolve_candidates(candidates, self.language, self.include_disabled))
        winner = kept[0] if kept else None
        containers = {candidate.container for candidate in kept}
        ambiguous = len(containers) > 1
        tied = False
        if winner is not None:
            scope = _scope_key(winner)
            tied = any(_scope_key(candidate) == scope for candidate in kept[1:])
        if winner is None:
            logger.debug("resource %r has no loadable candidate", name)
        elif tied:
            logger.warning(
                "resource %r has no decisive layer/priority: %d containers tie; using %s",
                name,
                len(containers),
                winner.container,
            )
        else:
            logger.debug(
                "resource %r -> %s:%s%s",
                name,
                winner.container,
                winner.name,
                f" ({len(containers)} candidates)" if ambiguous else "",
            )
        return Resolution(
            name=name,
            winner=winner,
            candidates=kept,
            ambiguous=ambiguous,
            tied=tied,
        )

    def resolve_variant(
        self, name: str, gender: str | None = None, lod: str | None = None
    ) -> Resolution:
        """Resolve ``name``, preferring an explicitly requested variant."""
        for variant in variant_candidates(name, gender, lod):
            resolution = self.resolve(variant)
            if resolution.winner is not None:
                return resolution
        return self.resolve(name)

    def _physical_path(self, candidate: ResourceCandidate) -> Path:
        if self.overlay is not None:
            found = self.overlay.find(candidate.container)
            if found is None:
                raise ResourceManagerError(
                    f"resource source missing from overlay: {candidate.container!r}"
                )
            return found.physical
        return self.root / candidate.container

    def path(self, name: str) -> Path:
        resolution = self.resolve(name)
        if resolution.winner is None:
            raise ResourceManagerError(f"resource {name!r} was not found")
        return self._physical_path(resolution.winner)

    def read(self, name: str) -> bytes:
        return self.read_resolution(self.resolve(name))

    def read_resolution(self, resolution: Resolution) -> bytes:
        winner = resolution.winner
        if winner is None:
            raise ResourceManagerError(f"resource {resolution.name!r} was not found")
        source = self._physical_path(winner)
        try:
            if winner.loose:
                return source.read_bytes()
            return read_entry_payload(source, winner.name)
        except (ResourcePayloadError, OSError) as error:
            raise ResourceManagerError(str(error)) from error

    def list_extension(self, extension: str) -> list[str]:
        suffix = extension.lower()
        if not suffix.startswith("."):
            suffix = f".{suffix}"
        return sorted(
            {
                candidate.name
                for candidates in self.index.values()
                for candidate in candidates
                if candidate.name.lower().endswith(suffix) and self._in_scope(candidate)
            }
        )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Resolve resources through the content index")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--resolve", action="append", default=[], help="resource name to resolve")
    parser.add_argument("--read", action="store_true", help="read the winning payload size")
    parser.add_argument("--list-ext", help="list resource names with this extension")
    parser.add_argument("--language", help="language tag, e.g. en-us")
    parser.add_argument(
        "--addin",
        action="append",
        default=None,
        help="active addin directory name (repeatable); default keeps every addin",
    )
    parser.add_argument("--include-disabled", action="store_true", help="keep Enabled=0 candidates")
    parser.add_argument(
        "--mo2-instance",
        type=Path,
        help="portable Mod Organizer 2 instance directory (reads ModOrganizer.ini/profiles)",
    )
    parser.add_argument("--profile", help="MO2 profile name (overrides selected_profile)")
    parser.add_argument("--mods", type=Path, help="explicit mods directory for a mod stack")
    parser.add_argument("--modlist", type=Path, help="explicit modlist.txt for a mod stack")
    parser.add_argument(
        "--overwrite",
        type=Path,
        help="explicit MO2 overwrite directory for a mod stack",
    )
    parser.add_argument(
        "--no-cache", action="store_true", help="rebuild the index instead of using the cache"
    )
    parser.add_argument("--cache-dir", type=Path, help="directory for the index cache")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log resolution details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    mod_profile = None
    if args.mo2_instance:
        if args.mods or args.modlist:
            parser.error("--mo2-instance cannot be combined with --mods/--modlist")
        mod_profile = load_mo2_instance(args.mo2_instance, args.profile)
    elif args.mods or args.modlist:
        if not (args.mods and args.modlist):
            parser.error("--mods and --modlist must be used together")
        mod_profile = load_modlist_profile(args.mods, args.modlist, args.overwrite)
    elif args.profile or args.overwrite:
        parser.error("--profile/--overwrite require --mo2-instance or --mods/--modlist")

    manager = ResourceManager(
        args.root,
        language=args.language,
        include_disabled=args.include_disabled,
        active_addins=args.addin,
        use_cache=not args.no_cache,
        cache_dir=args.cache_dir,
        mod_profile=mod_profile,
    )
    payload: dict[str, object] = {}
    if args.list_ext:
        names = manager.list_extension(args.list_ext)
        payload["extension"] = args.list_ext
        payload["count"] = len(names)
        payload["names"] = names
    if args.resolve:
        payload["resolutions"] = []
        for name in args.resolve:
            resolution = manager.resolve(name)
            item = resolution.to_dict()
            if args.read and resolution.winner is not None:
                try:
                    item["bytes"] = len(manager.read_resolution(resolution))
                except ResourceManagerError as error:
                    item["error"] = str(error)
            payload["resolutions"].append(item)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
