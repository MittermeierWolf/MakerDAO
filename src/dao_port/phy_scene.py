"""Read collision geometry from Dragon Age ``.phy`` files.

A ``.phy`` payload is GFF V4.0 type ``PHY V0.1``. Its generic object tree
contains collision shapes: triangle meshes, boxes, capsules and spheres. Mesh
shapes embed a PhysX ``NXS`` stream with a ``MESH`` chunk that stores vertices
and triangle indices.

The reader works in memory, never writes to the installation, and keeps the
stored (model-local) coordinates. ``model_collision`` places the result in
world space through the room layout transform.
"""

from __future__ import annotations

import argparse
import json
import logging
import struct
from array import array
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, locate_list, read_gff4_selected_bytes
from .resource_container import ResourcePayloadError, list_entries, read_entry

# Template field labels shared by PHY V0.1. ``SHAPE_PARAMETER`` (6240) is a
# per-shape float whose meaning is still unknown: it is 0.0 on every mesh shape
# and a small positive value (0.0017..0.02) on boxes, capsules and spheres. It
# is preserved as metadata and must not be applied as a geometric scale.
PHY_NAME = 6000
PHY_CHILDREN = 6999
PHY_VOLUME = 6237
SHAPE_KIND = 6058
SHAPE_NAME = 6059
SHAPE_QUATERNION = 6060
SHAPE_POSITION = 6061
SHAPE_PARAMETER = 6240
SHAPE_ALT_NAME = 6241
SHAPE_ALLOW_EMITTER = 6244
SHAPE_GROUP = 6245
SHAPE_FADEABLE = 6252
#: Collision-mask bytes and the bit each one contributes, in the engine's order
#: (DAODecomp ``ReadPHYShape``).
MASK_BITS = ((6063, 0xFFFFFFFF), (6065, 0x1), (6066, 0x2), (6067, 0x4), (6068, 0x8),
             (6069, 0x20), (6070, 0x1000000), (6305, 0x2000000), (6277, 0x100),
             (6295, 0x10000))
MESH_SCALE = 6076
MESH_DATA = 6077
CAPSULE_RADIUS = 6072
CAPSULE_HEIGHT = 6073
BOX_DIMENSIONS = 6071

SHAPE_KINDS = {1: "sphere", 2: "box", 3: "capsule", 5: "mesh"}
SHAPE_TEMPLATES = {"mshs", "caps", "boxs", "sphs"}

Vector = tuple[float, ...]

logger = logging.getLogger(__name__)


class PhySceneError(ValueError):
    """Raised when a ``.phy`` payload cannot be read safely."""


@dataclass(frozen=True)
class PhyMesh:
    vertices: array
    triangles: array
    flags: int
    scale: float

    @property
    def vertex_count(self) -> int:
        return len(self.vertices) // 3

    @property
    def triangle_count(self) -> int:
        return len(self.triangles) // 3


@dataclass(frozen=True)
class PhyShape:
    kind: str
    name: str
    rotation: Vector | None
    position: Vector | None
    parameter: float | None
    radius: float | None
    height: float | None
    dimensions: Vector | None
    mesh: PhyMesh | None
    #: 6059, the physics material the shape collides as.
    material: str | None = None
    #: 6245, the collision group (0x1f by default in the engine).
    group: int | None = None
    #: Bits assembled from the mask byte fields; the high bit is set whenever any
    #: bit is, and a non-fadeable shape with bit 0x20 also gets 0x2000.
    collision_mask: int = 0
    allow_emitter_spawn: bool | None = None
    fadeable: bool | None = None
    #: Enclosing skeleton ``node`` name; a creature's shape hangs from a bone.
    bone: str = ""


@dataclass(frozen=True)
class PhyScene:
    name: str
    entry: str
    shapes: tuple[PhyShape, ...]
    #: 6237, the object volume the engine stores on the root.
    volume: float | None = None

    @property
    def mesh_shapes(self) -> tuple[PhyShape, ...]:
        return tuple(shape for shape in self.shapes if shape.mesh is not None)

    @property
    def triangle_count(self) -> int:
        return sum(shape.mesh.triangle_count for shape in self.mesh_shapes)

    @property
    def vertex_count(self) -> int:
        return sum(shape.mesh.vertex_count for shape in self.mesh_shapes)


def index_code(vertex_count: int) -> str:
    """Return the array code and width of the index buffer for a mesh."""

    if vertex_count <= 0x100:
        return "B"
    if vertex_count <= 0x10000:
        return "H"
    return "I"


def parse_mesh_blob(blob: bytes) -> PhyMesh:
    """Decode one PhysX ``NXS``/``MESH`` chunk into vertices and triangles."""

    if len(blob) < 36:
        raise PhySceneError("mesh blob is shorter than the NXS header")
    if blob[:4] != b"NXS\x01":
        raise PhySceneError(f"unsupported NXS signature {blob[:4]!r}")
    if blob[4:8] != b"MESH":
        raise PhySceneError(f"unsupported NXS chunk {blob[4:8]!r}")

    flags = int.from_bytes(blob[12:16], "little")
    scale = struct.unpack_from("<f", blob, 16)[0]
    vertex_count, triangle_count = struct.unpack_from("<II", blob, 28)
    if vertex_count > 10_000_000 or triangle_count > 10_000_000:
        raise PhySceneError("mesh exceeds the element limit")

    vertex_end = 36 + 12 * vertex_count
    code = index_code(vertex_count)
    size = array(code).itemsize
    index_end = vertex_end + 3 * triangle_count * size
    logger.debug(
        "mesh blob flags=%d scale=%g vertices=%d triangles=%d index=%s bytes=%d",
        flags,
        scale,
        vertex_count,
        triangle_count,
        code,
        len(blob),
    )
    if index_end > len(blob):
        raise PhySceneError(
            f"mesh needs {index_end} bytes but the blob has {len(blob)}"
        )

    vertices = array("f")
    vertices.frombytes(blob[36:vertex_end])
    indices = array(code)
    indices.frombytes(blob[vertex_end:index_end])
    if len(indices) and max(indices) >= vertex_count:
        raise PhySceneError(
            f"index {max(indices)} is outside the {vertex_count} vertices"
        )
    return PhyMesh(
        vertices=vertices,
        triangles=array("I", indices),
        flags=flags,
        scale=scale,
    )


def _text(value: object) -> str:
    return value.rstrip("\x00") if isinstance(value, str) else ""


def _values(struct: Struct) -> dict[int, object]:
    return {field.label: field.value for field in struct.fields}


def _vector(value: object, count: int) -> Vector | None:
    if not isinstance(value, list) or len(value) < count:
        return None
    return tuple(float(item) for item in value[:count])


def _number(value: object) -> float | None:
    return float(value) if isinstance(value, (int, float)) else None


def _descendants(struct: Struct) -> list[Struct]:
    result: list[Struct] = []
    stack = [struct]
    while stack:
        current = stack.pop()
        result.append(current)
        for field in current.fields:
            if isinstance(field.value, Struct):
                stack.append(field.value)
            elif isinstance(field.value, list):
                stack.extend(item for item in field.value if isinstance(item, Struct))
    return result


def _descendants_scoped(struct: Struct, document) -> list[tuple[Struct, str]]:
    """Descendants in the same order as ``_descendants`` plus their enclosing node."""
    result: list[tuple[Struct, str]] = []
    stack: list[tuple[Struct, str]] = [(struct, "")]
    while stack:
        current, bone = stack.pop()
        result.append((current, bone))
        child_bone = bone
        if _template_tag(current, document) == "node":
            name = _text(_values(current).get(PHY_NAME))
            if name:
                child_bone = name
        for field in current.fields:
            value = field.value
            if isinstance(value, Struct):
                stack.append((value, child_bone))
            elif isinstance(value, list):
                stack.extend((item, child_bone) for item in value if isinstance(item, Struct))
    return result


def _template_tag(struct: Struct, document) -> str | None:
    if struct.template_index < 0:
        return None
    return document.template_by_index(struct.template_index).label_tag


def _collision_mask(values: dict) -> int:
    """Assemble the mask bits and apply the engine's two derived bits."""
    mask = 0
    for field, bit in MASK_BITS:
        if values.get(field):
            mask |= bit
    if mask != 0:
        mask |= 0x80000000
    fadeable = bool(values.get(SHAPE_FADEABLE))
    if not fadeable and (mask & 0x20):
        mask |= 0x2000
    return mask


def _read_shape(struct: Struct, document, data: bytes, bone: str = "") -> PhyShape:
    values = _values(struct)
    kind = SHAPE_KINDS.get(values.get(SHAPE_KIND))
    if kind is None:
        raise PhySceneError(f"unknown shape kind {values.get(SHAPE_KIND)!r}")

    radius = height = None
    dimensions = None
    mesh = None
    for item in _descendants(struct)[1:]:
        tag = _template_tag(item, document)
        item_values = _values(item)
        if tag == "mshs":
            raw = locate_list(data, document, item, MESH_DATA)
            if raw is not None and raw.count:
                blob = data[raw.offset : raw.offset + raw.count]
                mesh = parse_mesh_blob(blob)
            else:
                logger.warning("mesh shape %r has no 6077 blob", values.get(SHAPE_NAME))
        elif tag == "caps":
            radius = _number(item_values.get(CAPSULE_RADIUS))
            height = _number(item_values.get(CAPSULE_HEIGHT))
        elif tag == "boxs":
            dimensions = _vector(item_values.get(BOX_DIMENSIONS), 3)
        elif tag == "sphs":
            radius = _number(item_values.get(CAPSULE_RADIUS))

    return PhyShape(
        kind=kind,
        # 6241 carries the real shape name ("CollisionBox03"); 6059 is the physics
        # material and is empty on most shapes.
        name=_text(values.get(SHAPE_ALT_NAME)) or _text(values.get(SHAPE_NAME)),
        material=_text(values.get(SHAPE_NAME)) or None,
        group=int(values[SHAPE_GROUP]) if SHAPE_GROUP in values else None,
        collision_mask=_collision_mask(values),
        allow_emitter_spawn=bool(values.get(SHAPE_ALLOW_EMITTER))
        if SHAPE_ALLOW_EMITTER in values
        else None,
        fadeable=bool(values.get(SHAPE_FADEABLE)) if SHAPE_FADEABLE in values else None,
        rotation=_vector(values.get(SHAPE_QUATERNION), 4),
        position=_vector(values.get(SHAPE_POSITION), 3),
        parameter=_number(values.get(SHAPE_PARAMETER)),
        radius=radius,
        height=height,
        dimensions=dimensions,
        mesh=mesh,
        bone=bone,
    )


def read_phy_bytes(data: bytes, entry: str = "", warn: bool = True) -> PhyScene:
    """Read a ``.phy`` payload from memory."""

    try:
        document = read_gff4_selected_bytes(data, skip=frozenset({MESH_DATA}))
    except GFF4Error as error:
        raise PhySceneError(f"not a readable PHY payload: {error}") from error
    if document.header.file_type != "PHY ":
        raise PhySceneError(f"not a PHY payload: {document.header.file_type!r}")

    shapes = tuple(
        _read_shape(struct, document, data, bone)
        for struct, bone in _descendants_scoped(document.top_level, document)
        if _template_tag(struct, document) == "shap"
    )
    if not shapes and warn:
        logger.warning("PHY payload %r has no shapes", entry)

    scene = PhyScene(
        name=_text(document.top_level.get(PHY_NAME).value)
        if document.top_level.get(PHY_NAME)
        else "",
        entry=entry,
        shapes=shapes,
        volume=_number(document.top_level.get(PHY_VOLUME).value)
        if document.top_level.get(PHY_VOLUME)
        else None,
    )
    logger.debug(
        "read %s: %d shapes, %d meshes, %d triangles",
        entry or scene.name,
        len(scene.shapes),
        len(scene.mesh_shapes),
        scene.triangle_count,
    )
    return scene


def read_phy_entry(container: str | Path, entry: str, warn: bool = True) -> PhyScene:
    """Read one ``.phy`` entry from a RIM/ERF container in memory."""

    container_path = Path(container)
    try:
        data = read_entry(container_path, entry)
    except ResourcePayloadError as error:
        raise PhySceneError(str(error)) from error
    return read_phy_bytes(data, entry, warn)


def list_phy_entries(container: str | Path) -> tuple[str, ...]:
    return tuple(item.name for item in list_entries(container, ".phy"))


def summary(scene: PhyScene) -> dict[str, object]:
    kinds: dict[str, int] = {kind: 0 for kind in SHAPE_KINDS.values()}
    for shape in scene.shapes:
        kinds[shape.kind] = kinds.get(shape.kind, 0) + 1
    return {
        "name": scene.name,
        "entry": scene.entry,
        "shapes": len(scene.shapes),
        "kinds": kinds,
        "meshes": len(scene.mesh_shapes),
        "vertices": scene.vertex_count,
        "triangles": scene.triangle_count,
    }


def _bounds(mesh: PhyMesh) -> tuple[list[float] | None, list[float] | None]:
    if not mesh.vertices:
        return None, None
    xs = mesh.vertices[0::3]
    ys = mesh.vertices[1::3]
    zs = mesh.vertices[2::3]
    return (
        [min(xs), min(ys), min(zs)],
        [max(xs), max(ys), max(zs)],
    )


def to_dict(scene: PhyScene, include_meshes: bool = False) -> dict[str, object]:
    payload = summary(scene)
    payload["shape_list"] = []
    for shape in scene.shapes:
        item: dict[str, object] = {
            "kind": shape.kind,
            "name": shape.name,
            "position": list(shape.position) if shape.position else None,
            "rotation": list(shape.rotation) if shape.rotation else None,
            "parameter": shape.parameter,
            "radius": shape.radius,
            "height": shape.height,
            "dimensions": list(shape.dimensions) if shape.dimensions else None,
            "vertices": None if shape.mesh is None else shape.mesh.vertex_count,
            "triangles": None if shape.mesh is None else shape.mesh.triangle_count,
        }
        if include_meshes and shape.mesh is not None:
            minimum, maximum = _bounds(shape.mesh)
            item["bounds_min"] = minimum
            item["bounds_max"] = maximum
            item["mesh_flags"] = shape.mesh.flags
        payload["shape_list"].append(item)
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read .phy collision payloads")
    parser.add_argument("path", type=Path, help=".phy file or container")
    parser.add_argument("--entry", help="entry name when path is a container")
    parser.add_argument("--list", action="store_true", help="list .phy entries")
    parser.add_argument("--shapes", action="store_true", help="include shape details")
    parser.add_argument("--limits", action="store_true", help="include mesh bounds")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log parsing details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    if args.list:
        payload: object = list(list_phy_entries(args.path))
    elif args.entry:
        scene = read_phy_entry(args.path, args.entry)
        payload = to_dict(scene, args.limits) if args.shapes else summary(scene)
    else:
        scene = read_phy_bytes(args.path.read_bytes(), args.path.name)
        payload = to_dict(scene, args.limits) if args.shapes else summary(scene)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
