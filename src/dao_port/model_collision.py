"""Place ``.phy`` model collision in world space through the room layout.

An ``RML`` places each room and each model with a position, a quaternion and a
uniform scale. The engine composes them with the shape pose stored in the
``.phy`` payload:

``world = T(room.position) . R(room.orientation)
          . T(model.position) . R(model.orientation) . S(model.scale)
          . T(shape.position) . R(shape.orientation)``

The composition was validated against the ``.opf`` static physics of the
shipped game: 584 model actors across the 132 ``.opf`` files reproduce the
``globalPose`` translation and rotation exactly, and the ``.phy`` mesh points
are byte-identical to the ``.opf`` mesh points (954 mesh shapes).

Quaternions are stored as ``(x, y, z, w)``. The module works in memory and
never writes to the installation.
"""

from __future__ import annotations

import argparse
import json
import logging
from array import array
from dataclasses import dataclass
from pathlib import Path

from .collision_scene import Pose, compose, transform_points
from .phy_scene import (
    PhyScene,
    PhySceneError,
    PhyShape,
    list_phy_entries,
    read_phy_entry,
)
from .room_layout import RoomLayout, RoomLayoutError, RoomModel, read_room_layout

QUATERNION_IDENTITY = (0.0, 0.0, 0.0, 1.0)

logger = logging.getLogger(__name__)


class ModelCollisionError(ValueError):
    """Raised when a model cannot be placed in world space."""


def quaternion_matrix(quaternion: tuple[float, ...] | None) -> tuple[float, ...]:
    """Return the row-major 3x3 rotation matrix of an ``(x, y, z, w)`` quaternion.

    The quaternion is normalised first so slightly denormalised authoring data
    still produces a proper rotation. A missing quaternion is the identity.
    """

    if quaternion is None:
        return (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    x, y, z, w = (float(item) for item in quaternion[:4])
    length = (x * x + y * y + z * z + w * w) ** 0.5
    if length == 0.0:
        return (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    x, y, z, w = x / length, y / length, z / length, w / length
    return (
        1.0 - 2.0 * (y * y + z * z),
        2.0 * (x * y - z * w),
        2.0 * (x * z + y * w),
        2.0 * (x * y + z * w),
        1.0 - 2.0 * (x * x + z * z),
        2.0 * (y * z - x * w),
        2.0 * (x * z - y * w),
        2.0 * (y * z + x * w),
        1.0 - 2.0 * (x * x + y * y),
    )


def pose_from(
    position: tuple[float, ...] | None,
    orientation: tuple[float, ...] | None,
    scale: float = 1.0,
) -> Pose:
    """Build a row-major 3x4 pose from a position, quaternion and scale."""

    rotation = quaternion_matrix(orientation)
    x, y, z = (float(item) for item in (position or (0.0, 0.0, 0.0))[:3])
    return (
        rotation[0] * scale,
        rotation[1] * scale,
        rotation[2] * scale,
        rotation[3] * scale,
        rotation[4] * scale,
        rotation[5] * scale,
        rotation[6] * scale,
        rotation[7] * scale,
        rotation[8] * scale,
        x,
        y,
        z,
    )


def room_model_pose(room: RoomLayout | None, model: RoomModel, warn: bool = True) -> Pose:
    """Return the world pose of a model inside a room layout."""

    room_pose = pose_from(
        None if room is None else room.position,
        None if room is None else room.orientation,
        1.0,
    )
    scale = 1.0 if model.scale is None else float(model.scale)
    if scale != 1.0 and warn:
        logger.warning(
            "model %r has scale %g; model scale is applied by hypothesis",
            model.file,
            scale,
        )
    model_pose = pose_from(model.position, model.orientation, scale)
    world = compose(room_pose, model_pose)
    logger.debug(
        "room %r pose %s + model %r pose %s -> world %s",
        None if room is None else room.entry,
        room_pose,
        model.file,
        model_pose,
        world,
    )
    return world


def shape_pose(shape: PhyShape) -> Pose:
    """Return the model-local pose stored on one ``.phy`` shape.

    The per-shape scalar (field 6240) is not a geometric scale, so only the
    stored rotation and translation are applied.
    """

    return pose_from(shape.position, shape.rotation, 1.0)


@dataclass(frozen=True)
class WorldMesh:
    vertices: array
    triangles: array
    flags: int

    @property
    def triangle_count(self) -> int:
        return len(self.triangles) // 3


@dataclass(frozen=True)
class WorldPrimitive:
    kind: str
    pose: Pose
    radius: float | None
    height: float | None
    dimensions: tuple[float, float, float] | None


@dataclass(frozen=True)
class ModelCollision:
    model: str
    entry: str
    pose: Pose
    meshes: tuple[WorldMesh, ...]
    primitives: tuple[WorldPrimitive, ...]
    bounds_min: tuple[float, float, float] | None
    bounds_max: tuple[float, float, float] | None

    @property
    def triangle_count(self) -> int:
        return sum(mesh.triangle_count for mesh in self.meshes)

    @property
    def vertex_count(self) -> int:
        return sum(len(mesh.vertices) // 3 for mesh in self.meshes)


def _bounds(vertices: list[array]) -> tuple[
    tuple[float, float, float] | None, tuple[float, float, float] | None
]:
    minima = [None, None, None]
    maxima = [None, None, None]
    for points in vertices:
        for axis in range(3):
            values = points[axis::3]
            if not values:
                continue
            low = min(values)
            high = max(values)
            minima[axis] = low if minima[axis] is None else min(minima[axis], low)
            maxima[axis] = high if maxima[axis] is None else max(maxima[axis], high)
    if any(item is None for item in minima) or any(item is None for item in maxima):
        return None, None
    return (
        (minima[0], minima[1], minima[2]),
        (maxima[0], maxima[1], maxima[2]),
    )


def place_scene(scene: PhyScene, pose: Pose, warn: bool = True) -> ModelCollision:
    """Place every mesh and primitive of a ``.phy`` scene with ``pose``."""

    meshes: list[WorldMesh] = []
    primitives: list[WorldPrimitive] = []
    for shape in scene.shapes:
        local = shape_pose(shape)
        world = compose(pose, local)
        if shape.mesh is not None:
            meshes.append(
                WorldMesh(
                    vertices=transform_points(shape.mesh.vertices, world),
                    triangles=array("I", shape.mesh.triangles),
                    flags=shape.mesh.flags,
                )
            )
        else:
            primitives.append(
                WorldPrimitive(
                    kind=shape.kind,
                    pose=world,
                    radius=shape.radius,
                    height=shape.height,
                    dimensions=shape.dimensions,
                )
            )
    minimum, maximum = _bounds([mesh.vertices for mesh in meshes])
    if not meshes and not primitives and warn:
        logger.warning("scene %r placed with no meshes and no primitives", scene.entry)
    elif not meshes and warn:
        logger.warning("scene %r placed with %d primitives and no meshes", scene.entry, len(primitives))
    logger.debug(
        "placed %s: %d meshes, %d primitives, %d vertices, %d triangles",
        scene.entry,
        len(meshes),
        len(primitives),
        sum(len(mesh.vertices) // 3 for mesh in meshes),
        sum(mesh.triangle_count for mesh in meshes),
    )
    return ModelCollision(
        model=scene.name,
        entry=scene.entry,
        pose=pose,
        meshes=tuple(meshes),
        primitives=tuple(primitives),
        bounds_min=minimum,
        bounds_max=maximum,
    )


def find_phy_container(rml_container: Path, model: str) -> tuple[Path, str]:
    """Find the ``.phy`` entry of ``model`` among the sibling ``.rim`` files.

    The runtime resolves content through the resource index. This helper is a
    local fallback for the command line: it searches the directory that holds
    the room layout container, which is how environments store their RIMs.
    """

    target = f"{model}.phy".lower()
    candidates = [rml_container] + sorted(
        path
        for path in rml_container.parent.glob("*.rim")
        if path != rml_container and not path.name.lower().endswith(".gpu.rim")
    )
    for container in candidates:
        try:
            names = list_phy_entries(container)
        except Exception as error:
            logger.debug("cannot list .phy entries of %s: %s", container, error)
            continue
        for name in names:
            if name.lower() == target:
                logger.debug("resolved %s to %s:%s", target, container, name)
                return container, name
    logger.warning("no .phy entry for model %r near %s", model, rml_container)
    raise ModelCollisionError(f"no .phy entry for model {model!r}")


def read_model_collision(
    rml_container: str | Path,
    rml_entry: str,
    model: str,
    phy_container: str | Path | None = None,
    phy_entry: str | None = None,
) -> ModelCollision:
    """Read one model's collision and place it in world space.

    ``model`` is the model file name as stored in the ``RML`` (without the
    ``.phy`` suffix).
    """

    layout_path = Path(rml_container)
    try:
        room = read_room_layout(layout_path, rml_entry)
    except (RoomLayoutError, OSError) as error:
        logger.debug("cannot read room layout %s:%s", layout_path, rml_entry)
        raise ModelCollisionError(str(error)) from error
    logger.debug(
        "room layout %s:%s has %d models", layout_path, rml_entry, len(room.models)
    )

    record = next((item for item in room.models if item.file.lower() == model.lower()), None)
    if record is None:
        logger.debug(
            "model %r not found; layout models: %s",
            model,
            ", ".join(item.file for item in room.models[:20]),
        )
        raise ModelCollisionError(f"model {model!r} is not in {rml_entry!r}")

    if phy_container is not None and phy_entry is not None:
        container, entry = Path(phy_container), phy_entry
    elif phy_container is not None:
        container, entry = Path(phy_container), f"{model}.phy"
    else:
        container, entry = find_phy_container(layout_path, model)
    logger.debug("reading .phy %s:%s for model %r", container, entry, model)

    try:
        scene = read_phy_entry(container, entry)
    except PhySceneError as error:
        logger.debug("cannot read .phy %s:%s", container, entry)
        raise ModelCollisionError(str(error)) from error

    return place_scene(scene, room_model_pose(room, record))


def to_dict(collision: ModelCollision) -> dict[str, object]:
    return {
        "model": collision.model,
        "entry": collision.entry,
        "pose": [round(item, 6) for item in collision.pose],
        "meshes": len(collision.meshes),
        "vertices": collision.vertex_count,
        "triangles": collision.triangle_count,
        "bounds_min": None if collision.bounds_min is None else list(collision.bounds_min),
        "bounds_max": None if collision.bounds_max is None else list(collision.bounds_max),
        "primitives": [
            {
                "kind": primitive.kind,
                "position": [round(item, 6) for item in primitive.pose[9:12]],
                "radius": primitive.radius,
                "height": primitive.height,
                "dimensions": None
                if primitive.dimensions is None
                else list(primitive.dimensions),
            }
            for primitive in collision.primitives
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Place .phy collision in world space")
    parser.add_argument("container", type=Path, help="RIM/ERF that holds the .rml")
    parser.add_argument("--entry", required=True, help=".rml entry name")
    parser.add_argument("--model", required=True, help="model file name without .phy")
    parser.add_argument("--phy-container", type=Path, help="container that holds the .phy")
    parser.add_argument("--phy-entry", help=".phy entry name")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log placement details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    collision = read_model_collision(
        args.container,
        args.entry,
        args.model,
        args.phy_container,
        args.phy_entry,
    )
    print(json.dumps(to_dict(collision), ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
