"""Minimal runtime shell that ties the readers together.

The runtime is deliberately thin: it owns the installation root, the resource
manager and the area loader, and it logs how long each stage takes so a failure
or a slow load can be traced. It does not create a window, a renderer or a
game loop yet; those come after the loaders are fast and stable.

Nothing here writes to the installation. The resource index is built in memory
and reused for every area loaded by the same runtime instance.
"""

from __future__ import annotations

import argparse
import json
import logging
from dataclasses import dataclass, field
from pathlib import Path
from time import perf_counter

from .area_objects import AreaObjects, read_area_objects_from_rim
from .area_objects import to_dict as objects_to_dict
from .area_scene import AreaScene, load_area_scene, to_dict
from .area_templates import AreaTemplateBindings, resolve_area_object_templates
from .module_config import (
    AreaPath,
    CampaignConfig,
    ModuleConfigError,
    locate_area_files,
    read_campaign,
)
from .resource_index import ResourceCandidate
from .resource_manager import ResourceManager
from .talk_table_set import TalkTableSet, TalkTableSetError, load_runtime_talk_tables

logger = logging.getLogger(__name__)


class RuntimeSetupError(ValueError):
    """Raised when the runtime cannot be configured for an installation."""


@dataclass(frozen=True)
class RuntimeConfig:
    root: Path
    language: str | None = None
    addins: tuple[str, ...] = ()
    include_disabled: bool = False
    max_triangles: int = 4_000_000
    use_cache: bool = True
    cache_dir: Path | None = None


@dataclass
class Runtime:
    """Own the installation root, the resource manager and the area loader."""

    config: RuntimeConfig
    _index: dict[str, list[ResourceCandidate]] | None = None
    _resources: ResourceManager | None = None
    campaign: CampaignConfig | None = None
    timings: dict[str, float] = field(default_factory=dict)

    def __post_init__(self) -> None:
        root = self.config.root.expanduser()
        if not root.is_dir():
            raise RuntimeSetupError(f"installation root not found: {root}")
        self.config = RuntimeConfig(
            root=root.resolve(),
            language=self.config.language,
            addins=self.config.addins,
            include_disabled=self.config.include_disabled,
            max_triangles=self.config.max_triangles,
            use_cache=self.config.use_cache,
            cache_dir=self.config.cache_dir,
        )
        logger.debug(
            "runtime root %s, language %s, addins %s",
            self.config.root,
            self.config.language,
            self.config.addins or "all",
        )

    @property
    def resources(self) -> ResourceManager:
        """Return the resource manager, building the index on first use."""

        if self._resources is None:
            started = perf_counter()
            logger.debug("building resource index for %s", self.config.root)
            self._resources = ResourceManager(
                self.config.root,
                index=self._index,
                language=self.config.language,
                include_disabled=self.config.include_disabled,
                active_addins=self.config.addins or None,
                use_cache=self.config.use_cache,
                cache_dir=self.config.cache_dir,
            )
            self._index = self._resources.index
            self.timings["index"] = perf_counter() - started
            logger.info(
                "resource index ready: %d names in %.2f s",
                len(self._index),
                self.timings["index"],
            )
        return self._resources

    @property
    def campaign_path(self) -> Path:
        return self.config.root / "modules" / "single player" / "singleplayer.cif"

    def load_campaign(self, cif: str | Path | None = None) -> CampaignConfig:
        """Read the campaign module config, defaulting to ``singleplayer.cif``."""

        path = Path(cif) if cif is not None else self.campaign_path
        if not path.is_absolute():
            path = self.config.root / path
        if not path.is_file():
            raise RuntimeSetupError(f"campaign config not found: {path}")
        started = perf_counter()
        try:
            config = read_campaign(path)
        except (ModuleConfigError, OSError) as error:
            raise RuntimeSetupError(str(error)) from error
        self.campaign = config
        self.timings["campaign"] = perf_counter() - started
        logger.info(
            "campaign %s ready in %.2f s: %d areas, entry area %r",
            path.name,
            self.timings["campaign"],
            len(config.area_nodes()),
            config.entry_area,
        )
        return config

    def area_path(self, area: str) -> AreaPath:
        """Resolve one campaign area to its environment and layout files."""

        config = self.campaign
        if config is None:
            raise RuntimeSetupError("load a campaign before resolving area names")
        try:
            return locate_area_files(self.config.root, config, area)
        except ModuleConfigError as error:
            raise RuntimeSetupError(str(error)) from error

    def area_environment(self, area: str) -> Path:
        """Return the environment directory of one campaign area."""

        located = self.area_path(area)
        if located.environment is None or located.environment_rim is None:
            raise RuntimeSetupError(f"area {area!r} has no environment")
        if not located.environment_rim.is_file():
            raise RuntimeSetupError(f"area {area!r} environment not found: {located.environment_rim}")
        return located.environment_rim.parent

    def load_area_objects(self, area: str) -> AreaObjects:
        """Read the placed objects of one area from its layout RIM."""

        located = self.area_path(area)
        if located.layout_rim_path is None or not located.layout_rim_path.is_file():
            raise RuntimeSetupError(f"area {area!r} has no layout RIM")
        started = perf_counter()
        logger.info("reading area objects %r from %s", area, located.layout_rim_path.name)
        objects = read_area_objects_from_rim(located.layout_rim_path, f"{area}.are")
        self.timings["objects"] = perf_counter() - started
        logger.info(
            "area %r objects ready in %.2f s: %d objects (%s)",
            area,
            self.timings["objects"],
            len(objects.objects),
            ", ".join(f"{kind}={count}" for kind, count in objects.counts.items()),
        )
        return objects

    def load_area_object_templates(self, area: AreaObjects) -> AreaTemplateBindings:
        """Resolve direct templates for placed creatures, placeables, and triggers."""

        started = perf_counter()
        bindings = resolve_area_object_templates(area, self.resources)
        self.timings["templates"] = perf_counter() - started
        logger.info(
            "area object templates ready in %.2f s: %d bindings, %d unique templates",
            self.timings["templates"],
            len(bindings.bindings),
            len(bindings.templates),
        )
        return bindings

    def load_talk_tables(self, offers: tuple[str, ...] = ()) -> TalkTableSet:
        """Load exact-language tables for the campaign, packages, and Addins."""

        if self.campaign is None:
            raise RuntimeSetupError("load a campaign before selecting talk tables")
        if self.config.language is None:
            raise RuntimeSetupError("select a language before resolving talk strings")
        started = perf_counter()
        try:
            tables = load_runtime_talk_tables(
                self.config.root,
                self.campaign,
                self.config.language,
                active_addins=self.config.addins or None,
                include_disabled=self.config.include_disabled,
                active_offers=offers,
            )
        except TalkTableSetError as error:
            raise RuntimeSetupError(str(error)) from error
        self.timings["talk_tables"] = perf_counter() - started
        logger.info(
            "talk tables ready in %.2f s: %d base, %d _f, language %s",
            self.timings["talk_tables"],
            len(tables.base_tables),
            len(tables.f_variant_tables),
            tables.language,
        )
        return tables

    def load_area_by_name(
        self,
        area: str,
        include_navigation: bool = True,
        include_collision: bool = True,
    ) -> AreaScene:
        """Load an area by campaign area name, not by environment name."""

        directory = self.area_environment(area)
        logger.info("area %r maps to environment %s", area, directory.name)
        return self.load_area(
            directory,
            include_navigation=include_navigation,
            include_collision=include_collision,
        )

    def load_area(
        self,
        target: str | Path,
        include_navigation: bool = True,
        include_collision: bool = True,
    ) -> AreaScene:
        """Load one area, reusing the resource index when collision is needed."""

        index = None
        if include_collision:
            index = self.resources.index
        started = perf_counter()
        logger.info("loading area %s", target)
        scene = load_area_scene(
            target,
            root=self.config.root,
            include_navigation=include_navigation,
            include_collision=include_collision,
            index=index,
            max_triangles=self.config.max_triangles,
        )
        self.timings["area"] = perf_counter() - started
        logger.info(
            "area %s ready in %.2f s: %d rooms, %d instances, %s navigation, %s collision",
            scene.environment,
            self.timings["area"],
            scene.room_count,
            scene.model_instances,
            "no" if scene.navigation is None else f"{scene.navigation_cells} cells",
            "no" if scene.collision is None else f"{scene.collision.triangle_count} triangles",
        )
        return scene

    def describe(self) -> dict[str, object]:
        return {
            "root": str(self.config.root),
            "language": self.config.language,
            "addins": list(self.config.addins),
            "include_disabled": self.config.include_disabled,
            "max_triangles": self.config.max_triangles,
            "use_cache": self.config.use_cache,
            "index_names": None if self._index is None else len(self._index),
            "campaign": None
            if self.campaign is None
            else {
                "path": str(self.campaign.path),
                "areas": len(self.campaign.area_nodes()),
                "entry_area": self.campaign.entry_area,
            },
            "timings": {key: round(value, 3) for key, value in self.timings.items()},
        }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Load areas through the runtime shell")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--area", action="append", default=[], help="environment name or path")
    parser.add_argument(
        "--campaign",
        action="store_true",
        help="treat --area values as campaign area names (loads singleplayer.cif)",
    )
    parser.add_argument("--cif", type=Path, help="campaign module config, default singleplayer.cif")
    parser.add_argument("--language", help="language tag, e.g. en-us")
    parser.add_argument("--addin", action="append", default=[], help="active addin directory name")
    parser.add_argument("--no-navigation", action="store_true", help="skip the NAVI grid")
    parser.add_argument("--no-collision", action="store_true", help="skip .opf and .phy")
    parser.add_argument("--no-cache", action="store_true", help="rebuild the index instead of using the cache")
    parser.add_argument("--cache-dir", type=Path, help="directory for the index cache")
    parser.add_argument("--rooms", action="store_true", help="include the room list")
    parser.add_argument(
        "--objects",
        action="store_true",
        help="include area objects read from the layout RIM (requires --campaign)",
    )
    parser.add_argument(
        "--templates",
        action="store_true",
        help="resolve object templates (also includes --objects; requires --campaign)",
    )
    parser.add_argument(
        "--template-references",
        action="store_true",
        help="resolve template Conversation/DialogResRef/EventScript targets",
    )
    parser.add_argument(
        "--resolve-locstrings",
        action="store_true",
        help="attach exact-language TLK candidates to template LocName/Description",
    )
    parser.add_argument(
        "--offer",
        action="append",
        default=[],
        help="explicit Offer directory whose talk tables should be included",
    )
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log loading details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(levelname)s %(name)s: %(message)s",
    )

    if (args.objects or args.templates) and not (args.campaign or args.cif):
        parser.error("--objects/--templates requires --campaign or --cif")
    if args.template_references and not args.templates:
        parser.error("--template-references requires --templates")
    if args.resolve_locstrings and not args.templates:
        parser.error("--resolve-locstrings requires --templates")
    if args.resolve_locstrings and not args.language:
        parser.error("--resolve-locstrings requires --language")
    if args.offer and not args.resolve_locstrings:
        parser.error("--offer requires --resolve-locstrings")

    runtime = Runtime(RuntimeConfig(
        root=args.root,
        language=args.language,
        addins=tuple(args.addin),
        use_cache=not args.no_cache,
        cache_dir=args.cache_dir,
    ))
    if args.campaign or args.cif:
        runtime.load_campaign(args.cif)
    talk_tables = runtime.load_talk_tables(tuple(args.offer)) if args.resolve_locstrings else None

    payload: dict[str, object] = {"runtime": runtime.describe(), "areas": []}
    for target in args.area:
        loader = runtime.load_area_by_name if runtime.campaign is not None else runtime.load_area
        scene = loader(
            target,
            include_navigation=not args.no_navigation,
            include_collision=not args.no_collision,
        )
        entry = to_dict(scene, args.rooms)
        if args.objects or args.templates:
            objects = runtime.load_area_objects(target)
            entry["objects"] = objects_to_dict(objects)
            if args.templates:
                entry["object_templates"] = runtime.load_area_object_templates(objects).to_dict(
                    talk_tables,
                    references=args.template_references,
                )
        payload["areas"].append(entry)
    payload["runtime"] = runtime.describe()
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
