"""Read PhysX ``NxuStream2`` collision scenes stored in ``.opf`` files.

Each environment has an ``.opf`` file that starts with two little-endian
``uint32`` values followed by an ``<NXUSTREAM2>`` XML document. The document
contains triangle meshes and actors with shapes (triangle mesh, capsule, box,
sphere and others).

This module reads the scene description and mesh statistics. It does not
convert the meshes into a runtime collision structure yet, and it never writes
to the installation.
"""

from __future__ import annotations

import argparse
import json
import struct
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

SHAPE_TAGS = {
    "NxTriangleMeshShapeDesc": "triangle_mesh",
    "NxCapsuleShapeDesc": "capsule",
    "NxBoxShapeDesc": "box",
    "NxSphereShapeDesc": "sphere",
    "NxConvexMeshShapeDesc": "convex_mesh",
    "NxHeightFieldShapeDesc": "height_field",
    "NxPlaneShapeDesc": "plane",
}

Vector = tuple[float, ...]


class PhysicsSceneError(ValueError):
    """Raised when an ``.opf`` file is not a supported NxuStream2 scene."""


@dataclass(frozen=True)
class PhysicsMesh:
    mesh_id: str
    vertices: int
    triangles: int
    bounds_min: Vector | None
    bounds_max: Vector | None


@dataclass(frozen=True)
class PhysicsShape:
    kind: str
    mesh_data: str
    local_pose: Vector | None
    group: int | None
    radius: float | None
    height: float | None
    dimensions: Vector | None
    name: str
    skin_width: float | None = None


@dataclass(frozen=True)
class PhysicsActor:
    actor_id: str
    name: str
    has_body: bool
    global_pose: Vector | None
    shapes: tuple[PhysicsShape, ...]


@dataclass(frozen=True)
class PhysicsScene:
    path: Path
    collection_id: str
    sdk_version: str
    nxu_version: str
    meshes: tuple[PhysicsMesh, ...]
    actors: tuple[PhysicsActor, ...]


def _floats(text: str | None) -> Vector | None:
    if not text:
        return None
    try:
        return tuple(float(token) for token in text.split())
    except ValueError:
        return None


def _integer(text: str | None) -> int | None:
    if not text:
        return None
    try:
        return int(text.strip())
    except ValueError:
        return None


def _first_float(text: str | None) -> float | None:
    values = _floats(text)
    return None if not values else values[0]


def _points_bounds(text: str | None) -> tuple[Vector | None, Vector | None, int]:
    values = _floats(text)
    if not values or len(values) % 3 != 0:
        return None, None, 0
    count = len(values) // 3
    xs = values[0::3]
    ys = values[1::3]
    zs = values[2::3]
    return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs)), count


def _triangle_count(text: str | None) -> int:
    if not text:
        return 0
    return len(text.split()) // 3


def _read_mesh(element: ET.Element) -> PhysicsMesh:
    simple = element.find("NxSimpleTriangleMesh")
    points = simple.findtext("points") if simple is not None else None
    triangles = simple.findtext("triangles") if simple is not None else None
    minimum, maximum, vertices = _points_bounds(points)
    return PhysicsMesh(
        mesh_id=element.get("id", ""),
        vertices=vertices,
        triangles=_triangle_count(triangles),
        bounds_min=minimum,
        bounds_max=maximum,
    )


def _read_shape(tag: str, element: ET.Element) -> PhysicsShape:
    base = element.find("NxShapeDesc")
    local_pose = _floats(base.findtext("localPose")) if base is not None else None
    group = _integer(base.findtext("group")) if base is not None else None
    name = base.get("name", "") if base is not None else ""
    dimensions = _floats(element.get("dimensions"))
    return PhysicsShape(
        kind=SHAPE_TAGS[tag],
        mesh_data=element.get("meshData", ""),
        local_pose=local_pose,
        group=group,
        radius=_first_float(element.get("radius")),
        height=_first_float(element.get("height")),
        dimensions=dimensions,
        name=name,
        skin_width=(
            _first_float(base.findtext("skinWidth")) if base is not None else None
        ),
    )


def _read_actor(element: ET.Element) -> PhysicsActor:
    shapes = tuple(
        _read_shape(tag, child)
        for child in element.iter()
        for tag in (child.tag,)
        if tag in SHAPE_TAGS
    )
    return PhysicsActor(
        actor_id=element.get("id", ""),
        name=element.get("name", ""),
        has_body=element.get("hasBody", "").lower() == "true",
        global_pose=_floats(element.findtext("globalPose")),
        shapes=shapes,
    )


def parse_collection(data: bytes) -> ET.Element:
    """Validate an ``.opf`` header and return its ``NxuPhysicsCollection``."""

    if len(data) < 8:
        raise PhysicsSceneError("file is shorter than the .opf header")
    declared_size, _data_size = struct.unpack_from("<II", data, 0)
    if declared_size != len(data):
        raise PhysicsSceneError(
            f"declared size {declared_size} does not match file size {len(data)}"
        )
    marker = data.find(b"<NXUSTREAM2>")
    if marker < 0:
        raise PhysicsSceneError("missing <NXUSTREAM2> document")
    closing = b"</NXUSTREAM2>"
    end = data.find(closing, marker)
    if end < 0:
        raise PhysicsSceneError("unterminated <NXUSTREAM2> document")
    end += len(closing)
    try:
        root = ET.fromstring(data[marker:end])
    except ET.ParseError as error:
        raise PhysicsSceneError(f"invalid NxuStream2 XML: {error}") from error

    collection = root.find("NxuPhysicsCollection")
    if collection is None:
        raise PhysicsSceneError("missing NxuPhysicsCollection")
    return collection


def read_physics_scene(path: str | Path) -> PhysicsScene:
    """Read one ``.opf`` scene without converting its collision geometry."""

    file_path = Path(path)
    collection = parse_collection(file_path.read_bytes())
    meshes = tuple(_read_mesh(element) for element in collection.iter("NxTriangleMeshDesc"))
    actors = tuple(_read_actor(element) for element in collection.iter("NxActorDesc"))
    return PhysicsScene(
        path=file_path,
        collection_id=collection.get("id", ""),
        sdk_version=collection.get("sdkVersion", ""),
        nxu_version=collection.get("nxuVersion", ""),
        meshes=meshes,
        actors=actors,
    )


def summary(scene: PhysicsScene) -> dict[str, object]:
    shape_counts: dict[str, int] = {}
    for actor in scene.actors:
        for shape in actor.shapes:
            shape_counts[shape.kind] = shape_counts.get(shape.kind, 0) + 1
    return {
        "path": str(scene.path),
        "collection_id": scene.collection_id,
        "sdk_version": scene.sdk_version,
        "nxu_version": scene.nxu_version,
        "meshes": len(scene.meshes),
        "vertices": sum(mesh.vertices for mesh in scene.meshes),
        "triangles": sum(mesh.triangles for mesh in scene.meshes),
        "actors": len(scene.actors),
        "shapes": shape_counts,
        "body_actors": sum(1 for actor in scene.actors if actor.has_body),
        "named_actors": sum(1 for actor in scene.actors if actor.name),
    }


def meshes_to_dict(scene: PhysicsScene, limit: int | None = None) -> list[dict[str, object]]:
    meshes = scene.meshes if limit is None else scene.meshes[:limit]
    return [
        {
            "id": mesh.mesh_id,
            "vertices": mesh.vertices,
            "triangles": mesh.triangles,
            "bounds_min": list(mesh.bounds_min) if mesh.bounds_min else None,
            "bounds_max": list(mesh.bounds_max) if mesh.bounds_max else None,
        }
        for mesh in meshes
    ]


def actors_to_dict(scene: PhysicsScene, limit: int | None = None) -> list[dict[str, object]]:
    actors = scene.actors if limit is None else scene.actors[:limit]
    return [
        {
            "id": actor.actor_id,
            "name": actor.name,
            "has_body": actor.has_body,
            "global_pose": list(actor.global_pose) if actor.global_pose else None,
            "shapes": [
                {
                    "kind": shape.kind,
                    "mesh_data": shape.mesh_data,
                    "group": shape.group,
                    "radius": shape.radius,
                    "height": shape.height,
                    "dimensions": list(shape.dimensions) if shape.dimensions else None,
                    "name": shape.name,
                    "skin_width": shape.skin_width,
                }
                for shape in actor.shapes
            ],
        }
        for actor in actors
    ]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a PhysX NxuStream2 .opf scene")
    parser.add_argument("path", type=Path)
    parser.add_argument("--meshes", action="store_true", help="include mesh statistics")
    parser.add_argument("--actors", action="store_true", help="include actors and shapes")
    parser.add_argument("--limit", type=int, help="limit mesh/actor rows")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    scene = read_physics_scene(args.path)
    payload = summary(scene)
    if args.meshes:
        payload["mesh_list"] = meshes_to_dict(scene, args.limit)
    if args.actors:
        payload["actor_list"] = actors_to_dict(scene, args.limit)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
