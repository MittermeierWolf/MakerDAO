"""Select and combine talk tables for one campaign context.

This module uses the observed installation layout: campaign/package tables,
the selected module's tables, and explicitly active Addin tables. Offer tables
are opt-in because `OfferItem` has no `Enabled` bit in the shipped catalog.
Language selection is exact; no locale fallback is invented. `_f` tables are
reported as a separate sparse variant, not silently chosen as the displayed
text.

The engine's final table-loading order is not established. The set therefore
keeps source paths and detects conflicting text for one string id. Identical
duplicates are harmless in the current data; differing strings are reported
as a conflict rather than resolved by an assumed last-wins order.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass
from pathlib import Path
from typing import Collection

from .content_catalog import ContentItem, load_catalog
from .module_config import CampaignConfig
from .talk_table import MISSING_STRING_REF, TalkTable, TalkTableError, read_talk_table

logger = logging.getLogger(__name__)


class TalkTableSetError(ValueError):
    """Raised when selected talk tables cannot be read safely."""


@dataclass(frozen=True)
class TalkTablePaths:
    """Exact-language table paths selected from the installation layout."""

    language: str
    base: tuple[Path, ...]
    f_variant: tuple[Path, ...]
    directories: tuple[Path, ...]


@dataclass(frozen=True)
class _MergedText:
    text: str | None
    sources: tuple[str, ...]
    conflict: bool


@dataclass(frozen=True)
class TalkStringResolution:
    """Base and `_f` values for one string reference, without choosing one."""

    string_ref: int
    status: str
    base_text: str | None
    f_variant_text: str | None
    base_sources: tuple[str, ...] = ()
    f_variant_sources: tuple[str, ...] = ()
    base_conflict: bool = False
    f_variant_conflict: bool = False

    def to_dict(self) -> dict[str, object]:
        return {
            "string_ref": self.string_ref,
            "status": self.status,
            "base_text": self.base_text,
            "f_variant_text": self.f_variant_text,
            "base_sources": list(self.base_sources),
            "f_variant_sources": list(self.f_variant_sources),
            "base_conflict": self.base_conflict,
            "f_variant_conflict": self.f_variant_conflict,
        }


def _addin_directories(
    root: Path,
    active_addins: Collection[str] | None,
    include_disabled: bool,
) -> tuple[Path, ...]:
    catalog = load_catalog(root)
    by_directory: dict[str, ContentItem] = {}
    for item in catalog.items:
        if item.kind == "addin":
            directory = Path(item.manifest).parent.name.lower()
            by_directory[directory] = item

    if active_addins is None:
        names = {
            name
            for name, item in by_directory.items()
            if include_disabled or item.enabled is not False
        }
    else:
        names = {name.lower() for name in active_addins}
        names = {
            name
            for name in names
            if include_disabled
            or name not in by_directory
            or by_directory[name].enabled is not False
        }

    directories: list[Path] = []
    for name in sorted(names):
        manifest_item = by_directory.get(name)
        actual_name = Path(manifest_item.manifest).parent.name if manifest_item else name
        addin_root = root / "Addins" / actual_name
        directories.extend(
            (
                addin_root / "core" / "data" / "talktables",
                addin_root / "module" / "data" / "talktables",
            )
        )
    return tuple(directories)


def _offer_directories(root: Path, active_offers: Collection[str]) -> tuple[Path, ...]:
    return tuple(
        directory
        for name in sorted({value.lower() for value in active_offers})
        for directory in (
            root / "Offers" / name / "core" / "data" / "talktables",
            root / "Offers" / name / "module" / "data" / "talktables",
        )
    )


def select_talk_table_paths(
    root: str | Path,
    campaign: CampaignConfig,
    language: str,
    active_addins: Collection[str] | None = None,
    include_disabled: bool = False,
    active_offers: Collection[str] = (),
) -> TalkTablePaths:
    """Select table files by campaign/package/Addin data scope and exact locale.

    This is a deterministic content-layout policy, not a proven engine load
    order. It retains all selected tables; merging and conflict detection are
    performed by :class:`TalkTableSet`.
    """

    selected_language = language.strip().lower()
    if not selected_language:
        raise TalkTableSetError("a language tag is required to select talk tables")
    root_path = Path(root).expanduser().resolve()

    directories = {
        root_path / "packages" / package / "data" / "talktables"
        for package in {"core", *campaign.packages}
    }
    directories.add(campaign.module_directory / "data" / "talktables")
    directories.update(_addin_directories(root_path, active_addins, include_disabled))
    directories.update(_offer_directories(root_path, active_offers))

    base: set[Path] = set()
    f_variant: set[Path] = set()
    ordered_directories = tuple(sorted(directories, key=lambda path: path.as_posix().lower()))
    for directory in ordered_directories:
        if not directory.is_dir():
            continue
        for path in directory.iterdir():
            if not path.is_file() or path.suffix.lower() != ".tlk":
                continue
            stem = path.stem.lower()
            if stem.endswith(f"_{selected_language}_f"):
                f_variant.add(path)
            elif stem.endswith(f"_{selected_language}"):
                base.add(path)

    def key(path: Path) -> str:
        return path.as_posix().lower()

    return TalkTablePaths(
        language=selected_language,
        base=tuple(sorted(base, key=key)),
        f_variant=tuple(sorted(f_variant, key=key)),
        directories=ordered_directories,
    )


def _merge_tables(tables: tuple[TalkTable, ...], root: Path) -> dict[int, _MergedText]:
    accumulated: dict[int, tuple[str, set[str], bool]] = {}
    for table in tables:
        source = (
            table.path.relative_to(root).as_posix()
            if table.path is not None and table.path.is_relative_to(root)
            else "<memory>" if table.path is None else table.path.as_posix()
        )
        for string_id, text in table.text_map().items():
            if string_id == MISSING_STRING_REF:
                continue
            current = accumulated.get(string_id)
            if current is None:
                accumulated[string_id] = (text, {source}, False)
            else:
                first_text, sources, conflict = current
                sources.add(source)
                accumulated[string_id] = (first_text, sources, conflict or first_text != text)

    return {
        string_id: _MergedText(
            text=None if conflict else text,
            sources=tuple(sorted(sources)),
            conflict=conflict,
        )
        for string_id, (text, sources, conflict) in accumulated.items()
    }


@dataclass(frozen=True)
class TalkTableSet:
    """Loaded base and `_f` tables, indexed with duplicate/conflict reporting."""

    root: Path
    language: str
    base_tables: tuple[TalkTable, ...]
    f_variant_tables: tuple[TalkTable, ...]
    directories: tuple[Path, ...]
    _base: dict[int, _MergedText]
    _f_variant: dict[int, _MergedText]

    @classmethod
    def from_paths(cls, paths: TalkTablePaths, root: str | Path) -> TalkTableSet:
        root_path = Path(root).expanduser().resolve()
        try:
            base_tables = tuple(read_talk_table(path) for path in paths.base)
            f_tables = tuple(read_talk_table(path) for path in paths.f_variant)
        except (OSError, TalkTableError) as error:
            raise TalkTableSetError(f"cannot read selected talk table: {error}") from error
        return cls(
            root=root_path,
            language=paths.language,
            base_tables=base_tables,
            f_variant_tables=f_tables,
            directories=paths.directories,
            _base=_merge_tables(base_tables, root_path),
            _f_variant=_merge_tables(f_tables, root_path),
        )

    @classmethod
    def from_tables(
        cls,
        base_tables: tuple[TalkTable, ...],
        f_variant_tables: tuple[TalkTable, ...] = (),
        language: str = "",
        root: str | Path = ".",
    ) -> TalkTableSet:
        root_path = Path(root).expanduser().resolve()
        return cls(
            root=root_path,
            language=language,
            base_tables=base_tables,
            f_variant_tables=f_variant_tables,
            directories=(),
            _base=_merge_tables(base_tables, root_path),
            _f_variant=_merge_tables(f_variant_tables, root_path),
        )

    def resolve(self, string_ref: int) -> TalkStringResolution:
        if string_ref == MISSING_STRING_REF:
            return TalkStringResolution(string_ref, "no_string_ref", None, None)
        base = self._base.get(string_ref)
        female = self._f_variant.get(string_ref)
        if base is None and female is None:
            return TalkStringResolution(string_ref, "not_found", None, None)

        base_conflict = base is not None and base.conflict
        female_conflict = female is not None and female.conflict
        status = "conflict" if base_conflict or female_conflict else "resolved"
        if not status == "conflict" and base is None and female is not None:
            status = "f_variant_only"
        elif (
            status != "conflict"
            and base is not None
            and female is not None
            and base.text != female.text
        ):
            status = "f_variant_available"
        return TalkStringResolution(
            string_ref=string_ref,
            status=status,
            base_text=None if base is None else base.text,
            f_variant_text=None if female is None else female.text,
            base_sources=() if base is None else base.sources,
            f_variant_sources=() if female is None else female.sources,
            base_conflict=base_conflict,
            f_variant_conflict=female_conflict,
        )

    def summary(self) -> dict[str, object]:
        return {
            "language": self.language,
            "base_table_count": len(self.base_tables),
            "f_variant_table_count": len(self.f_variant_tables),
            "base_string_count": len(self._base),
            "f_variant_string_count": len(self._f_variant),
            "base_conflict_count": sum(value.conflict for value in self._base.values()),
            "f_variant_conflict_count": sum(
                value.conflict for value in self._f_variant.values()
            ),
        }


def load_runtime_talk_tables(
    root: str | Path,
    campaign: CampaignConfig,
    language: str,
    active_addins: Collection[str] | None = None,
    include_disabled: bool = False,
    active_offers: Collection[str] = (),
) -> TalkTableSet:
    """Select/read the module, base-package and active Addin talk tables."""

    paths = select_talk_table_paths(
        root,
        campaign,
        language,
        active_addins=active_addins,
        include_disabled=include_disabled,
        active_offers=active_offers,
    )
    return TalkTableSet.from_paths(paths, root)
