"""Convert PhysX ``.opf`` collision scenes into world-space geometry.

``physics_scene`` reads the NxuStream2 XML as descriptive statistics. This
module goes one step further: it reads the triangle meshes, composes the actor
and shape poses and produces collision geometry in world space. It is the first
step towards the runtime collision and works entirely in memory.

Only triangle mesh, box, capsule and sphere shapes are represented. The binary
"cooked" block after ``</NXUSTREAM2>`` is still not interpreted, and the
conversion never writes to the installation.
"""

from __future__ import annotations

import argparse
import json
import xml.etree.ElementTree as ET
from array import array
from dataclasses import dataclass
from pathlib import Path

from .physics_scene import SHAPE_TAGS, PhysicsSceneError, parse_collection

# A pose is a row-major 3x3 rotation followed by a translation: 12 floats.
Pose = tuple[float, ...]
IDENTITY: Pose = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)

DEFAULT_MAX_TRIANGLES = 4_000_000


#: Mask bits observed on static level geometry (measured: 40 area ``.phy`` files
#: carry 0x20 or 0x10000; 40 character files carry 0x2 and neither). The engine's
#: own meaning for each bit is not decoded, so this is a measured correlation and
#: is offered as an opt-in filter, never applied silently.
STATIC_WORLD_BITS = 0x20 | 0x10000
CHARACTER_BIT = 0x2


def is_static_world(shape) -> bool:
    """Whether a shape looks like static level collision rather than an actor's."""
    return bool(getattr(shape, "collision_mask", 0) & STATIC_WORLD_BITS)


class CollisionSceneError(ValueError):
    """Raised when an ``.opf`` scene cannot be converted safely."""


@dataclass(frozen=True)
class MeshGeometry:
    mesh_id: str
    points: array
    triangles: array

    @property
    def triangle_count(self) -> int:
        return len(self.triangles) // 3


@dataclass(frozen=True)
class MeshInstance:
    mesh_id: str
    pose: Pose
    group: int | None


@dataclass(frozen=True)
class CollisionPrimitive:
    kind: str
    actor: str
    group: int | None
    pose: Pose
    radius: float | None
    height: float | None
    dimensions: tuple[float, float, float] | None
    skin_width: float | None = None


@dataclass(frozen=True)
class ActorCollision:
    actor_id: str
    name: str
    pose: Pose
    meshes: tuple[MeshInstance, ...]
    primitives: tuple[CollisionPrimitive, ...]


@dataclass(frozen=True)
class CollisionScene:
    path: Path
    meshes: dict[str, MeshGeometry]
    actors: tuple[ActorCollision, ...]

    @property
    def mesh_instances(self) -> int:
        return sum(len(actor.meshes) for actor in self.actors)

    @property
    def instance_triangles(self) -> int:
        return sum(
            self.meshes[instance.mesh_id].triangle_count
            for actor in self.actors
            for instance in actor.meshes
            if instance.mesh_id in self.meshes
        )


@dataclass(frozen=True)
class TriangleSoup:
    vertices: array
    triangles: array
    groups: array
    bounds_min: tuple[float, float, float] | None
    bounds_max: tuple[float, float, float] | None

    @property
    def triangle_count(self) -> int:
        return len(self.triangles) // 3


def _pose(text: str | None) -> Pose:
    if not text:
        return IDENTITY
    try:
        values = tuple(float(token) for token in text.split())
    except ValueError as error:
        raise CollisionSceneError(f"invalid pose: {text!r}") from error
    if len(values) < 12:
        raise CollisionSceneError(f"pose has {len(values)} values instead of 12")
    return values[:12]


def compose(outer: Pose, inner: Pose) -> Pose:
    """Return ``outer * inner`` for two row-major 3x4 poses."""

    r = outer[:9]
    t = outer[9:12]
    s = inner[:9]
    u = inner[9:12]
    a0, a1, a2, a3, a4, a5, a6, a7, a8 = r
    b0, b1, b2, b3, b4, b5, b6, b7, b8 = s
    return (
        a0 * b0 + a1 * b3 + a2 * b6,
        a0 * b1 + a1 * b4 + a2 * b7,
        a0 * b2 + a1 * b5 + a2 * b8,
        a3 * b0 + a4 * b3 + a5 * b6,
        a3 * b1 + a4 * b4 + a5 * b7,
        a3 * b2 + a4 * b5 + a5 * b8,
        a6 * b0 + a7 * b3 + a8 * b6,
        a6 * b1 + a7 * b4 + a8 * b7,
        a6 * b2 + a7 * b5 + a8 * b8,
        a0 * u[0] + a1 * u[1] + a2 * u[2] + t[0],
        a3 * u[0] + a4 * u[1] + a5 * u[2] + t[1],
        a6 * u[0] + a7 * u[1] + a8 * u[2] + t[2],
    )


def transform_points(points: array, pose: Pose) -> array:
    """Apply a pose to an ``array`` of xyz floats and return a new array."""

    result = array("f", bytes(4 * len(points)))
    r0, r1, r2, r3, r4, r5, r6, r7, r8 = pose[:9]
    tx, ty, tz = pose[9:12]
    for index in range(0, len(points), 3):
        x = points[index]
        y = points[index + 1]
        z = points[index + 2]
        result[index] = r0 * x + r1 * y + r2 * z + tx
        result[index + 1] = r3 * x + r4 * y + r5 * z + ty
        result[index + 2] = r6 * x + r7 * y + r8 * z + tz
    return result


def _floats(text: str | None, expected: int | None = None) -> array:
    if not text:
        return array("f")
    try:
        values = array("f", (float(token) for token in text.split()))
    except ValueError as error:
        raise CollisionSceneError(f"invalid float list: {text[:40]!r}") from error
    if expected is not None and len(values) % expected:
        raise CollisionSceneError(
            f"float list has {len(values)} values, not a multiple of {expected}"
        )
    return values


def _indices(text: str | None) -> array:
    if not text:
        return array("i")
    try:
        return array("i", (int(token) for token in text.split()))
    except ValueError as error:
        raise CollisionSceneError(f"invalid index list: {text[:40]!r}") from error


def _read_mesh(element: ET.Element) -> MeshGeometry:
    simple = element.find("NxSimpleTriangleMesh")
    points = _floats(simple.findtext("points") if simple is not None else None, 3)
    triangles = _indices(simple.findtext("triangles") if simple is not None else None)
    if len(triangles) % 3:
        raise CollisionSceneError(f"mesh {element.get('id', '')!r} has partial triangles")
    return MeshGeometry(
        mesh_id=element.get("id", ""),
        points=points,
        triangles=triangles,
    )


def _first_float(text: str | None) -> float | None:
    if not text:
        return None
    try:
        return float(text.split()[0])
    except (ValueError, IndexError):
        return None


def _integer(text: str | None) -> int | None:
    if not text:
        return None
    try:
        return int(text.strip())
    except ValueError:
        return None


def _read_actor(element: ET.Element) -> ActorCollision:
    pose = _pose(element.findtext("globalPose"))
    name = element.get("name", "")
    meshes: list[MeshInstance] = []
    primitives: list[CollisionPrimitive] = []
    for shape in element.iter():
        kind = SHAPE_TAGS.get(shape.tag)
        if kind is None:
            continue
        base = shape.find("NxShapeDesc")
        local = _pose(base.findtext("localPose") if base is not None else None)
        world = compose(pose, local)
        group = _integer(base.findtext("group")) if base is not None else None
        if kind == "triangle_mesh":
            meshes.append(
                MeshInstance(
                    mesh_id=shape.get("meshData", ""),
                    pose=world,
                    group=group,
                )
            )
        elif kind in {"box", "capsule", "sphere"}:
            raw_dimensions = _floats(shape.get("dimensions"), 3)
            dimensions = tuple(raw_dimensions) if len(raw_dimensions) >= 3 else None
            primitives.append(
                CollisionPrimitive(
                    kind=kind,
                    actor=name,
                    group=group,
                    pose=world,
                    radius=_first_float(shape.get("radius")),
                    height=_first_float(shape.get("height")),
                    dimensions=dimensions,
                    skin_width=(
                        _first_float(base.findtext("skinWidth")) if base is not None else None
                    ),
                )
            )
    return ActorCollision(
        actor_id=element.get("id", ""),
        name=name,
        pose=pose,
        meshes=tuple(meshes),
        primitives=tuple(primitives),
    )


def read_collision_scene(
    path: str | Path,
    max_triangles: int = DEFAULT_MAX_TRIANGLES,
) -> CollisionScene:
    """Read an ``.opf`` scene and its world-space collision actors."""

    file_path = Path(path)
    try:
        collection = parse_collection(file_path.read_bytes())
    except PhysicsSceneError as error:
        raise CollisionSceneError(str(error)) from error

    meshes = {
        element.get("id", ""): _read_mesh(element)
        for element in collection.iter("NxTriangleMeshDesc")
    }
    actors = tuple(_read_actor(element) for element in collection.iter("NxActorDesc"))
    scene = CollisionScene(path=file_path, meshes=meshes, actors=actors)
    if scene.instance_triangles > max_triangles:
        raise CollisionSceneError(
            f"{scene.instance_triangles} instanced triangles exceed the caller limit"
        )
    return scene


def build_triangle_soup(
    scene: CollisionScene,
    max_triangles: int = DEFAULT_MAX_TRIANGLES,
) -> TriangleSoup:
    """Return every instanced triangle mesh in world space."""

    if scene.instance_triangles > max_triangles:
        raise CollisionSceneError(
            f"{scene.instance_triangles} instanced triangles exceed the caller limit"
        )

    vertices = array("f")
    triangles = array("i")
    groups = array("i")
    minimum: list[float] | None = None
    maximum: list[float] | None = None

    for actor in scene.actors:
        for instance in actor.meshes:
            mesh = scene.meshes.get(instance.mesh_id)
            if mesh is None:
                continue
            base = len(vertices) // 3
            world = transform_points(mesh.points, instance.pose)
            vertices.extend(world)
            triangles.extend(index + base for index in mesh.triangles)
            groups.extend([-1 if instance.group is None else instance.group] * mesh.triangle_count)

            for index in range(0, len(world), 3):
                point = (world[index], world[index + 1], world[index + 2])
                if minimum is None:
                    minimum = list(point)
                    maximum = list(point)
                else:
                    for axis in range(3):
                        minimum[axis] = min(minimum[axis], point[axis])
                        maximum[axis] = max(maximum[axis], point[axis])

    return TriangleSoup(
        vertices=vertices,
        triangles=triangles,
        groups=groups,
        bounds_min=None if minimum is None else (minimum[0], minimum[1], minimum[2]),
        bounds_max=None if maximum is None else (maximum[0], maximum[1], maximum[2]),
    )


def height_at(soup: TriangleSoup, x: float, y: float,
              ceiling: float | None = None) -> float | None:
    """Highest triangle surface under ``(x, y)``, ignoring anything above ``ceiling``.

    Straight-down ray against the world-space soup: a triangle counts when the point
    is inside it in the XY plane, and its interpolated Z is the floor height there.
    Returns ``None`` when nothing is under the point, which is what makes it usable
    as a support query rather than a blind "assume ground" test.
    """
    vertices = soup.vertices
    triangles = soup.triangles
    best: float | None = None
    for index in range(0, len(triangles) - 2, 3):
        a = triangles[index] * 3
        b = triangles[index + 1] * 3
        c = triangles[index + 2] * 3
        ax, ay, az = vertices[a], vertices[a + 1], vertices[a + 2]
        bx, by, bz = vertices[b], vertices[b + 1], vertices[b + 2]
        cx, cy, cz = vertices[c], vertices[c + 1], vertices[c + 2]
        # Barycentric test in the XY plane; degenerate (vertical) triangles are
        # skipped because they cannot support anything.
        determinant = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if -1e-9 < determinant < 1e-9:
            continue
        weight_a = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / determinant
        weight_b = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / determinant
        weight_c = 1.0 - weight_a - weight_b
        if weight_a < -1e-6 or weight_b < -1e-6 or weight_c < -1e-6:
            continue
        z = weight_a * az + weight_b * bz + weight_c * cz
        if ceiling is not None and z > ceiling:
            continue
        if best is None or z > best:
            best = z
    return best


def group_histogram(scene: CollisionScene) -> dict[str, int]:
    counts: dict[str, int] = {}
    for actor in scene.actors:
        for instance in actor.meshes:
            key = str(-1 if instance.group is None else instance.group)
            counts[key] = counts.get(key, 0) + 1
        for primitive in actor.primitives:
            key = str(-1 if primitive.group is None else primitive.group)
            counts[key] = counts.get(key, 0) + 1
    return dict(sorted(counts.items(), key=lambda item: int(item[0])))


def summary(scene: CollisionScene, include_bounds: bool = True) -> dict[str, object]:
    kinds: dict[str, int] = {"triangle_mesh": 0, "box": 0, "capsule": 0, "sphere": 0}
    for actor in scene.actors:
        kinds["triangle_mesh"] += len(actor.meshes)
        for primitive in actor.primitives:
            kinds[primitive.kind] = kinds.get(primitive.kind, 0) + 1
    payload: dict[str, object] = {
        "path": str(scene.path),
        "meshes": len(scene.meshes),
        "vertices": sum(len(mesh.points) // 3 for mesh in scene.meshes.values()),
        "triangles": sum(mesh.triangle_count for mesh in scene.meshes.values()),
        "actors": len(scene.actors),
        "instanced_triangles": scene.instance_triangles,
        "shapes": kinds,
        "missing_meshes": sorted(
            {
                instance.mesh_id
                for actor in scene.actors
                for instance in actor.meshes
                if instance.mesh_id not in scene.meshes
            }
        ),
        "groups": group_histogram(scene),
    }
    if include_bounds:
        soup = build_triangle_soup(scene)
        payload["soup"] = {
            "vertices": len(soup.vertices) // 3,
            "triangles": soup.triangle_count,
            "bounds_min": list(soup.bounds_min) if soup.bounds_min else None,
            "bounds_max": list(soup.bounds_max) if soup.bounds_max else None,
        }
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Convert a PhysX .opf scene to world collision")
    parser.add_argument("path", type=Path)
    parser.add_argument("--no-bounds", action="store_true", help="skip the triangle soup")
    parser.add_argument("--max-triangles", type=int, default=DEFAULT_MAX_TRIANGLES)
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    scene = read_collision_scene(args.path, args.max_triangles)
    print(
        json.dumps(
            summary(scene, not args.no_bounds),
            ensure_ascii=False,
            indent=2 if args.pretty else None,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
