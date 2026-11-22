"""Read the ``CIF`` module configuration used by Dragon Age campaigns.

The original campaign stores its metadata, script variables and area/RIM tree
in ``modules/single player/singleplayer.cif``, a GFF V4.0 file of type
``CIF V0.1``. This module maps the numeric field labels to a small, explicit
model. It only reads files: the game installation is never modified and no
bundled payload is extracted.

Field identifiers and semantics were verified against the public xoreos
reader (``campaign.cpp`` and ``gff4fields.h``) and against the local shipped
file, which stays outside this repository.
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable

from .gff4 import GFF4File, Struct, read_gff4

# CIF / RIM tree / script variable labels (hexadecimal in the local dump).
RIM_TREE_ROOT = 3290
RIM_TREE_RIM_LIST = 3291
RIM_TREE_CHILD_LIST = 3292
RIM_TREE_NODE_TAG = 3293
RIM_TREE_NODE_RESREF = 3294

SCRIPT_VAR_TABLE = 17000
SCRIPT_VAR_NAME = 17001
SCRIPT_VAR_TYPE = 17002
SCRIPT_VAR_VALUE = 17003

ENTRY_AREA_LIST = 17100
ENTRY_AREA = 17101
ENTRY_POSITION = 17102
ENTRY_ORIENTATION = 17103
ENTRY_SCRIPT = 17104
ENTRY_CLIENT_SCRIPT = 17105

DISPLAY_NAME_LABELS = {
    "en-us": 17106,
    "fr-fr": 17107,
    "de-de": 17108,
    "pl-pl": 17109,
    "ru-ru": 17110,
    "it-it": 17111,
    "es-es": 17112,
    "hu-hu": 17113,
    "cs-cz": 17114,
}

DESCRIPTION_LABELS = {
    "en-us": 17115,
    "fr-fr": 17116,
    "de-de": 17117,
    "pl-pl": 17118,
    "ru-ru": 17119,
    "it-it": 17120,
    "es-es": 17121,
    "hu-hu": 17122,
    "cs-cz": 17123,
}

PACKAGES_LIST = 17124

# Script variable types used by ``Object::readVarTable``.
VAR_TYPE_INT = 1
VAR_TYPE_FLOAT = 2
VAR_TYPE_STRING = 3
VAR_TYPE_VOID = 4
VAR_TYPE_RESOURCE = 12


class ModuleConfigError(ValueError):
    """Raised when a CIF does not have the documented campaign shape."""


@dataclass(frozen=True)
class CampaignVariable:
    name: str
    type: int
    value: object

    @property
    def kind(self) -> str:
        return {
            VAR_TYPE_INT: "int",
            VAR_TYPE_FLOAT: "float",
            VAR_TYPE_STRING: "string",
            VAR_TYPE_VOID: "void",
            VAR_TYPE_RESOURCE: "resource",
        }.get(self.type, f"unknown_{self.type}")


@dataclass(frozen=True)
class RimNode:
    """One node of the campaign's area tree.

    ``environment`` names a directory under ``packages/core/env`` and ``rim``
    names a layout RIM under ``modules/<module>/data``. Leaf nodes with an
    ``area`` are playable areas; intermediate nodes only group children.
    """

    tag: str
    area: str
    environment: str | None
    rim: str | None
    children: tuple["RimNode", ...]

    @property
    def is_area(self) -> bool:
        return bool(self.area)

    def walk(self) -> Iterable["RimNode"]:
        yield self
        for child in self.children:
            yield from child.walk()


@dataclass(frozen=True)
class CampaignConfig:
    path: Path
    entry_area: str
    entry_area_list: str
    entry_script: str
    entry_client_script: str
    entry_position: tuple[float, float, float] | None
    entry_orientation: tuple[float, float, float] | None
    display_names: dict[str, str]
    descriptions: dict[str, str]
    packages: tuple[str, ...]
    variables: tuple[CampaignVariable, ...]
    rim_root: RimNode | None
    document: GFF4File

    @property
    def module_directory(self) -> Path:
        return self.path.parent

    def area_nodes(self) -> tuple[RimNode, ...]:
        if self.rim_root is None:
            return ()
        return tuple(node for node in self.rim_root.walk() if node.is_area)

    def area_map(self) -> dict[str, RimNode]:
        return {node.area: node for node in self.area_nodes()}

    def variable_map(self) -> dict[str, CampaignVariable]:
        return {variable.name: variable for variable in self.variables}


def _text(value: object) -> str:
    """Return a CIF string without the trailing NUL counted by the format."""

    if not isinstance(value, str):
        return ""
    return value.rstrip("\x00")


def _field_value(struct: Struct, label: int, default: object = None) -> object:
    field = struct.get(label)
    if field is None or field.value is None:
        return default
    return field.value


def _vec3(struct: Struct, label: int) -> tuple[float, float, float] | None:
    value = _field_value(struct, label)
    if not isinstance(value, list) or len(value) < 3:
        return None
    return (float(value[0]), float(value[1]), float(value[2]))


def _string_list(struct: Struct, label: int) -> tuple[str, ...]:
    value = _field_value(struct, label, [])
    if not isinstance(value, list):
        return ()
    return tuple(_text(item) for item in value if isinstance(item, str) and _text(item))


def _read_rim_node(struct: Struct) -> RimNode:
    rims = _string_list(struct, RIM_TREE_RIM_LIST)
    children_value = _field_value(struct, RIM_TREE_CHILD_LIST, [])
    children: list[RimNode] = []
    if isinstance(children_value, list):
        children = [_read_rim_node(child) for child in children_value if isinstance(child, Struct)]
    return RimNode(
        tag=_text(_field_value(struct, RIM_TREE_NODE_TAG, "")),
        area=_text(_field_value(struct, RIM_TREE_NODE_RESREF, "")),
        environment=rims[0] if len(rims) > 0 else None,
        rim=rims[1] if len(rims) > 1 else None,
        children=tuple(children),
    )


def _read_variable(struct: Struct) -> CampaignVariable | None:
    name = _text(_field_value(struct, SCRIPT_VAR_NAME, ""))
    if not name:
        return None
    var_type = int(_field_value(struct, SCRIPT_VAR_TYPE, 0) or 0)
    generic = _field_value(struct, SCRIPT_VAR_VALUE)
    value: object = None
    if isinstance(generic, Struct) and generic.fields:
        value = generic.fields[0].value
        if isinstance(value, str):
            value = _text(value)
    if var_type == VAR_TYPE_VOID:
        value = None
    return CampaignVariable(name=name, type=var_type, value=value)


def _localized(struct: Struct, labels: dict[str, int]) -> dict[str, str]:
    return {language: _text(_field_value(struct, label, "")) for language, label in labels.items()}


def read_campaign(path: str | Path) -> CampaignConfig:
    """Read one ``CIF`` campaign configuration without modifying it."""

    file_path = Path(path)
    document = read_gff4(file_path)
    top = document.top_level
    if document.header.file_type != "CIF ":
        raise ModuleConfigError(f"not a CIF file: {document.header.file_type!r}")
    if document.header.type_version != "V0.1":
        raise ModuleConfigError(f"unsupported CIF version: {document.header.type_version!r}")

    rim_field = top.get(RIM_TREE_ROOT)
    rim_root = _read_rim_node(rim_field.value) if rim_field and isinstance(rim_field.value, Struct) else None

    variables_field = top.get(SCRIPT_VAR_TABLE)
    variables: list[CampaignVariable] = []
    if variables_field and isinstance(variables_field.value, list):
        for item in variables_field.value:
            if isinstance(item, Struct):
                variable = _read_variable(item)
                if variable is not None:
                    variables.append(variable)

    return CampaignConfig(
        path=file_path,
        entry_area=_text(_field_value(top, ENTRY_AREA, "")),
        entry_area_list=_text(_field_value(top, ENTRY_AREA_LIST, "")),
        entry_script=_text(_field_value(top, ENTRY_SCRIPT, "")),
        entry_client_script=_text(_field_value(top, ENTRY_CLIENT_SCRIPT, "")),
        entry_position=_vec3(top, ENTRY_POSITION),
        entry_orientation=_vec3(top, ENTRY_ORIENTATION),
        display_names=_localized(top, DISPLAY_NAME_LABELS),
        descriptions=_localized(top, DESCRIPTION_LABELS),
        packages=_string_list(top, PACKAGES_LIST),
        variables=tuple(variables),
        rim_root=rim_root,
        document=document,
    )


@dataclass(frozen=True)
class AreaPath:
    area: str
    environment: str | None
    layout_rim: str | None
    environment_rim: Path | None
    layout_rim_path: Path | None


def resolve_path_ci(base: str | Path, parts: Iterable[str]) -> Path | None:
    """Resolve path components, matching each component case-insensitively.

    The shipped content was authored for Windows and at least one CIF resref
    uses different capitalization from the file name on disk. The returned
    path keeps the real casing so the port can open it on Linux.
    """

    current = Path(base)
    for part in parts:
        candidate = current / part
        if candidate.exists():
            current = candidate
            continue
        if not current.is_dir():
            return None
        match = None
        folded = part.casefold()
        for child in current.iterdir():
            if child.name.casefold() == folded:
                match = child
                break
        if match is None:
            return None
        current = match
    return current


def locate_area_files(root: str | Path, config: CampaignConfig, area: str) -> AreaPath:
    """Resolve the on-disk RIM files for one area, without reading them."""

    root_path = Path(root)
    node = config.area_map().get(area)
    if node is None:
        raise ModuleConfigError(f"area not present in the campaign: {area!r}")
    environment_rim = None
    if node.environment:
        resolved = resolve_path_ci(
            root_path,
            ["packages", "core", "env", node.environment, f"{node.environment}.rim"],
        )
        environment_rim = resolved or (
            root_path / "packages" / "core" / "env" / node.environment / f"{node.environment}.rim"
        )
    layout_rim_path = None
    if node.rim:
        resolved = resolve_path_ci(config.module_directory, ["data", f"{node.rim}.rim"])
        layout_rim_path = resolved or (config.module_directory / "data" / f"{node.rim}.rim")
    return AreaPath(
        area=node.area,
        environment=node.environment,
        layout_rim=node.rim,
        environment_rim=environment_rim,
        layout_rim_path=layout_rim_path,
    )


def validate_areas(root: str | Path, config: CampaignConfig) -> dict[str, object]:
    """Check every area RIM reference against the installation, read-only."""

    root_path = Path(root)
    missing_environment: list[str] = []
    missing_layout: list[str] = []
    case_matches: list[dict[str, str]] = []
    checked = 0
    for node in config.area_nodes():
        checked += 1
        if node.environment:
            expected = f"{node.environment}.rim"
            resolved = resolve_path_ci(
                root_path,
                ["packages", "core", "env", node.environment, expected],
            )
            if resolved is None:
                missing_environment.append(node.environment)
            elif resolved.name != expected or resolved.parent.name != node.environment:
                case_matches.append(
                    {
                        "kind": "environment",
                        "reference": node.environment,
                        "path": str(resolved),
                    }
                )
        if node.rim:
            expected = f"{node.rim}.rim"
            resolved = resolve_path_ci(config.module_directory, ["data", expected])
            if resolved is None:
                missing_layout.append(node.rim)
            elif resolved.name != expected:
                case_matches.append(
                    {
                        "kind": "layout",
                        "reference": node.rim,
                        "path": str(resolved),
                    }
                )
    return {
        "areas": checked,
        "missing_environment": sorted(set(missing_environment)),
        "missing_layout": sorted(set(missing_layout)),
        "case_matches": case_matches,
    }


def to_dict(config: CampaignConfig) -> dict[str, object]:
    def node_to_dict(node: RimNode) -> dict[str, object]:
        return {
            "tag": node.tag,
            "area": node.area,
            "environment": node.environment,
            "rim": node.rim,
            "children": [node_to_dict(child) for child in node.children],
        }

    return {
        "path": str(config.path),
        "module_directory": str(config.module_directory),
        "entry_area": config.entry_area,
        "entry_area_list": config.entry_area_list,
        "entry_script": config.entry_script,
        "entry_client_script": config.entry_client_script,
        "entry_position": list(config.entry_position) if config.entry_position else None,
        "entry_orientation": list(config.entry_orientation) if config.entry_orientation else None,
        "display_names": config.display_names,
        "descriptions": config.descriptions,
        "packages": list(config.packages),
        "variables": [
            {"name": variable.name, "type": variable.kind, "value": variable.value}
            for variable in config.variables
        ],
        "rim_root": node_to_dict(config.rim_root) if config.rim_root else None,
    }


def summary(config: CampaignConfig) -> dict[str, object]:
    areas = config.area_nodes()
    environments = {node.environment for node in areas if node.environment}
    layout_rims = {node.rim for node in areas if node.rim}
    return {
        "entry_area": config.entry_area,
        "entry_script": config.entry_script,
        "display_name_en_us": config.display_names.get("en-us", ""),
        "variables": len(config.variables),
        "rim_nodes": sum(1 for _ in config.rim_root.walk()) if config.rim_root else 0,
        "areas": len(areas),
        "environments": len(environments),
        "layout_rims": len(layout_rims),
        "packages": list(config.packages),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a Dragon Age CIF campaign configuration")
    parser.add_argument("path", type=Path)
    parser.add_argument("--summary", action="store_true", help="print aggregate counts")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("--root", type=Path, help="installation root for --validate")
    parser.add_argument("--validate", action="store_true", help="check area RIM files exist")
    args = parser.parse_args(argv)

    config = read_campaign(args.path)
    if args.validate:
        if args.root is None:
            parser.error("--validate requires --root")
        payload: object = validate_areas(args.root, config)
    elif args.summary:
        payload = summary(config)
    else:
        payload = to_dict(config)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
