"""Map campaign areas to their on-disk environment and layout resources.

The campaign ``CIF`` names, for each area, an environment and a layout RIM.
This module resolves those references to files and reads only their bounded
entry tables. It never extracts, decrypts, executes or copies payloads.
"""

from __future__ import annotations

import argparse
import json
import re
from collections import Counter
from dataclasses import dataclass, replace
from pathlib import Path

from .module_config import (
    CampaignConfig,
    ModuleConfigError,
    locate_area_files,
    read_campaign,
    resolve_path_ci,
)
from .resource_inventory import ResourceTable, inspect_table

ROOM_PATTERN = re.compile(r"_(?P<x>\d+)_(?P<y>\d+)_(?P<z>\d+)$")


@dataclass(frozen=True)
class ContainerSummary:
    path: str
    version: str | None
    supported: bool
    entries: int
    suffixes: tuple[tuple[str, int], ...]
    note: str


@dataclass(frozen=True)
class EnvironmentFiles:
    main_rim: str | None
    main_gpu_rim: str | None
    room_rims: tuple[str, ...]
    room_gpu_rims: tuple[str, ...]
    orphan_gpu_rims: tuple[str, ...]
    auxiliary: tuple[str, ...]
    other: tuple[str, ...]


@dataclass(frozen=True)
class AreaResources:
    area: str
    environment: str | None
    layout: str | None
    environment_directory: str | None
    environment_rim: str | None
    layout_rim: str | None
    environment_files: EnvironmentFiles | None
    environment_table: ContainerSummary | None
    layout_table: ContainerSummary | None

    @property
    def missing(self) -> tuple[str, ...]:
        missing = []
        if self.environment and self.environment_rim is None:
            missing.append(f"environment:{self.environment}")
        if self.layout and self.layout_rim is None:
            missing.append(f"layout:{self.layout}")
        return tuple(missing)


def _suffix(name: str) -> str:
    lower = name.lower()
    if lower.endswith(".gpu.rim"):
        return "gpu.rim"
    if "." in name:
        return name.rsplit(".", 1)[-1].lower()
    return "(none)"


def summarize_table(table: ResourceTable, root: Path) -> ContainerSummary:
    counts = Counter(_suffix(entry.name) for entry in table.entries)
    try:
        relative = str((root / table.header.path).resolve().relative_to(root.resolve()))
    except ValueError:
        relative = table.header.path
    return ContainerSummary(
        path=relative,
        version=table.header.version,
        supported=table.supported,
        entries=table.entry_count or 0,
        suffixes=tuple(sorted(counts.items(), key=lambda item: (-item[1], item[0]))),
        note=table.note,
    )


def classify_environment(directory: Path, environment: str) -> EnvironmentFiles:
    main_name = f"{environment}.rim".lower()
    main_gpu_name = f"{environment}.gpu.rim".lower()
    main_rim = main_gpu_rim = None
    room_rims: list[str] = []
    room_gpu_rims: list[str] = []
    other: list[str] = []
    gpu_bases: dict[str, str] = {}
    plain_bases: set[str] = set()

    if directory.is_dir():
        for entry in sorted(directory.iterdir(), key=lambda item: item.name.lower()):
            if not entry.is_file():
                continue
            name = entry.name.lower()
            if name == main_name:
                main_rim = entry.name
            elif name == main_gpu_name:
                main_gpu_rim = entry.name
            elif name.endswith(".gpu.rim"):
                base = entry.name[: -len(".gpu.rim")]
                if ROOM_PATTERN.search(base):
                    room_gpu_rims.append(entry.name)
                    gpu_bases[base.lower()] = entry.name
                else:
                    other.append(entry.name)
            elif name.endswith(".rim"):
                base = entry.name[: -len(".rim")]
                if ROOM_PATTERN.search(base):
                    room_rims.append(entry.name)
                    plain_bases.add(base.lower())
                else:
                    other.append(entry.name)
            else:
                other.append(entry.name)

    orphan_gpu = tuple(gpu_bases[base] for base in sorted(gpu_bases) if base not in plain_bases)
    return EnvironmentFiles(
        main_rim=main_rim,
        main_gpu_rim=main_gpu_rim,
        room_rims=tuple(room_rims),
        room_gpu_rims=tuple(room_gpu_rims),
        orphan_gpu_rims=orphan_gpu,
        auxiliary=(),
        other=tuple(other),
    )


def _relative(path: Path | None, root: Path) -> str | None:
    if path is None:
        return None
    try:
        return str(path.resolve().relative_to(root.resolve()))
    except ValueError:
        return str(path)


def collect_area(
    root: str | Path,
    config: CampaignConfig,
    area: str,
    inspect: bool = True,
) -> AreaResources:
    """Resolve and (optionally) summarize one area's container tables."""

    root_path = Path(root)
    resolved = locate_area_files(root_path, config, area)
    environment_directory = None
    files = None
    auxiliary: list[str] = []
    if resolved.environment:
        environment_directory = resolve_path_ci(
            root_path,
            ["packages", "core", "env", resolved.environment],
        )
        if environment_directory is not None:
            files = classify_environment(environment_directory, resolved.environment)
        for extension in (".arl", ".opf"):
            candidate = resolve_path_ci(
                root_path,
                ["packages", "core", "env", f"{resolved.environment}{extension}"],
            )
            if candidate is not None:
                auxiliary.append(_relative(candidate, root_path) or "")
        if files is not None:
            files = replace(files, auxiliary=tuple(auxiliary))

    environment_rim = resolved.environment_rim
    layout_rim = resolved.layout_rim_path
    environment_table = None
    layout_table = None
    if inspect:
        if environment_rim is not None and environment_rim.is_file():
            environment_table = summarize_table(inspect_table(environment_rim, root_path), root_path)
        if layout_rim is not None and layout_rim.is_file():
            layout_table = summarize_table(inspect_table(layout_rim, root_path), root_path)

    return AreaResources(
        area=area,
        environment=resolved.environment,
        layout=resolved.layout_rim,
        environment_directory=_relative(environment_directory, root_path),
        environment_rim=_relative(environment_rim, root_path),
        layout_rim=_relative(layout_rim, root_path),
        environment_files=files,
        environment_table=environment_table,
        layout_table=layout_table,
    )


@dataclass(frozen=True)
class CampaignResourceSummary:
    areas: int
    environments: int
    layouts: int
    unique_resources: int
    environment_entries: int
    layout_entries: int
    environment_suffixes: tuple[tuple[str, int], ...]
    layout_suffixes: tuple[tuple[str, int], ...]
    missing_environment: tuple[str, ...]
    missing_layout: tuple[str, ...]
    environment_directories: int
    room_variants: int
    gpu_variants: int
    orphan_gpu_variants: int


def summarize_campaign(root: str | Path, config: CampaignConfig) -> CampaignResourceSummary:
    """Summarize all area tables, caching tables shared by several areas."""

    root_path = Path(root)
    environment_cache: dict[str, ContainerSummary] = {}
    layout_cache: dict[str, ContainerSummary] = {}
    resources: set[str] = set()
    env_suffixes: Counter[str] = Counter()
    layout_suffixes: Counter[str] = Counter()
    env_entries = layout_entries = 0
    missing_environment: set[str] = set()
    missing_layout: set[str] = set()
    environments: set[str] = set()
    layouts: set[str] = set()
    env_dirs_seen: set[str] = set()
    environment_directories = room_variants = gpu_variants = orphan_gpu = 0

    for node in config.area_nodes():
        resolved = locate_area_files(root_path, config, node.area)
        if node.environment:
            environments.add(node.environment)
            if resolved.environment_rim is None or not resolved.environment_rim.is_file():
                missing_environment.add(node.environment)
            else:
                key = node.environment.lower()
                if key not in environment_cache:
                    table = inspect_table(resolved.environment_rim, root_path)
                    summary = summarize_table(table, root_path)
                    environment_cache[key] = summary
                    env_entries += summary.entries
                    for suffix, count in summary.suffixes:
                        env_suffixes[suffix] += count
                    resources.update(entry.name.lower() for entry in table.entries)
                if node.environment not in env_dirs_seen:
                    env_dirs_seen.add(node.environment)
                    directory = resolve_path_ci(
                        root_path,
                        ["packages", "core", "env", node.environment],
                    )
                    if directory is not None:
                        files = classify_environment(directory, node.environment)
                        environment_directories += 1
                        room_variants += len(files.room_rims)
                        gpu_variants += len(files.room_gpu_rims) + (1 if files.main_gpu_rim else 0)
                        orphan_gpu += len(files.orphan_gpu_rims)
        if node.rim:
            layouts.add(node.rim)
            if resolved.layout_rim_path is None or not resolved.layout_rim_path.is_file():
                missing_layout.add(node.rim)
            else:
                key = node.rim.lower()
                if key not in layout_cache:
                    table = inspect_table(resolved.layout_rim_path, root_path)
                    summary = summarize_table(table, root_path)
                    layout_cache[key] = summary
                    layout_entries += summary.entries
                    for suffix, count in summary.suffixes:
                        layout_suffixes[suffix] += count
                    resources.update(entry.name.lower() for entry in table.entries)

    return CampaignResourceSummary(
        areas=len(config.area_nodes()),
        environments=len(environments),
        layouts=len(layouts),
        unique_resources=len(resources),
        environment_entries=env_entries,
        layout_entries=layout_entries,
        environment_suffixes=tuple(sorted(env_suffixes.items(), key=lambda item: (-item[1], item[0]))),
        layout_suffixes=tuple(sorted(layout_suffixes.items(), key=lambda item: (-item[1], item[0]))),
        missing_environment=tuple(sorted(missing_environment)),
        missing_layout=tuple(sorted(missing_layout)),
        environment_directories=environment_directories,
        room_variants=room_variants,
        gpu_variants=gpu_variants,
        orphan_gpu_variants=orphan_gpu,
    )


def area_to_dict(resources: AreaResources) -> dict[str, object]:
    files = resources.environment_files
    return {
        "area": resources.area,
        "environment": resources.environment,
        "layout": resources.layout,
        "environment_directory": resources.environment_directory,
        "environment_rim": resources.environment_rim,
        "layout_rim": resources.layout_rim,
        "missing": list(resources.missing),
        "environment_files": None
        if files is None
        else {
            "main_rim": files.main_rim,
            "main_gpu_rim": files.main_gpu_rim,
            "room_rims": list(files.room_rims),
            "room_gpu_rims": list(files.room_gpu_rims),
            "orphan_gpu_rims": list(files.orphan_gpu_rims),
            "auxiliary": list(files.auxiliary),
            "other": list(files.other),
        },
        "environment_table": None
        if resources.environment_table is None
        else {
            "path": resources.environment_table.path,
            "version": resources.environment_table.version,
            "entries": resources.environment_table.entries,
            "suffixes": dict(resources.environment_table.suffixes),
        },
        "layout_table": None
        if resources.layout_table is None
        else {
            "path": resources.layout_table.path,
            "version": resources.layout_table.version,
            "entries": resources.layout_table.entries,
            "suffixes": dict(resources.layout_table.suffixes),
        },
    }


def summary_to_dict(result: CampaignResourceSummary) -> dict[str, object]:
    return {
        "areas": result.areas,
        "environments": result.environments,
        "layouts": result.layouts,
        "unique_resources": result.unique_resources,
        "environment_entries": result.environment_entries,
        "layout_entries": result.layout_entries,
        "environment_suffixes": dict(result.environment_suffixes),
        "layout_suffixes": dict(result.layout_suffixes),
        "missing_environment": list(result.missing_environment),
        "missing_layout": list(result.missing_layout),
        "environment_directories": result.environment_directories,
        "room_variants": result.room_variants,
        "gpu_variants": result.gpu_variants,
        "orphan_gpu_variants": result.orphan_gpu_variants,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Map campaign areas to environment and layout resources")
    parser.add_argument("cif", type=Path)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--area", help="inspect one area instead of the campaign summary")
    parser.add_argument("--list-areas", action="store_true")
    parser.add_argument("--pretty", action="store_true")
    args = parser.parse_args(argv)

    config = read_campaign(args.cif)
    if args.list_areas:
        payload: object = [node.area for node in config.area_nodes()]
    elif args.area:
        try:
            payload = area_to_dict(collect_area(args.root, config, args.area))
        except ModuleConfigError as error:
            parser.error(str(error))
    else:
        payload = summary_to_dict(summarize_campaign(args.root, config))
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
