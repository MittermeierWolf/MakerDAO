"""Combine the static ``.opf`` collision with the ``.phy`` model collision.

An environment has two collision sources:

* ``<env>.opf`` holds the static PhysX scene of the terrain and architecture.
* every room ``.rml`` instantiates models, and each model has a ``.phy`` payload
  with its own collision geometry.

``collision_scene`` converts the ``.opf`` and ``model_collision`` places one
``.phy`` in world space. This module joins both for a whole environment: it
reads every room layout of the main RIM, resolves the ``.phy`` of each model
through the environment RIMs and merges the world triangles into one soup.

Everything happens in memory; the installation is never written.
"""

from __future__ import annotations

import argparse
import json
import logging
from array import array
from dataclasses import dataclass
from pathlib import Path

from .collision_scene import (
    DEFAULT_MAX_TRIANGLES,
    CollisionSceneError,
    TriangleSoup,
    build_triangle_soup,
    read_collision_scene,
)
from .model_collision import (
    ModelCollision,
    place_scene,
    room_model_pose,
)
from .phy_scene import PhyScene, PhySceneError, list_phy_entries, read_phy_entry
from .resource_index import ResourceCandidate, build_index, resolve_candidates
from .room_layout import (
    RoomLayout,
    RoomLayoutError,
    list_room_layouts,
    read_room_layout,
)

# Triangle group used for model collision in the merged soup. ``.opf`` groups
# are small non-negative integers, so a negative value keeps both sources
# distinguishable.
MODEL_GROUP = -2

logger = logging.getLogger(__name__)


class AreaCollisionError(ValueError):
    """Raised when an environment collision set cannot be assembled."""


@dataclass(frozen=True)
class ModelInstance:
    room: str
    model: str
    entry: str
    container: str
    collision: ModelCollision


@dataclass(frozen=True)
class AreaCollision:
    environment: str
    area: str | None
    static: TriangleSoup | None
    static_path: str | None
    models: tuple[ModelInstance, ...]
    missing: tuple[str, ...]
    soup: TriangleSoup

    @property
    def vertices(self) -> int:
        return len(self.soup.vertices) // 3

    @property
    def triangle_count(self) -> int:
        return self.soup.triangle_count

    @property
    def primitive_count(self) -> int:
        return sum(len(instance.collision.primitives) for instance in self.models)

    @property
    def empty_instances(self) -> int:
        """Model instances whose ``.phy`` has no collision geometry."""

        return sum(
            1
            for instance in self.models
            if not instance.collision.meshes and not instance.collision.primitives
        )


def _merge_bounds(
    static: TriangleSoup | None, models: tuple[ModelInstance, ...]
) -> tuple[tuple[float, float, float] | None, tuple[float, float, float] | None]:
    minimum: list[float] | None = None
    maximum: list[float] | None = None

    boxes: list[tuple[tuple[float, float, float], tuple[float, float, float]]] = []
    if static is not None and static.bounds_min is not None and static.bounds_max is not None:
        boxes.append((static.bounds_min, static.bounds_max))
    for instance in models:
        collision = instance.collision
        if collision.bounds_min is not None and collision.bounds_max is not None:
            boxes.append((collision.bounds_min, collision.bounds_max))

    for low, high in boxes:
        if minimum is None:
            minimum, maximum = list(low), list(high)
        else:
            for axis in range(3):
                minimum[axis] = min(minimum[axis], low[axis])
                maximum[axis] = max(maximum[axis], high[axis])
    if minimum is None or maximum is None:
        return None, None
    return (minimum[0], minimum[1], minimum[2]), (maximum[0], maximum[1], maximum[2])


def merge_collision(
    static: TriangleSoup | None,
    models: tuple[ModelInstance, ...],
    max_triangles: int = DEFAULT_MAX_TRIANGLES,
) -> TriangleSoup:
    """Merge the static soup and every placed model into one world soup.

    Static triangles keep their ``.opf`` group. Model triangles receive
    ``MODEL_GROUP`` because the ``.phy`` payload has no group field.
    """

    static_triangles = 0 if static is None else static.triangle_count
    model_triangles = sum(instance.collision.triangle_count for instance in models)
    if static_triangles + model_triangles > max_triangles:
        raise AreaCollisionError(
            f"{static_triangles + model_triangles} triangles exceed the caller limit"
        )

    vertices = array("f")
    triangles = array("i")
    groups = array("i")
    if static is not None:
        vertices.extend(static.vertices)
        triangles.extend(static.triangles)
        groups.extend(static.groups)

    for instance in models:
        for mesh in instance.collision.meshes:
            base = len(vertices) // 3
            vertices.extend(mesh.vertices)
            triangles.extend(index + base for index in mesh.triangles)
            groups.extend([MODEL_GROUP] * mesh.triangle_count)

    minimum, maximum = _merge_bounds(static, models)
    return TriangleSoup(
        vertices=vertices,
        triangles=triangles,
        groups=groups,
        bounds_min=minimum,
        bounds_max=maximum,
    )


def build_phy_index(containers: list[Path]) -> dict[str, tuple[Path, str]]:
    """Map lower-case ``.phy`` names to the container and entry that hold them.

    The real runtime resolves this through the resource manager. This local
    index is the equivalent for one environment directory and avoids listing
    the same RIM for every model instance.
    """

    index: dict[str, tuple[Path, str]] = {}
    for container in containers:
        try:
            names = list_phy_entries(container)
        except Exception as error:  # unreadable RIM is not fatal for the area
            logger.debug("cannot list .phy entries of %s: %s", container, error)
            continue
        for name in names:
            key = name.lower()
            if key not in index:
                index[key] = (container, name)
    logger.debug("indexed %d .phy entries in %d containers", len(index), len(containers))
    return index


def _lower_index(
    index: dict[str, list[ResourceCandidate]],
) -> dict[str, list[ResourceCandidate]]:
    """Return a case-insensitive copy of a resource index."""

    normalized: dict[str, list[ResourceCandidate]] = {}
    for key, candidates in index.items():
        normalized.setdefault(key.lower(), []).extend(candidates)
    return normalized


def _environment_paths(target: Path) -> tuple[Path, Path, Path | None, Path | None]:
    """Return ``(directory, main_rim, opf, arl)`` for an env dir/ARL/OPF path."""

    if target.is_dir():
        directory = target
        name = directory.name
        main_rim = directory / f"{name}.rim"
        opf = directory.parent / f"{name}.opf"
        arl = directory.parent / f"{name}.arl"
    else:
        suffix = target.suffix.lower()
        if suffix == ".opf":
            opf = target
            directory = target.parent / target.stem
            main_rim = directory / f"{target.stem}.rim"
            arl = target.with_suffix(".arl")
        elif suffix == ".arl":
            arl = target
            opf = target.with_suffix(".opf")
            directory = target.parent / target.stem
            main_rim = directory / f"{target.stem}.rim"
        else:
            raise AreaCollisionError(
                f"expected an environment directory, .arl or .opf, got {target}"
            )
    return directory, main_rim, opf if opf.is_file() else None, arl if arl.is_file() else None


def read_room_layouts(main_rim: Path) -> list[RoomLayout]:
    layouts: list[RoomLayout] = []
    for entry in list_room_layouts(main_rim):
        try:
            layouts.append(read_room_layout(main_rim, entry))
        except (RoomLayoutError, OSError) as error:
            logger.warning("cannot read room layout %s:%s: %s", main_rim, entry, error)
    return layouts


def read_area_collision(
    target: str | Path,
    max_triangles: int = DEFAULT_MAX_TRIANGLES,
    include_static: bool = True,
    include_models: bool = True,
    root: str | Path | None = None,
    index: dict[str, list[ResourceCandidate]] | None = None,
) -> AreaCollision:
    """Assemble the world collision of one environment.

    ``target`` may be the environment directory, its ``.arl`` or its ``.opf``.
    Shared props live outside the environment directory, so ``root`` (the
    installation root) builds the resource index and resolves every model
    through it. Without ``root`` only the RIMs next to the environment are
    searched, which is faster but leaves shared models unresolved.
    """

    directory, main_rim, opf_path, arl_path = _environment_paths(Path(target))
    if not main_rim.is_file():
        raise AreaCollisionError(f"main environment RIM not found: {main_rim}")
    if index is not None and root is None:
        raise AreaCollisionError("root is required when a resource index is passed")
    logger.debug("environment %s: main RIM %s, opf %s", directory.name, main_rim, opf_path)

    static: TriangleSoup | None = None
    if include_static:
        if opf_path is None:
            logger.warning("environment %s has no .opf", directory.name)
        else:
            try:
                scene = read_collision_scene(opf_path, max_triangles)
            except (CollisionSceneError, OSError) as error:
                raise AreaCollisionError(str(error)) from error
            static = build_triangle_soup(scene, max_triangles)
            logger.debug(
                "static %s: %d triangles, %d actors",
                opf_path.name,
                static.triangle_count,
                len(scene.actors),
            )

    instances: list[ModelInstance] = []
    missing: set[str] = set()
    if include_models:
        containers = [main_rim] + sorted(
            path
            for path in directory.glob("*.rim")
            if path != main_rim and not path.name.lower().endswith(".gpu.rim")
        )
        phy_index = build_phy_index(containers)
        root_path: Path | None = None
        lookup: dict[str, list[ResourceCandidate]] | None = None
        if root is not None or index is not None:
            root_path = Path(root).expanduser().resolve() if root is not None else None
            if index is None:
                if root_path is None:
                    raise AreaCollisionError("root is required when index is omitted")
                index = build_index(root_path)
            lookup = _lower_index(index)
            logger.debug("global resource index has %d names", len(lookup))
        cache: dict[tuple[Path, str], PhyScene] = {}
        scaled: dict[str, float] = {}
        layouts = read_room_layouts(main_rim)
        logger.debug("%d room layouts in %s", len(layouts), main_rim.name)
        for layout in layouts:
            for model in layout.models:
                if not model.file:
                    continue
                key = f"{model.file}.phy".lower()
                resolved = phy_index.get(key)
                if resolved is None and lookup is not None:
                    candidates = resolve_candidates(lookup.get(key, []))
                    if candidates:
                        candidate = candidates[0]
                        if root_path is None:
                            raise AreaCollisionError("root is required to read indexed containers")
                        resolved = (root_path / candidate.container, candidate.name)
                        logger.debug(
                            "model %r resolved through the index to %s:%s",
                            model.file,
                            candidate.container,
                            candidate.name,
                        )
                if resolved is None:
                    missing.add(model.file)
                    logger.debug(
                        "model %r in %s has no .phy", model.file, layout.entry
                    )
                    continue
                container, entry = resolved
                key = (container, entry)
                scene = cache.get(key)
                if scene is None:
                    try:
                        scene = read_phy_entry(container, entry, warn=False)
                    except (PhySceneError, OSError) as error:
                        logger.warning(
                            "cannot read .phy %s:%s: %s", container, entry, error
                        )
                        missing.add(model.file)
                        continue
                    cache[key] = scene
                if model.scale is not None and float(model.scale) != 1.0:
                    scaled.setdefault(model.file, float(model.scale))
                collision = place_scene(
                    scene, room_model_pose(layout, model, warn=False), warn=False
                )
                instances.append(
                    ModelInstance(
                        room=layout.entry,
                        model=model.file,
                        entry=entry,
                        container=str(container),
                        collision=collision,
                    )
                )
        if scaled:
            logger.info(
                "%d models use non-unit scale (e.g. %s)",
                len(scaled),
                ", ".join(f"{name}={value:g}" for name, value in list(scaled.items())[:5]),
            )

    models = tuple(instances)
    soup = merge_collision(static, models, max_triangles)
    area = None
    if arl_path is not None:
        from .area_layout import AreaLayoutError, read_area_layout

        try:
            area = read_area_layout(arl_path).area_name
        except (AreaLayoutError, OSError) as error:
            logger.debug("cannot read area name from %s: %s", arl_path, error)

    if missing:
        logger.warning(
            "%d models have no usable .phy in %s (e.g. %s)",
            len(missing),
            directory.name,
            ", ".join(sorted(missing)[:5]),
        )
    empty = sum(
        1
        for instance in instances
        if not instance.collision.meshes and not instance.collision.primitives
    )
    if empty:
        logger.info("%d model instances have a .phy without collision", empty)
    result = AreaCollision(
        environment=directory.name,
        area=area,
        static=static,
        static_path=None if opf_path is None else str(opf_path),
        models=models,
        missing=tuple(sorted(missing)),
        soup=soup,
    )
    logger.debug(
        "area %s: %d model instances, %d vertices, %d triangles, %d primitives",
        result.environment,
        len(models),
        result.vertices,
        result.triangle_count,
        result.primitive_count,
    )
    return result


def _vector(value: tuple[float, float, float] | None) -> list[float] | None:
    return None if value is None else list(value)


def to_dict(collision: AreaCollision, include_models: bool = True) -> dict[str, object]:
    payload: dict[str, object] = {
        "environment": collision.environment,
        "area": collision.area,
        "static_path": collision.static_path,
        "static_triangles": 0 if collision.static is None else collision.static.triangle_count,
        "model_instances": len(collision.models),
        "model_models": len({instance.model for instance in collision.models}),
        "model_triangles": sum(
            instance.collision.triangle_count for instance in collision.models
        ),
        "vertices": collision.vertices,
        "triangles": collision.triangle_count,
        "primitives": collision.primitive_count,
        "empty_instances": collision.empty_instances,
        "bounds_min": _vector(collision.soup.bounds_min),
        "bounds_max": _vector(collision.soup.bounds_max),
        "missing": list(collision.missing),
    }
    if include_models:
        payload["models"] = [
            {
                "room": instance.room,
                "model": instance.model,
                "entry": instance.entry,
                "container": instance.container,
                "triangles": instance.collision.triangle_count,
                "vertices": instance.collision.vertex_count,
                "primitives": len(instance.collision.primitives),
            }
            for instance in collision.models
        ]
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Combine .opf static and .phy model collision for an area"
    )
    parser.add_argument("target", type=Path, help="environment directory, .arl or .opf")
    parser.add_argument(
        "--root",
        type=Path,
        help="installation root; resolves shared .phy through the resource index",
    )
    parser.add_argument("--no-static", action="store_true", help="skip the .opf")
    parser.add_argument("--no-models", action="store_true", help="skip the .phy models")
    parser.add_argument("--no-model-list", action="store_true", help="omit per-model rows")
    parser.add_argument("--max-triangles", type=int, default=DEFAULT_MAX_TRIANGLES)
    parser.add_argument(
        "--floor",
        nargs=2,
        type=float,
        metavar=("X", "Y"),
        help="print the floor height under this point instead of the whole scene",
    )
    parser.add_argument("--ceiling", type=float, default=None, help="ignore surfaces above Z")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log assembly details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    collision = read_area_collision(
        args.target,
        args.max_triangles,
        include_static=not args.no_static,
        include_models=not args.no_models,
        root=args.root,
    )
    if args.floor is not None:
        from .collision_scene import height_at

        x, y = args.floor
        height = height_at(collision.soup, x, y, args.ceiling)
        print(
            json.dumps(
                {
                    "x": x,
                    "y": y,
                    "height": height,
                    "supported": height is not None,
                    "triangles": collision.triangle_count,
                },
                ensure_ascii=False,
            )
        )
        return 0 if height is not None else 1

    print(
        json.dumps(
            to_dict(collision, not args.no_model_list),
            ensure_ascii=False,
            indent=2 if args.pretty else None,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
