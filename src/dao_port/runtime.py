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

from .area_scene import AreaScene, load_area_scene, to_dict
from .resource_index import ResourceCandidate
from .resource_manager import ResourceManager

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
            "timings": {key: round(value, 3) for key, value in self.timings.items()},
        }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Load areas through the runtime shell")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--area", action="append", default=[], help="environment name or path")
    parser.add_argument("--language", help="language tag, e.g. en-us")
    parser.add_argument("--addin", action="append", default=[], help="active addin directory name")
    parser.add_argument("--no-navigation", action="store_true", help="skip the NAVI grid")
    parser.add_argument("--no-collision", action="store_true", help="skip .opf and .phy")
    parser.add_argument("--no-cache", action="store_true", help="rebuild the index instead of using the cache")
    parser.add_argument("--cache-dir", type=Path, help="directory for the index cache")
    parser.add_argument("--rooms", action="store_true", help="include the room list")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log loading details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(levelname)s %(name)s: %(message)s",
    )

    runtime = Runtime(RuntimeConfig(
        root=args.root,
        language=args.language,
        addins=tuple(args.addin),
        use_cache=not args.no_cache,
        cache_dir=args.cache_dir,
    ))
    payload: dict[str, object] = {"runtime": runtime.describe(), "areas": []}
    for target in args.area:
        scene = runtime.load_area(
            target,
            include_navigation=not args.no_navigation,
            include_collision=not args.no_collision,
        )
        payload["areas"].append(to_dict(scene, args.rooms))
    payload["runtime"] = runtime.describe()
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
