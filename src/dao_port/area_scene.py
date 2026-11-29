"""Load one area as a runtime-facing scene description.

The area readers are separate on purpose: ``area_layout`` reads ``ARL``
metadata, ``navigation`` reads the grid, ``room_layout`` reads the ``RML``
placements and ``area_collision`` combines the static ``.opf`` with the model
``.phy`` collision. This module joins them for one environment and produces a
single summary that a runtime can consume.

Everything is read in memory. The installation is never written.
"""

from __future__ import annotations

import argparse
import json
import logging
from dataclasses import dataclass
from pathlib import Path

from .area_collision import (
    AreaCollision,
    AreaCollisionError,
    read_area_collision,
    read_room_layouts,
)
from .area_layout import AreaLayout, AreaLayoutError, read_area_layout
from .navigation import NavigationError, NavigationGrid, read_navigation
from .resource_index import ResourceCandidate
from .room_layout import RoomLayout

logger = logging.getLogger(__name__)


class AreaSceneError(ValueError):
    """Raised when an area scene cannot be assembled."""


@dataclass(frozen=True)
class AreaScene:
    environment: str
    directory: Path
    arl_path: Path
    layout: AreaLayout
    navigation: NavigationGrid | None
    rooms: tuple[RoomLayout, ...]
    collision: AreaCollision | None

    @property
    def room_count(self) -> int:
        return len(self.rooms)

    @property
    def model_instances(self) -> int:
        return sum(len(room.models) for room in self.rooms)

    @property
    def navigation_cells(self) -> int | None:
        return None if self.navigation is None else self.navigation.cells


def resolve_environment(target: str | Path, root: str | Path | None = None) -> tuple[Path, Path]:
    """Return ``(environment_directory, arl_path)`` for a name, dir, ARL or OPF.

    ``target`` may be an environment name such as ``lak100d``, an environment
    directory, its ``.arl`` or its ``.opf``. With ``root`` a bare name is
    resolved under ``packages/core/env``.
    """

    raw = str(target)
    if "/" not in raw and "\\" not in raw and Path(raw).suffix == "" and not Path(raw).is_dir():
        if root is None:
            raise AreaSceneError("root is required to resolve an environment name")
        directory = Path(root).expanduser() / "packages" / "core" / "env" / raw
        return directory, directory.parent / f"{raw}.arl"

    path = Path(target)
    if path.is_dir():
        directory = path
        return directory, directory.parent / f"{directory.name}.arl"

    suffix = path.suffix.lower()
    if suffix == ".arl":
        return path.parent / path.stem, path
    if suffix == ".opf":
        directory = path.parent / path.stem
        return directory, directory.with_suffix(".arl")
    raise AreaSceneError(f"expected an environment name, directory, .arl or .opf, got {path}")


def load_area_scene(
    target: str | Path,
    root: str | Path | None = None,
    include_navigation: bool = True,
    include_collision: bool = True,
    index: dict[str, list[ResourceCandidate]] | None = None,
    max_triangles: int = 4_000_000,
) -> AreaScene:
    """Load the layout, navigation and collision of one area."""

    directory, arl_path = resolve_environment(target, root)
    if not arl_path.is_file():
        raise AreaSceneError(f"area layout not found: {arl_path}")
    if not (directory / f"{directory.name}.rim").is_file():
        raise AreaSceneError(f"environment RIM not found in {directory}")

    try:
        layout = read_area_layout(arl_path)
    except (AreaLayoutError, OSError) as error:
        raise AreaSceneError(str(error)) from error
    logger.debug("area %r in %s: layout %r", layout.area_name, directory.name, layout.layout_name)

    navigation: NavigationGrid | None = None
    if include_navigation:
        try:
            navigation = read_navigation(arl_path)
        except NavigationError as error:
            logger.warning("area %s has no navigation grid: %s", directory.name, error)
        else:
            logger.debug(
                "navigation %dx%d, %d cells",
                navigation.columns or 0,
                navigation.rows or 0,
                navigation.cells or 0,
            )

    rooms = tuple(read_room_layouts(directory / f"{directory.name}.rim"))
    logger.debug("%d room layouts, %d model instances", len(rooms), sum(len(r.models) for r in rooms))

    collision: AreaCollision | None = None
    if include_collision:
        try:
            collision = read_area_collision(
                directory,
                max_triangles=max_triangles,
                root=root,
                index=index,
            )
        except AreaCollisionError as error:
            raise AreaSceneError(str(error)) from error
        logger.debug(
            "collision: %d triangles, %d primitives, %d missing models",
            collision.triangle_count,
            collision.primitive_count,
            len(collision.missing),
        )

    return AreaScene(
        environment=directory.name,
        directory=directory,
        arl_path=arl_path,
        layout=layout,
        navigation=navigation,
        rooms=rooms,
        collision=collision,
    )


def _vector(value: tuple[float, float, float] | None) -> list[float] | None:
    return None if value is None else list(value)


def to_dict(scene: AreaScene, include_rooms: bool = False) -> dict[str, object]:
    navigation = None
    if scene.navigation is not None:
        grid = scene.navigation
        navigation = {
            "columns": grid.columns,
            "rows": grid.rows,
            "cells": grid.cells,
            "cell_size": grid.cell_size,
            "clearance": grid.clearance,
            "base_position": _vector(grid.base_position),
            "normal": _vector(grid.normal),
            "data_count": grid.data_count,
            "height_count": grid.height_count,
            "room_id_count": grid.room_id_count,
            "link_count": grid.link_count,
            "link_id_count": grid.link_id_count,
        }

    collision = None
    if scene.collision is not None:
        collision = {
            "static_triangles": 0
            if scene.collision.static is None
            else scene.collision.static.triangle_count,
            "model_instances": len(scene.collision.models),
            "model_triangles": sum(
                item.collision.triangle_count for item in scene.collision.models
            ),
            "triangles": scene.collision.triangle_count,
            "vertices": scene.collision.vertices,
            "primitives": scene.collision.primitive_count,
            "empty_instances": scene.collision.empty_instances,
            "missing": list(scene.collision.missing),
            "bounds_min": _vector(scene.collision.soup.bounds_min),
            "bounds_max": _vector(scene.collision.soup.bounds_max),
        }

    payload: dict[str, object] = {
        "environment": scene.environment,
        "directory": str(scene.directory),
        "arl": str(scene.arl_path),
        "area": scene.layout.area_name,
        "layout_name": scene.layout.layout_name,
        "start_point": scene.layout.start_point_name,
        "skydome_model": scene.layout.skydome_model,
        "cutoff_height": scene.layout.cutoff_height,
        "cutoff_enabled": scene.layout.cutoff_enabled,
        "rooms": scene.room_count,
        "model_instances": scene.model_instances,
        "navigation": navigation,
        "collision": collision,
    }
    if include_rooms:
        payload["room_list"] = [
            {
                "entry": room.entry,
                "position": _vector(room.position),
                "orientation": None if room.orientation is None else list(room.orientation),
                "models": len(room.models),
            }
            for room in scene.rooms
        ]
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Load one Dragon Age area scene")
    parser.add_argument("target", help="environment name, directory, .arl or .opf")
    parser.add_argument("--root", type=Path, help="installation root")
    parser.add_argument("--no-navigation", action="store_true", help="skip the NAVI grid")
    parser.add_argument("--no-collision", action="store_true", help="skip .opf and .phy")
    parser.add_argument("--rooms", action="store_true", help="include the room list")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log loading details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    scene = load_area_scene(
        args.target,
        root=args.root,
        include_navigation=not args.no_navigation,
        include_collision=not args.no_collision,
    )
    print(json.dumps(to_dict(scene, args.rooms), ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
