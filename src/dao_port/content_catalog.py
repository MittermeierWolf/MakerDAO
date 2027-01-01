"""Read and resolve Dragon Age Origins Addins and Offers manifests.

This module intentionally handles only manifest metadata. It does not execute
the original game, installers, scripts, or resource files.
"""

from __future__ import annotations

import argparse
import json
import sys
import xml.etree.ElementTree as ET
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Iterable, Iterator


@dataclass(frozen=True)
class ContentItem:
    """Metadata from one AddInItem or OfferItem element."""

    kind: str
    manifest: str
    uid: str
    name: str
    extended_module_uid: str | None
    priority: int | None
    enabled: bool | None
    state: int | None
    requires_authorization: bool | None
    presentation: int | None
    format: int | None
    bioware: bool | None
    title: str | None
    description: str | None = None
    publisher: str | None = None
    release_date: str | None = None
    file_size: str | None = None
    version: str | None = None
    game_version: str | None = None
    image: str | None = None
    dependencies: tuple[str, ...] = field(default_factory=tuple)

    @property
    def effective_id(self) -> str:
        return self.uid or self.name or self.manifest


@dataclass
class CatalogDiagnostic:
    severity: str
    message: str
    manifest: str | None = None
    uid: str | None = None


@dataclass
class ContentCatalog:
    root: str
    items: list[ContentItem]
    diagnostics: list[CatalogDiagnostic]

    def enabled_items(self) -> list[ContentItem]:
        """Return items explicitly marked enabled.

        ``State`` is retained as opaque metadata because its exact numeric
        semantics are not established yet. Authorization is also not treated
        as a local license decision by this first prototype.
        """

        return [item for item in self.items if item.enabled is True]

    def ordered_items(self, enabled_only: bool = False) -> list[ContentItem]:
        source = self.enabled_items() if enabled_only else list(self.items)
        return sorted(
            source,
            key=lambda item: (
                item.priority is None,
                -(item.priority if item.priority is not None else 0),
                item.kind,
                item.effective_id.lower(),
            ),
        )

    def dependency_order(self, enabled_only: bool = False) -> list[ContentItem]:
        """Return a stable dependency-first order.

        A manifest's ``ExtendedModuleUID`` is represented as a dependency when
        it names another catalog item. Unknown module IDs remain in the output
        order and generate a diagnostic during loading.
        """

        source = self.ordered_items(enabled_only=enabled_only)
        by_id = {item.effective_id: item for item in source}
        result: list[ContentItem] = []
        visiting: set[str] = set()
        visited: set[str] = set()

        def visit(item: ContentItem) -> None:
            key = item.effective_id
            if key in visited:
                return
            if key in visiting:
                self.diagnostics.append(
                    CatalogDiagnostic("error", "dependency cycle detected", item.manifest, key)
                )
                return
            visiting.add(key)
            for dependency in item.dependencies:
                dependency_item = by_id.get(dependency)
                if dependency_item is not None:
                    visit(dependency_item)
            visiting.remove(key)
            visited.add(key)
            result.append(item)

        for item in source:
            visit(item)
        return result

    def to_dict(self) -> dict[str, object]:
        return {
            "root": self.root,
            "counts": {
                "items": len(self.items),
                "addins": sum(item.kind == "addin" for item in self.items),
                "offers": sum(item.kind == "offer" for item in self.items),
                "enabled": len(self.enabled_items()),
            },
            "items": [asdict(item) for item in self.dependency_order()],
            "diagnostics": [asdict(diagnostic) for diagnostic in self.diagnostics],
        }


def _local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def _int_attr(
    value: str | None, path: Path, name: str, diagnostics: list[CatalogDiagnostic]
) -> int | None:
    if value in (None, ""):
        return None
    try:
        return int(value, 10)
    except ValueError:
        diagnostics.append(
            CatalogDiagnostic(
                "warning", f"invalid integer attribute {name!r}: {value!r}", str(path)
            )
        )
        return None


def _bool_attr(
    value: str | None, path: Path, name: str, diagnostics: list[CatalogDiagnostic]
) -> bool | None:
    if value in (None, ""):
        return None
    normalized = value.strip().lower()
    if normalized in {"1", "true", "yes"}:
        return True
    if normalized in {"0", "false", "no"}:
        return False
    diagnostics.append(
        CatalogDiagnostic("warning", f"invalid boolean attribute {name!r}: {value!r}", str(path))
    )
    return None


def _title(element: ET.Element) -> str | None:
    for child in element:
        if _local_name(child.tag) == "Title":
            value = child.attrib.get("DefaultText")
            if value:
                return value.strip()
            for nested in child.iter():
                if nested is not child and nested.text and nested.text.strip():
                    return nested.text.strip()
    return None


def _localized_field(element: ET.Element, name: str) -> str | None:
    """Read a manifest field, preferring the ``en-us`` child text, then DefaultText."""
    target = name.lower()
    for child in element:
        if _local_name(child.tag).lower() != target:
            continue
        for nested in child.iter():
            if nested is child or _local_name(nested.tag).lower() != "en-us":
                continue
            value = (nested.text or "").strip()
            if value:
                return value
        default = child.attrib.get("DefaultText")
        if default and default.strip():
            return default.strip()
        value = (child.text or "").strip()
        if value:
            return value
        for nested in child.iter():
            if nested is not child:
                found = (nested.text or "").strip()
                if found:
                    return found
    return None


def _iter_manifest_items(path: Path, diagnostics: list[CatalogDiagnostic]) -> Iterator[ContentItem]:
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as exc:
        diagnostics.append(
            CatalogDiagnostic("error", f"could not parse manifest: {exc}", str(path))
        )
        return

    root_type = root.attrib.get("Type", "").lower()
    expected = "offeritem" if root_type == "offer" else "addinitem"
    for element in root.iter():
        local = _local_name(element.tag).lower()
        if local not in {"addinitem", "offeritem"}:
            continue
        kind = "offer" if local == "offeritem" else "addin"
        attrs = element.attrib
        uid = attrs.get("UID", "").strip()
        name = attrs.get("Name", "").strip()
        if not uid and not name:
            diagnostics.append(
                CatalogDiagnostic("warning", "item has neither UID nor Name", str(path))
            )
        if root_type and local != expected:
            diagnostics.append(
                CatalogDiagnostic(
                    "warning", f"{local} found in {root_type} manifest", str(path), uid or None
                )
            )
        extended = attrs.get("ExtendedModuleUID")
        dependencies = (extended.strip(),) if extended and extended.strip() else ()
        yield ContentItem(
            kind=kind,
            manifest=str(path),
            uid=uid,
            name=name,
            extended_module_uid=extended.strip() if extended else None,
            priority=_int_attr(attrs.get("Priority"), path, "Priority", diagnostics),
            enabled=_bool_attr(attrs.get("Enabled"), path, "Enabled", diagnostics),
            state=_int_attr(attrs.get("State"), path, "State", diagnostics),
            requires_authorization=_bool_attr(
                attrs.get("RequiresAuthorization"), path, "RequiresAuthorization", diagnostics
            ),
            presentation=_int_attr(attrs.get("Presentation"), path, "Presentation", diagnostics),
            format=_int_attr(attrs.get("Format"), path, "Format", diagnostics),
            bioware=_bool_attr(attrs.get("BioWare"), path, "BioWare", diagnostics),
            title=_title(element),
            description=_localized_field(element, "Description"),
            publisher=_localized_field(element, "Publisher"),
            release_date=_localized_field(element, "ReleaseDate"),
            file_size=_localized_field(element, "Size"),
            version=_localized_field(element, "Version"),
            game_version=_localized_field(element, "GameVersion"),
            image=_localized_field(element, "Image"),
            dependencies=dependencies,
        )


def _manifest_paths(root: Path) -> Iterable[Path]:
    for directory in (root / "Addins", root / "Offers"):
        if directory.is_dir():
            yield from sorted(directory.glob("*/manifest.xml"))


def parse_manifest(path: str | Path) -> tuple[list[ContentItem], list[CatalogDiagnostic]]:
    """Parse one manifest file into its items and diagnostics."""

    diagnostics: list[CatalogDiagnostic] = []
    manifest_path = Path(path)
    items = list(_iter_manifest_items(manifest_path, diagnostics))
    return items, diagnostics


def load_catalog(root: str | Path) -> ContentCatalog:
    root_path = Path(root).expanduser().resolve()
    diagnostics: list[CatalogDiagnostic] = []
    if not root_path.is_dir():
        diagnostics.append(
            CatalogDiagnostic(
                "error", "installation root does not exist or is not a directory", str(root_path)
            )
        )
        return ContentCatalog(str(root_path), [], diagnostics)

    paths = list(_manifest_paths(root_path))
    if not paths:
        diagnostics.append(
            CatalogDiagnostic(
                "warning",
                "no Addins/*/manifest.xml or Offers/*/manifest.xml files found",
                str(root_path),
            )
        )
    items = [item for path in paths for item in _iter_manifest_items(path, diagnostics)]
    known_ids = {item.effective_id for item in items}
    for item in items:
        for dependency in item.dependencies:
            if dependency not in known_ids and dependency != "Single Player":
                diagnostics.append(
                    CatalogDiagnostic(
                        "info",
                        f"unknown module dependency: {dependency}",
                        item.manifest,
                        item.effective_id,
                    )
                )
    return ContentCatalog(str(root_path), items, diagnostics)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Catalog Dragon Age Origins Addins and Offers manifests"
    )
    parser.add_argument("root", type=Path, help="game installation root")
    parser.add_argument(
        "--enabled-only", action="store_true", help="include only items explicitly marked Enabled=1"
    )
    parser.add_argument("--pretty", action="store_true", help="pretty-print JSON")
    args = parser.parse_args(argv)
    catalog = load_catalog(args.root)
    payload = (
        catalog.to_dict()
        if not args.enabled_only
        else {
            **catalog.to_dict(),
            "items": [asdict(item) for item in catalog.dependency_order(enabled_only=True)],
        }
    )
    print(
        json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None, sort_keys=True)
    )
    return 1 if any(d.severity == "error" for d in catalog.diagnostics) else 0


if __name__ == "__main__":
    sys.exit(main())
