"""Read Dragon Age: Origins model mesh hierarchies (``.mmh``) and assemble
renderable geometry and skinning data from a mesh.

A ``.mmh`` (GFF V4.0, ``MMH V0.1``) names the mesh (``6005``), the bone count
(``6256``) and a generic node tree (``6999``). Each ``mshh`` struct binds a
sub-mesh name (``6006``, matching a ``.msh`` chunk name) to a material
(``6001``) and a bone palette (``6255``) that maps the per-vertex blend indices
to skeleton bones. The node tree also holds ``node`` structs (name ``6000``,
bone index ``6254``, translation ``trsl``/``6047`` and rotation
``rota``/``6048``) that form the skeleton.

``build_render_model`` decodes the mesh chunks into interleaved float vertices
(position/normal/texcoord) and triangle indices, binding each chunk to its
material by chunk name. ``read_skeleton`` extracts the bone hierarchy and
``read_skin_data`` extracts the per-vertex blend weights and blend indices. All
three projections carry an FNV-1a 64 digest so the Python oracle and the native
core agree byte-for-byte.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, read_gff4_bytes
from .mesh import Mesh, MeshChunk, read_msh_bytes

MMH_FILE_TYPE = "MMH"
MMH_TYPE_VERSION = "V0.1"

MMH_NAME = 6000
MMH_MESH_NAME = 6005
MMH_BONE_COUNT = 6256
MMH_NODES = 6999
MMH_FACIAL_BLUEPRINT = 6248

MSHH_GROUP = 6000   # mesh group name (e.g. "Mesh1"), not the chunk name
MSHH_MATERIAL = 6001
MSHH_SUFFIX = 6004  # texture variant suffix (e.g. "_du8")
MSHH_SUBMESH = 6006  # sub-mesh name, matches a .msh chunk name
MSHH_BONE_PALETTE = 6255
MSHH_CAST_RUNTIME_SHADOW = 6176
MSHH_CAST_BAKED_SHADOW = 6177
MSHH_RECEIVE_BAKED_SHADOW = 6301
MSHH_RECEIVE_RUNTIME_SHADOW = 6304

NODE_NAME = 6000
NODE_BONE = 6254
NODE_CHILDREN = 6999
TRSL_VALUE = 6047
ROTA_VALUE = 6048


class ModelError(ValueError):
    """Raised when a ``.mmh`` payload or a model assembly is malformed."""


@dataclass(frozen=True)
class ModelSubmesh:
    name: str          # 6006 sub-mesh name (matches chunk)
    group: str         # 6000 mesh group name
    material: str      # 6001 material object, without ``.mao``
    suffix: str        # 6004 texture variant suffix
    bone_palette: tuple[int, ...]  # 6255: blend index -> skeleton bone
    translation: tuple[float, float, float] = (0.0, 0.0, 0.0)
    rotation: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0)
    cast_runtime_shadow: bool = False
    cast_baked_shadow: bool = False
    receive_runtime_shadow: bool = False
    receive_baked_shadow: bool = False

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "group": self.group,
            "material": self.material,
            "suffix": self.suffix,
            "cast_runtime_shadow": self.cast_runtime_shadow,
            "cast_baked_shadow": self.cast_baked_shadow,
            "receive_runtime_shadow": self.receive_runtime_shadow,
            "receive_baked_shadow": self.receive_baked_shadow,
            "bone_palette": list(self.bone_palette),
            "translation": list(self.translation),
            "rotation": list(self.rotation),
        }


@dataclass(frozen=True)
class ModelHierarchy:
    name: str
    mesh_name: str
    bone_count: int
    submeshes: tuple[ModelSubmesh, ...]
    digest: int
    facial_blueprint: str = ""

    def submesh_for(self, chunk_name: str) -> ModelSubmesh | None:
        wanted = chunk_name.casefold()
        for submesh in self.submeshes:
            if submesh.name.casefold() == wanted:
                return submesh
        return None

    def material_for(self, chunk_name: str) -> str | None:
        submesh = self.submesh_for(chunk_name)
        return None if submesh is None else submesh.material

    def palette_for(self, chunk_name: str) -> tuple[int, ...]:
        submesh = self.submesh_for(chunk_name)
        return () if submesh is None else submesh.bone_palette

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "mesh_name": self.mesh_name,
            "bone_count": self.bone_count,
            "submeshes": [submesh.to_dict() for submesh in self.submeshes],
            "digest": f"{self.digest:016x}",
        }


@dataclass(frozen=True)
class SkeletonNode:
    name: str
    bone_index: int  # -1 for non-bone nodes
    parent_index: int  # -1 for the root
    translation: tuple[float, float, float]
    rotation: tuple[float, float, float, float]  # quaternion (x, y, z, w)

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "bone_index": self.bone_index,
            "parent_index": self.parent_index,
            "translation": list(self.translation),
            "rotation": list(self.rotation),
        }


@dataclass(frozen=True)
class Skeleton:
    bone_count: int
    nodes: tuple[SkeletonNode, ...]
    digest: int

    def to_dict(self) -> dict[str, object]:
        return {
            "bone_count": self.bone_count,
            "nodes": [node.to_dict() for node in self.nodes],
            "digest": f"{self.digest:016x}",
        }


@dataclass(frozen=True)
class RenderVertex:
    px: float
    py: float
    pz: float
    nx: float
    ny: float
    nz: float
    u: float
    v: float
    u2: float = 0.0
    v2: float = 0.0


@dataclass(frozen=True)
class RenderSubmesh:
    name: str
    material: str
    vertices: tuple[RenderVertex, ...]
    indices: tuple[int, ...]
    cast_runtime_shadow: bool = False
    cast_baked_shadow: bool = False
    receive_runtime_shadow: bool = False
    receive_baked_shadow: bool = False

    @property
    def vertex_count(self) -> int:
        return len(self.vertices)

    @property
    def index_count(self) -> int:
        return len(self.indices)


@dataclass(frozen=True)
class RenderModel:
    name: str
    mesh_name: str
    submeshes: tuple[RenderSubmesh, ...]
    digest: int

    @property
    def triangle_count(self) -> int:
        return sum(submesh.index_count for submesh in self.submeshes) // 3

    @property
    def vertex_count(self) -> int:
        return sum(submesh.vertex_count for submesh in self.submeshes)

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "mesh_name": self.mesh_name,
            "submesh_count": len(self.submeshes),
            "vertex_count": self.vertex_count,
            "triangle_count": self.triangle_count,
            "submeshes": [
                {
                    "name": submesh.name,
                    "material": submesh.material,
                    "vertex_count": submesh.vertex_count,
                    "index_count": submesh.index_count,
                    "vertices": [
                        [vertex.px, vertex.py, vertex.pz, vertex.nx, vertex.ny, vertex.nz, vertex.u, vertex.v, vertex.u2, vertex.v2]
                        for vertex in submesh.vertices
                    ],
                    "indices": list(submesh.indices),
                }
                for submesh in self.submeshes
            ],
            "digest": f"{self.digest:016x}",
        }


@dataclass(frozen=True)
class SkinVertex:
    weights: tuple[float, float, float, float]
    indices: tuple[int, int, int, int]  # raw blend indices into the submesh palette


@dataclass(frozen=True)
class SkinChunk:
    name: str
    vertices: tuple[SkinVertex, ...]


@dataclass(frozen=True)
class SkinData:
    chunks: tuple[SkinChunk, ...]
    digest: int

    @property
    def vertex_count(self) -> int:
        return sum(len(chunk.vertices) for chunk in self.chunks)


def _field(struct_value: Struct, label: int) -> object | None:
    value = struct_value.get(label)
    return None if value is None else value.value


def _require_string(struct_value: Struct, label: int, context: str) -> str:
    value = _field(struct_value, label)
    if not isinstance(value, str):
        raise ModelError(f"{context} is missing string field {label}")
    return value.rstrip("\x00")


def _optional_string(struct_value: Struct, label: int) -> str:
    value = _field(struct_value, label)
    return value.rstrip("\x00") if isinstance(value, str) else ""


def _require_int(struct_value: Struct, label: int, context: str) -> int:
    value = _field(struct_value, label)
    if not isinstance(value, int):
        raise ModelError(f"{context} is missing integer field {label}")
    return value


def _walk_mshh(value: object, out: list[Struct]) -> None:
    if isinstance(value, Struct):
        if value.label_tag == "mshh":
            out.append(value)
        for field in value.fields:
            _walk_mshh(field.value, out)
    elif isinstance(value, list):
        for item in value:
            _walk_mshh(item, out)


def _child_struct(node: Struct, tag: str) -> Struct | None:
    children = _field(node, NODE_CHILDREN)
    if not isinstance(children, Struct):
        return None
    for field in children.fields:
        value = field.value
        if isinstance(value, Struct) and value.label_tag == tag:
            return value
    return None


def _vector3(struct_value: Struct, label: int) -> tuple[float, float, float]:
    value = _field(struct_value, label)
    if not isinstance(value, list) or len(value) < 3:
        return (0.0, 0.0, 0.0)
    return (float(value[0]), float(value[1]), float(value[2]))


def _vector4(struct_value: Struct, label: int) -> tuple[float, float, float, float]:
    value = _field(struct_value, label)
    if not isinstance(value, list) or len(value) < 4:
        return (0.0, 0.0, 0.0, 0.0)
    return (float(value[0]), float(value[1]), float(value[2]), float(value[3]))


def _collect_nodes(value: object, parent_index: int, out: list[SkeletonNode]) -> None:
    """Collect ``node`` structs in depth-first order with parent indices."""
    if isinstance(value, Struct):
        if value.label_tag == "node":
            name = _optional_string(value, NODE_NAME)
            bone_index = _field(value, NODE_BONE)
            bone_index = int(bone_index) if isinstance(bone_index, int) else -1
            trsl = _child_struct(value, "trsl")
            rota = _child_struct(value, "rota")
            translation = _vector3(trsl, TRSL_VALUE) if trsl is not None else (0.0, 0.0, 0.0)
            rotation = _vector4(rota, ROTA_VALUE) if rota is not None else (0.0, 0.0, 0.0, 0.0)
            index = len(out)
            out.append(
                SkeletonNode(
                    name=name,
                    bone_index=bone_index,
                    parent_index=parent_index,
                    translation=translation,
                    rotation=rotation,
                )
            )
            children = _field(value, NODE_CHILDREN)
            if isinstance(children, Struct):
                for field in children.fields:
                    _collect_nodes(field.value, index, out)
        else:
            for field in value.fields:
                _collect_nodes(field.value, parent_index, out)
    elif isinstance(value, list):
        for item in value:
            _collect_nodes(item, parent_index, out)


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest ^= byte
        digest = (digest * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _digest_text(digest: int, text: str) -> int:
    encoded = text.encode("utf-8")
    digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
    return _fnv1a64_update(digest, encoded)


def _compute_hierarchy_digest(hierarchy: ModelHierarchy) -> int:
    digest = 0xCBF29CE484222325
    digest = _digest_text(digest, hierarchy.name)
    digest = _digest_text(digest, hierarchy.mesh_name)
    digest = _fnv1a64_update(digest, struct.pack("<I", hierarchy.bone_count))
    digest = _fnv1a64_update(digest, struct.pack("<I", len(hierarchy.submeshes)))
    for submesh in hierarchy.submeshes:
        digest = _digest_text(digest, submesh.name)
        digest = _digest_text(digest, submesh.group)
        digest = _digest_text(digest, submesh.material)
        digest = _digest_text(digest, submesh.suffix)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(submesh.bone_palette)))
        for bone in submesh.bone_palette:
            digest = _fnv1a64_update(digest, struct.pack("<I", bone))
        digest = _fnv1a64_update(
            digest,
            struct.pack(
                "<I",
                (1 if submesh.cast_runtime_shadow else 0)
                | (2 if submesh.cast_baked_shadow else 0)
                | (4 if submesh.receive_runtime_shadow else 0)
                | (8 if submesh.receive_baked_shadow else 0),
            ),
        )
    return digest


def _compute_skeleton_digest(skeleton: Skeleton) -> int:
    digest = 0xCBF29CE484222325
    digest = _fnv1a64_update(digest, struct.pack("<I", skeleton.bone_count))
    digest = _fnv1a64_update(digest, struct.pack("<I", len(skeleton.nodes)))
    for node in skeleton.nodes:
        digest = _digest_text(digest, node.name)
        digest = _fnv1a64_update(digest, struct.pack("<ii", node.bone_index, node.parent_index))
        digest = _fnv1a64_update(digest, struct.pack("<3f", *node.translation))
        digest = _fnv1a64_update(digest, struct.pack("<4f", *node.rotation))
    return digest


def _compute_skin_digest(skin: SkinData) -> int:
    digest = 0xCBF29CE484222325
    digest = _fnv1a64_update(digest, struct.pack("<I", len(skin.chunks)))
    for chunk in skin.chunks:
        digest = _digest_text(digest, chunk.name)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(chunk.vertices)))
        for vertex in chunk.vertices:
            digest = _fnv1a64_update(digest, struct.pack("<4f", *vertex.weights))
            digest = _fnv1a64_update(digest, struct.pack("<4i", *vertex.indices))
    return digest


def read_mmh_bytes(data: bytes, *, max_elements: int = 1_000_000) -> ModelHierarchy:
    """Read one in-memory ``.mmh`` payload."""
    try:
        document = read_gff4_bytes(data, max_elements)
    except GFF4Error as error:
        raise ModelError(f"not a readable MMH payload: {error}") from error
    header = document.header
    if header.file_type.strip() != MMH_FILE_TYPE:
        raise ModelError(f"not an MMH payload: {header.file_type!r}")
    if header.type_version != MMH_TYPE_VERSION:
        raise ModelError(f"unsupported MMH version: {header.type_version!r}")

    top = document.top_level
    name = _require_string(top, MMH_NAME, "model")
    mesh_name = _require_string(top, MMH_MESH_NAME, "model")
    bone_count = _require_int(top, MMH_BONE_COUNT, "model")

    mshh_nodes: list[Struct] = []
    _walk_mshh(top, mshh_nodes)
    submeshes: list[ModelSubmesh] = []
    for node in mshh_nodes:
        palette_value = _field(node, MSHH_BONE_PALETTE)
        palette: tuple[int, ...] = ()
        if isinstance(palette_value, list):
            palette = tuple(int(item) for item in palette_value)
        trsl = _child_struct(node, "trsl")
        rota = _child_struct(node, "rota")
        translation = _vector3(trsl, TRSL_VALUE) if trsl is not None else (0.0, 0.0, 0.0)
        rotation = _vector4(rota, ROTA_VALUE) if rota is not None else (0.0, 0.0, 0.0, 1.0)
        submeshes.append(
            ModelSubmesh(
                name=_optional_string(node, MSHH_SUBMESH),
                group=_optional_string(node, MSHH_GROUP),
                material=_optional_string(node, MSHH_MATERIAL),
                suffix=_optional_string(node, MSHH_SUFFIX),
                bone_palette=palette,
                translation=translation,
                rotation=rotation,
                cast_runtime_shadow=bool(_field(node, MSHH_CAST_RUNTIME_SHADOW) or 0),
                cast_baked_shadow=bool(_field(node, MSHH_CAST_BAKED_SHADOW) or 0),
                receive_runtime_shadow=bool(_field(node, MSHH_RECEIVE_RUNTIME_SHADOW) or 0),
                receive_baked_shadow=bool(_field(node, MSHH_RECEIVE_BAKED_SHADOW) or 0),
            )
        )

    facial_blueprint = _optional_string(top, MMH_FACIAL_BLUEPRINT)

    hierarchy = ModelHierarchy(
        name=name,
        mesh_name=mesh_name,
        bone_count=bone_count,
        submeshes=tuple(submeshes),
        digest=0,
        facial_blueprint=facial_blueprint.strip("\x00").strip(),
    )
    digest = _compute_hierarchy_digest(hierarchy)
    return ModelHierarchy(
        name=name,
        mesh_name=mesh_name,
        bone_count=bone_count,
        submeshes=tuple(submeshes),
        digest=digest,
        facial_blueprint=facial_blueprint.strip("\x00").strip(),
    )


def read_mmh(path: str | Path, *, max_elements: int = 1_000_000) -> ModelHierarchy:
    return read_mmh_bytes(Path(path).read_bytes(), max_elements=max_elements)


def read_skeleton_bytes(data: bytes, *, max_elements: int = 1_000_000) -> Skeleton:
    """Read the skeleton (node tree) of one in-memory ``.mmh`` payload."""
    try:
        document = read_gff4_bytes(data, max_elements)
    except GFF4Error as error:
        raise ModelError(f"not a readable MMH payload: {error}") from error
    header = document.header
    if header.file_type.strip() != MMH_FILE_TYPE:
        raise ModelError(f"not an MMH payload: {header.file_type!r}")
    if header.type_version != MMH_TYPE_VERSION:
        raise ModelError(f"unsupported MMH version: {header.type_version!r}")

    top = document.top_level
    bone_count = _require_int(top, MMH_BONE_COUNT, "model")
    nodes: list[SkeletonNode] = []
    _collect_nodes(top, -1, nodes)

    skeleton = Skeleton(bone_count=bone_count, nodes=tuple(nodes), digest=0)
    digest = _compute_skeleton_digest(skeleton)
    return Skeleton(bone_count=bone_count, nodes=tuple(nodes), digest=digest)


def read_skeleton(path: str | Path, *, max_elements: int = 1_000_000) -> Skeleton:
    return read_skeleton_bytes(Path(path).read_bytes(), max_elements=max_elements)


def _component(value: object, index: int) -> float:
    """Return the ``index``-th float of a decoded vertex element, defaulting 0."""
    if isinstance(value, tuple):
        if index < len(value):
            return float(value[index])
        return 0.0
    if isinstance(value, (int, float)):
        return float(value) if index == 0 else 0.0
    return 0.0


def _assemble_chunk(chunk: MeshChunk, material: str) -> RenderSubmesh:
    # Map usage -> decoded element by walking the declaration order.
    position_index: int | None = None
    normal_index: int | None = None
    texcoord_index: int | None = None
    lightmap_index: int | None = None
    texcoord_ordinal = 0
    for index, element in enumerate(chunk.declaration):
        if element.usage == 0 and position_index is None:
            position_index = index
        elif element.usage == 3 and normal_index is None:
            normal_index = index
        elif element.usage == 5:
            if texcoord_ordinal == 0:
                texcoord_index = index
            elif texcoord_ordinal == 1:
                lightmap_index = index
            texcoord_ordinal += 1

    vertices: list[RenderVertex] = []
    for raw in chunk.decode_vertices():
        px = py = pz = 0.0
        nx = ny = nz = 0.0
        u = v = 0.0
        u2 = v2 = 0.0
        if position_index is not None:
            position = raw[position_index]
            px = _component(position, 0)
            py = _component(position, 1)
            pz = _component(position, 2)
        if normal_index is not None:
            normal = raw[normal_index]
            nx = _component(normal, 0)
            ny = _component(normal, 1)
            nz = _component(normal, 2)
        if texcoord_index is not None:
            texcoord = raw[texcoord_index]
            u = _component(texcoord, 0)
            v = _component(texcoord, 1)
        if lightmap_index is not None:
            texcoord = raw[lightmap_index]
            u2 = _component(texcoord, 0)
            v2 = _component(texcoord, 1)
        vertices.append(RenderVertex(px=px, py=py, pz=pz, nx=nx, ny=ny, nz=nz, u=u, v=v,
                                     u2=u2, v2=v2))

    indices = tuple(int(index) for index in chunk.decode_indices())
    return RenderSubmesh(name=chunk.name, material=material, vertices=tuple(vertices), indices=indices)


def _compute_model_digest(model: RenderModel) -> int:
    digest = 0xCBF29CE484222325
    digest = _digest_text(digest, model.name)
    digest = _digest_text(digest, model.mesh_name)
    digest = _fnv1a64_update(digest, struct.pack("<I", len(model.submeshes)))
    for submesh in model.submeshes:
        digest = _digest_text(digest, submesh.name)
        digest = _digest_text(digest, submesh.material)
        digest = _fnv1a64_update(
            digest,
            struct.pack(
                "<I",
                (1 if submesh.cast_runtime_shadow else 0)
                | (2 if submesh.cast_baked_shadow else 0)
                | (4 if submesh.receive_runtime_shadow else 0)
                | (8 if submesh.receive_baked_shadow else 0),
            ),
        )
        digest = _fnv1a64_update(digest, struct.pack("<I", submesh.vertex_count))
        for vertex in submesh.vertices:
            digest = _fnv1a64_update(
                digest,
                struct.pack(
                    "<10f",
                    vertex.px, vertex.py, vertex.pz,
                    vertex.nx, vertex.ny, vertex.nz,
                    vertex.u, vertex.v,
                    vertex.u2, vertex.v2,
                ),
            )
        digest = _fnv1a64_update(digest, struct.pack("<I", submesh.index_count))
        for index in submesh.indices:
            digest = _fnv1a64_update(digest, struct.pack("<I", index))
    return digest


def build_render_model(mesh: Mesh, hierarchy: ModelHierarchy) -> RenderModel:
    """Assemble a renderable model from a mesh and its model hierarchy."""
    submeshes: list[RenderSubmesh] = []
    for chunk in mesh.chunks:
        source = hierarchy.submesh_for(chunk.name)
        material = hierarchy.material_for(chunk.name) or ""
        assembled = _assemble_chunk(chunk, material)
        if source is not None:
            assembled = RenderSubmesh(
                name=assembled.name,
                material=assembled.material,
                vertices=assembled.vertices,
                indices=assembled.indices,
                cast_runtime_shadow=source.cast_runtime_shadow,
                cast_baked_shadow=source.cast_baked_shadow,
                receive_runtime_shadow=source.receive_runtime_shadow,
                receive_baked_shadow=source.receive_baked_shadow,
            )
        submeshes.append(assembled)

    model = RenderModel(
        name=mesh.name,
        mesh_name=hierarchy.mesh_name,
        submeshes=tuple(submeshes),
        digest=0,
    )
    digest = _compute_model_digest(model)
    return RenderModel(
        name=mesh.name,
        mesh_name=hierarchy.mesh_name,
        submeshes=tuple(submeshes),
        digest=digest,
    )


def read_render_model(mmh_bytes: bytes, msh_bytes: bytes) -> RenderModel:
    """Load a model hierarchy and mesh and assemble the renderable geometry."""
    hierarchy = read_mmh_bytes(mmh_bytes)
    mesh = read_msh_bytes(msh_bytes)
    return build_render_model(mesh, hierarchy)


def read_skin_data(mesh: Mesh) -> SkinData:
    """Extract per-vertex blend weights and blend indices for every chunk.

    Blend indices are stored raw (they index the submesh bone palette, held on
    ``ModelHierarchy``); the caller maps them to skeleton bones via
    ``hierarchy.palette_for(chunk.name)``.
    """
    chunks: list[SkinChunk] = []
    for chunk in mesh.chunks:
        weight_index: int | None = None
        index_index: int | None = None
        for index, element in enumerate(chunk.declaration):
            if element.usage == 1 and weight_index is None:
                weight_index = index
            elif element.usage == 2 and index_index is None:
                index_index = index

        vertices: list[SkinVertex] = []
        for raw in chunk.decode_vertices():
            weights = (0.0, 0.0, 0.0, 0.0)
            indices = (0, 0, 0, 0)
            if weight_index is not None:
                value = raw[weight_index]
                weights = (
                    _component(value, 0),
                    _component(value, 1),
                    _component(value, 2),
                    _component(value, 3),
                )
            if index_index is not None:
                value = raw[index_index]
                indices = (
                    int(_component(value, 0)),
                    int(_component(value, 1)),
                    int(_component(value, 2)),
                    int(_component(value, 3)),
                )
            vertices.append(SkinVertex(weights=weights, indices=indices))
        chunks.append(SkinChunk(name=chunk.name, vertices=tuple(vertices)))

    skin = SkinData(chunks=tuple(chunks), digest=0)
    digest = _compute_skin_digest(skin)
    return SkinData(chunks=tuple(chunks), digest=digest)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a MMH model hierarchy payload")
    parser.add_argument("path", type=Path, help="path to a .mmh file")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)
    hierarchy = read_mmh(args.path)
    indent = 2 if args.pretty else None
    print(json.dumps(hierarchy.to_dict(), indent=indent, sort_keys=False))
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
