"""Read DAO area-object templates (`UTC`, `UTP`, `UTT`, and `UTM`).

Area files contain references to these templates. This module reads the
resolved GFF3 resource without writing or extracting it and preserves the
complete GFF tree for callers that need type-specific fields. Common identity,
locstring, conversation, and event-script fields are exposed as conveniences.

The GFF format details come from BioWare's GFF V3.2 specification and the
shipped templates. Template labels are observed data labels, not engine
behavior claims. In particular, `LocName` is a GFF3 locstring; this reader
does not resolve its talk-table reference or choose a display language.
"""

from __future__ import annotations

import argparse
import json
import logging
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .area_objects import AreaObjects
from .gff3 import GFF3Error, Struct3, read_gff3_bytes
from .resource_container import ResourcePayloadError, inflate_entry_payload
from .resource_manager import Resolution, ResourceManager, ResourceManagerError

if TYPE_CHECKING:
    from .resource_index import ResourceCandidate
    from .talk_table_set import TalkTableSet

logger = logging.getLogger(__name__)

TEMPLATE_TYPES = {
    ".utc": "UTC",
    ".utp": "UTP",
    ".utt": "UTT",
    ".utm": "UTM",
}
TEMPLATE_EXTENSIONS = tuple(TEMPLATE_TYPES)
PROTECTED_CONTAINER_VERSION = "V2.2"
OBJECT_TEMPLATE_EXTENSIONS = {
    "creature": ".utc",
    "placeable": ".utp",
    "trigger": ".utt",
}


class AreaTemplateError(ValueError):
    """Raised when a template is missing, protected, or not valid GFF3."""


@dataclass(frozen=True)
class AreaTemplate:
    """One decoded object template with its complete GFF3 root."""

    source: Path | None
    resource_name: str | None
    file_type: str
    version: str
    struct_count: int
    root: Struct3
    template_resref: str | None
    tag: str | None
    loc_name: dict[str, object] | None
    description: dict[str, object] | None
    conversation: str | None
    dialog_resref: str | None
    event_script: str | None
    sound_set: str | None = None
    rank: int | None = None
    group_id: int | None = None
    team_id: int | None = None
    health: int | None = None
    max_health: int | None = None


@dataclass(frozen=True)
class TemplateReferenceResolution:
    """Existence lookup for one conversation or script resref.

    The payload is not read and no execution semantics are implied. ``field``
    names the template field (``conversation``, ``dialog_resref`` or
    ``event_script``); ``extension`` is the observed target suffix.
    """

    field: str
    resref: str | None
    extension: str
    resource_name: str | None
    status: str
    container: str | None = None
    ambiguous: bool = False
    tied: bool = False

    def to_dict(self) -> dict[str, object]:
        return {
            "field": self.field,
            "resref": self.resref,
            "extension": self.extension,
            "resource_name": self.resource_name,
            "status": self.status,
            "container": self.container,
            "ambiguous": self.ambiguous,
            "tied": self.tied,
        }


@dataclass(frozen=True)
class ResolvedAreaTemplate:
    """One unique template resource loaded for the area's objects."""

    resource_name: str
    container: str
    ambiguous: bool
    tied: bool
    template: AreaTemplate
    references: tuple[TemplateReferenceResolution, ...] = ()


@dataclass(frozen=True)
class AreaObjectTemplateBinding:
    """Template lookup result for one placed object index."""

    object_index: int
    kind: str
    template_resref: str | None
    resource_name: str | None
    status: str
    container: str | None = None
    ambiguous: bool = False
    tied: bool = False
    template_index: int | None = None


@dataclass(frozen=True)
class AreaTemplateBindings:
    """Unique loaded templates plus one ordered binding per area object."""

    bindings: tuple[AreaObjectTemplateBinding, ...]
    templates: tuple[ResolvedAreaTemplate, ...]

    def to_dict(
        self,
        talk_tables: TalkTableSet | None = None,
        references: bool = False,
    ) -> dict[str, object]:
        counts: dict[str, int] = {}
        for binding in self.bindings:
            counts[binding.status] = counts.get(binding.status, 0) + 1
        catalog: list[dict[str, object]] = []
        for resolved in self.templates:
            item = {
                "container": resolved.container,
                "ambiguous": resolved.ambiguous,
                "tied": resolved.tied,
                **summary(resolved.template),
            }
            if talk_tables is not None:
                for label in ("loc_name", "description"):
                    locstring = getattr(resolved.template, label)
                    item[f"{label}_resolution"] = (
                        None
                        if locstring is None
                        else talk_tables.resolve(int(locstring["string_ref"])).to_dict()
                    )
            if references:
                item["references"] = {
                    reference.field: reference.to_dict()
                    for reference in resolved.references
                }
            catalog.append(item)
        return {
            "binding_count": len(self.bindings),
            "counts": dict(sorted(counts.items())),
            "bindings": [
                {
                    "object_index": binding.object_index,
                    "kind": binding.kind,
                    "template_resref": binding.template_resref,
                    "resource_name": binding.resource_name,
                    "status": binding.status,
                    "container": binding.container,
                    "ambiguous": binding.ambiguous,
                    "tied": binding.tied,
                    "template_index": binding.template_index,
                }
                for binding in self.bindings
            ],
            "templates": catalog,
        }


def _string(root: Struct3, label: str) -> str | None:
    field = root.fields.get(label)
    if field is None or field.type not in (10, 11) or not isinstance(field.value, str):
        return None
    return field.value


def _int(root: Struct3, label: str) -> int | None:
    field = root.fields.get(label)
    if field is None or not isinstance(field.value, int) or isinstance(field.value, bool):
        return None
    return field.value


def _locstring(root: Struct3, label: str) -> dict[str, object] | None:
    field = root.fields.get(label)
    if field is None or field.type != 12 or not isinstance(field.value, dict):
        return None
    return field.value


def _number(root: Struct3, label: str) -> float | None:
    field = root.fields.get(label)
    if field is None:
        return None
    if isinstance(field.value, int) and not isinstance(field.value, bool):
        return float(field.value)
    if isinstance(field.value, float):
        return field.value
    return None


def _creature_template_health(root: Struct3, file_type: str) -> tuple[int, int] | None:
    """Derive (current, max) health from a UTC PropertyList.

    ``properties.gda`` defines Health (index 7) as a depletable property with
    minimum 1, default base 1, and engineLink 6 = Formula_Health
    (``max(Constitution - 10, 0) * 5``). A template PropertyList normally only
    lists ``Index`` rows; explicit Base/Modifier/Current override the defaults.
    """
    if file_type != "UTC":
        return None
    base: dict[int, float] = {}
    modifier: dict[int, float] = {}
    current: dict[int, float] = {}
    properties = root.fields.get("PropertyList")
    entries = properties.value if properties is not None and isinstance(properties.value, list) else []
    for entry in entries:
        if not isinstance(entry, Struct3):
            continue
        index = _int(entry, "Index")
        if index is None:
            continue
        value = _number(entry, "Base")
        if value is not None:
            base[index] = value
        value = _number(entry, "Modifier")
        if value is not None:
            modifier[index] = value
        value = _number(entry, "Current")
        if value is not None:
            current[index] = value
    constitution = base.get(6, 0.0) + modifier.get(6, 0.0)
    derived = max(constitution - 10.0, 0.0) * 5.0
    health_base = base.get(7, 1.0)
    health_modifier = modifier.get(7, 0.0)
    max_health = health_base + health_modifier + derived
    health = current.get(7, max_health)
    return int(round(health)), int(round(max_health))


def read_area_template_bytes(
    data: bytes,
    source: str | Path | None = None,
    resource_name: str | None = None,
) -> AreaTemplate:
    """Parse one template payload already in memory."""

    source_path = None if source is None else Path(source)
    try:
        document = read_gff3_bytes(data, source_path)
    except GFF3Error as error:
        raise AreaTemplateError(f"cannot read area template: {error}") from error

    expected_type = None
    if resource_name is not None:
        expected_type = TEMPLATE_TYPES.get(Path(resource_name).suffix.lower())
    if expected_type is None and source_path is not None:
        expected_type = TEMPLATE_TYPES.get(source_path.suffix.lower())
    if expected_type is None:
        expected_type = document.file_type
    if expected_type not in TEMPLATE_TYPES.values():
        raise AreaTemplateError(f"unsupported area template type: {expected_type!r}")
    if document.file_type != expected_type:
        raise AreaTemplateError(
            f"template type mismatch: expected {expected_type!r}, got {document.file_type!r}"
        )

    root = document.root
    health_fields = _creature_template_health(root, document.file_type)
    return AreaTemplate(
        source=source_path,
        resource_name=resource_name,
        file_type=document.file_type,
        version=document.header.version,
        struct_count=document.struct_count,
        root=root,
        template_resref=_string(root, "TemplateResRef"),
        tag=_string(root, "Tag"),
        loc_name=_locstring(root, "LocName"),
        description=_locstring(root, "Description"),
        conversation=_string(root, "Conversation"),
        dialog_resref=_string(root, "DialogResRef"),
        event_script=_string(root, "EventScript"),
        sound_set=_string(root, "SoundSet"),
        rank=_int(root, "Rank"),
        group_id=_int(root, "GroupId"),
        team_id=_int(root, "TeamId"),
        health=health_fields[0] if health_fields is not None else None,
        max_health=health_fields[1] if health_fields is not None else None,
    )


def read_area_template(path: str | Path) -> AreaTemplate:
    """Read one loose template file."""

    file_path = Path(path)
    try:
        data = file_path.read_bytes()
    except OSError as error:
        raise AreaTemplateError(f"cannot read area template {file_path}: {error}") from error
    return read_area_template_bytes(data, file_path, file_path.name)


def _winner(resolution: Resolution) -> "ResourceCandidate":
    candidate = resolution.winner
    if candidate is None:
        raise AreaTemplateError(f"template resource {resolution.name!r} was not found")
    if candidate.version == PROTECTED_CONTAINER_VERSION:
        raise AreaTemplateError(
            f"template resource {resolution.name!r} is in protected V2.2 content; "
            "the payload remains opaque"
        )
    return candidate


def read_area_template_resolution(
    manager: ResourceManager, resolution: Resolution
) -> AreaTemplate:
    """Read the winning template from a resource-manager resolution."""

    candidate = _winner(resolution)
    try:
        stored = manager.read_resolution(resolution)
        data = inflate_entry_payload(
            stored,
            candidate.stored_bytes,
            candidate.unpacked_bytes,
            candidate.name,
        )
    except (ResourcePayloadError, OSError) as error:
        raise AreaTemplateError(str(error)) from error
    return read_area_template_bytes(
        data,
        manager.root / candidate.container,
        candidate.name,
    )


def read_area_template_resource(manager: ResourceManager, name: str) -> AreaTemplate:
    """Resolve and read one template resource by its name (including suffix)."""

    return read_area_template_resolution(manager, manager.resolve(name))


# Observed target suffixes: UTC `DialogResRef` and UTP `Conversation` point to
# `.dlg`; `EventScript` points to the compiled `.ncs`. The installation has no
# `.nss`-only match, so no fallback is attempted.
REFERENCE_TARGETS = (
    ("conversation", ".dlg"),
    ("dialog_resref", ".dlg"),
    ("event_script", ".ncs"),
)


def resolve_template_reference(
    manager: ResourceManager,
    field: str,
    resref: str | None,
    extension: str,
) -> TemplateReferenceResolution:
    """Look up one reference target without reading or executing its payload."""

    if not resref:
        return TemplateReferenceResolution(field, resref, extension, None, "missing_resref")
    resource_name = f"{resref}{extension}"
    resolution = manager.resolve(resource_name)
    candidate = resolution.winner
    if candidate is None:
        return TemplateReferenceResolution(
            field,
            resref,
            extension,
            resource_name,
            "not_found",
            ambiguous=resolution.ambiguous,
            tied=resolution.tied,
        )
    status = (
        "protected_v22"
        if candidate.version == PROTECTED_CONTAINER_VERSION
        else "resolved"
    )
    return TemplateReferenceResolution(
        field,
        resref,
        extension,
        candidate.name,
        status,
        candidate.container,
        resolution.ambiguous,
        resolution.tied,
    )


def resolve_template_references(
    manager: ResourceManager, template: AreaTemplate
) -> tuple[TemplateReferenceResolution, ...]:
    """Resolve every conversation/script reference present in one template."""

    resolved: list[TemplateReferenceResolution] = []
    for field, extension in REFERENCE_TARGETS:
        resref = getattr(template, field)
        if resref is None:
            continue
        resolved.append(resolve_template_reference(manager, field, resref, extension))
    return tuple(resolved)


def resolve_area_object_templates(
    area: AreaObjects, manager: ResourceManager
) -> AreaTemplateBindings:
    """Resolve direct creature/placeable/trigger template references.

    The resource manager's current heuristic winner is exposed with its
    ambiguity/tie flags; this does not assert the engine's definitive search
    order. Waypoints, sounds, and stages have no mapping in this template
    layer and are marked `unsupported_kind` rather than guessed.
    """

    cache: dict[str, tuple[str, str | None, bool, bool, int | None]] = {}
    bindings: list[AreaObjectTemplateBinding] = []
    templates: list[ResolvedAreaTemplate] = []
    for object_index, item in enumerate(area.objects):
        extension = OBJECT_TEMPLATE_EXTENSIONS.get(item.kind)
        if extension is None:
            bindings.append(
                AreaObjectTemplateBinding(
                    object_index, item.kind, item.template_resref, None, "unsupported_kind"
                )
            )
            continue
        if not item.template_resref:
            bindings.append(
                AreaObjectTemplateBinding(
                    object_index, item.kind, item.template_resref, None, "missing_resref"
                )
            )
            continue

        resource_name = f"{item.template_resref}{extension}"
        cached = cache.get(resource_name)
        if cached is None:
            resolution = manager.resolve(resource_name)
            candidate = resolution.winner
            container = None if candidate is None else candidate.container
            status = "not_found"
            template_index = None
            if candidate is not None:
                if candidate.version == PROTECTED_CONTAINER_VERSION:
                    status = "protected_v22"
                else:
                    try:
                        template = read_area_template_resolution(manager, resolution)
                    except (AreaTemplateError, OSError, ResourcePayloadError) as error:
                        status = "invalid"
                        logger.warning(
                            "cannot bind %s from %s: %s", resource_name, container, error
                        )
                    else:
                        status = "resolved"
                        template_index = len(templates)
                        templates.append(
                            ResolvedAreaTemplate(
                                resource_name=candidate.name,
                                container=candidate.container,
                                ambiguous=resolution.ambiguous,
                                tied=resolution.tied,
                                template=template,
                                references=resolve_template_references(manager, template),
                            )
                        )
            cached = (
                status,
                container,
                resolution.ambiguous,
                resolution.tied,
                template_index,
            )
            cache[resource_name] = cached

        status, container, ambiguous, tied, template_index = cached
        bindings.append(
            AreaObjectTemplateBinding(
                object_index=object_index,
                kind=item.kind,
                template_resref=item.template_resref,
                resource_name=resource_name,
                status=status,
                container=container,
                ambiguous=ambiguous,
                tied=tied,
                template_index=template_index,
            )
        )
    return AreaTemplateBindings(tuple(bindings), tuple(templates))


class _Hasher:
    """FNV-1a 64 encoder shared with the native GFF3 tree digest."""

    OFFSET = 14695981039346656037
    PRIME = 1099511628211
    MASK = 0xFFFFFFFFFFFFFFFF

    def __init__(self) -> None:
        self.value = self.OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value ^= byte
            self.value = (self.value * self.PRIME) & self.MASK

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def i64(self, value: int) -> None:
        self.add(struct.pack("<q", value))

    def f64(self, value: float) -> None:
        self.add(struct.pack("<d", value))

    def text(self, value: str) -> None:
        data = value.encode("latin-1")
        self.u32(len(data))
        self.add(data)


def _hash_struct(hasher: _Hasher, value: Struct3, active: set[int]) -> None:
    if value.index in active:
        hasher.add(b"r")
        hasher.u32(value.index)
        return
    active.add(value.index)
    hasher.add(b"t")
    hasher.u32(value.type_id)
    hasher.u32(value.index)
    hasher.u32(len(value.fields))
    for label, field in value.fields.items():
        hasher.text(label)
        hasher.u32(field.type)
        _hash_value(hasher, field.value, active)
    active.remove(value.index)


def _hash_value(hasher: _Hasher, value: object, active: set[int]) -> None:
    if isinstance(value, Struct3):
        _hash_struct(hasher, value, active)
    elif isinstance(value, list):
        hasher.add(b"L")
        hasher.u32(len(value))
        for item in value:
            _hash_struct(hasher, item, active)
    elif isinstance(value, dict):
        if "strings" in value:
            hasher.add(b"l")
            hasher.u32(int(value["total_size"]))
            hasher.u32(int(value["string_ref"]))
            strings = value["strings"]
            assert isinstance(strings, dict)
            hasher.u32(len(strings))
            for language in sorted(strings):
                hasher.u32(int(language))
                hasher.text(str(strings[language]))
        else:
            hasher.add(b"v")
            hasher.u32(int(value["offset"]))
    elif isinstance(value, float):
        hasher.add(b"d")
        hasher.f64(value)
    elif isinstance(value, int):
        hasher.add(b"i")
        hasher.i64(value)
    elif isinstance(value, str):
        hasher.add(b"s")
        hasher.text(value)
    else:
        raise TypeError(f"unsupported GFF3 value: {type(value)!r}")


def template_digest(template: AreaTemplate) -> int:
    """Digest the full decoded GFF3 tree, not just projected template fields."""

    hasher = _Hasher()
    hasher.text(template.file_type)
    hasher.text(template.version)
    hasher.u32(template.struct_count)
    _hash_struct(hasher, template.root, set())
    return hasher.value


def _locstring_summary(value: dict[str, object] | None) -> dict[str, int] | None:
    if value is None:
        return None
    strings = value.get("strings")
    return {
        "total_size": int(value["total_size"]),
        "string_ref": int(value["string_ref"]),
        "inline_string_count": len(strings) if isinstance(strings, dict) else 0,
    }


def summary(template: AreaTemplate) -> dict[str, object]:
    """Content-light summary used by tools and parity comparisons."""

    return {
        "resource_name": template.resource_name,
        "file_type": template.file_type,
        "version": template.version,
        "struct_count": template.struct_count,
        "template_resref": template.template_resref,
        "tag": template.tag,
        "loc_name": _locstring_summary(template.loc_name),
        "description": _locstring_summary(template.description),
        "conversation": template.conversation,
        "dialog_resref": template.dialog_resref,
        "event_script": template.event_script,
        "top_level_fields": list(template.root.fields),
        "digest": f"{template_digest(template):016x}",
    }


_SCAN_MANAGER: ResourceManager | None = None


def _empty_scan_totals() -> dict[str, int]:
    return {"resources": 0, "readable": 0, "protected_v22": 0, "errors": 0}


def _scan_names(
    manager: ResourceManager, names: list[str]
) -> tuple[list[str], dict[str, int]]:
    rows: list[str] = []
    totals = _empty_scan_totals()
    for name in names:
        totals["resources"] += 1
        resolution = manager.resolve(name)
        candidate = resolution.winner
        if candidate is None:
            totals["errors"] += 1
            logger.warning("template %s has no winning candidate", name)
            continue
        if candidate.version == PROTECTED_CONTAINER_VERSION:
            totals["protected_v22"] += 1
            continue
        try:
            template = read_area_template_resolution(manager, resolution)
        except (AreaTemplateError, OSError) as error:
            totals["errors"] += 1
            logger.warning("cannot read template %s from %s: %s", name, candidate.container, error)
            continue
        totals["readable"] += 1
        rows.append(
            "\t".join(
                (
                    candidate.container,
                    candidate.name,
                    template.file_type,
                    str(template.struct_count),
                    f"{template_digest(template):016x}",
                )
            )
        )
    return rows, totals


def _init_scan_worker(
    root_text: str,
    language: str | None,
    include_disabled: bool,
    active_addins: tuple[str, ...] | None,
) -> None:
    global _SCAN_MANAGER
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    _SCAN_MANAGER = ResourceManager(
        Path(root_text),
        language=language,
        include_disabled=include_disabled,
        active_addins=active_addins,
        use_cache=True,
    )


def _worker_scan_templates(names: list[str]) -> tuple[list[str], dict[str, int]]:
    assert _SCAN_MANAGER is not None
    return _scan_names(_SCAN_MANAGER, names)


def _scan(
    manager: ResourceManager, workers: int = 1
) -> tuple[list[str], dict[str, int]]:
    names = [
        name
        for extension in TEMPLATE_EXTENSIONS
        for name in manager.list_extension(extension)
    ]
    totals = _empty_scan_totals()
    rows: list[str] = []
    if workers <= 1 or len(names) <= 1:
        rows, totals = _scan_names(manager, names)
    else:
        chunks = [names[index:index + 32] for index in range(0, len(names), 32)]
        active_addins = (
            None
            if manager.active_addins is None
            else tuple(sorted(manager.active_addins))
        )
        with ProcessPoolExecutor(
            max_workers=max(1, min(workers, len(chunks))),
            initializer=_init_scan_worker,
            initargs=(
                str(manager.root),
                manager.language,
                manager.include_disabled,
                active_addins,
            ),
        ) as pool:
            for part_rows, part_totals in pool.map(_worker_scan_templates, chunks):
                rows.extend(part_rows)
                for key in totals:
                    totals[key] += part_totals[key]
    rows.sort()
    return rows, totals


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read DAO area-object templates")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--template", help="read one resolved template, e.g. abomination_a.utc")
    parser.add_argument("--language", help="optional language selection")
    parser.add_argument("--addin", action="append", default=None, help="active Addin directory")
    parser.add_argument("--include-disabled", action="store_true")
    parser.add_argument("--pretty", action="store_true")
    parser.add_argument("-v", "--verbose", action="store_true")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the template scan (1 = sequential)",
    )
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)

    root = args.root.expanduser().resolve()
    try:
        manager = ResourceManager(
            root,
            language=args.language,
            include_disabled=args.include_disabled,
            active_addins=args.addin,
        )
        if args.template:
            template = read_area_template_resource(manager, args.template)
            print(json.dumps(summary(template), indent=2 if args.pretty else None, ensure_ascii=False))
            return 0

        rows, totals = _scan(manager, workers=args.workers)
        for row in rows:
            print(row)
        print(
            "resources\t{resources}\nreadable\t{readable}\nprotected_v22\t{protected_v22}\n"
            "errors\t{errors}".format(**totals),
            file=sys.stderr,
        )
        return 0 if totals["errors"] == 0 else 1
    except (AreaTemplateError, OSError, ResourceManagerError, ResourcePayloadError) as error:
        print(f"dao-area-templates: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
