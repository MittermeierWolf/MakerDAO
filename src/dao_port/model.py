"""Read Dragon Age: Origins model mesh hierarchies (``.mmh``) and assemble
renderable geometry from a mesh.

A ``.mmh`` (GFF V4.0, ``MMH V0.1``) binds the mesh chunks of a ``.msh`` to
materials. The top-level struct names the mesh (``6005``) and the bone count
(``6256``); a generic node tree (``6999``) contains ``mshh`` structs, each
binding a sub-mesh name (``6000``) to a material object (``6001``, without the
``.mao`` extension).

``build_render_model`` decodes the mesh chunks into interleaved float vertices
(position/normal/texcoord) and triangle indices, binding each chunk to its
material by chunk name. The digest covers the assembled model, so the Python
oracle and the native core agree byte-for-byte.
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

MSHH_NAME = 6000
MSHH_MATERIAL = 6001
MSHH_BONE_PALETTE = 6255


class ModelError(ValueError):
    """Raised when a ``.mmh`` payload or a model assembly is malformed."""


@dataclass(frozen=True)
class ModelSubmesh:
    name: str
    material: str
    bone_palette: tuple[int, ...]

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "material": self.material,
            "bone_palette": list(self.bone_palette),
        }


@dataclass(frozen=True)
class ModelHierarchy:
    name: str
    mesh_name: str
    bone_count: int
    submeshes: tuple[ModelSubmesh, ...]
    digest: int

    def material_for(self, chunk_name: str) -> str | None:
        wanted = chunk_name.casefold()
        for submesh in self.submeshes:
            if submesh.name.casefold() == wanted:
                return submesh.material
        return None

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "mesh_name": self.mesh_name,
            "bone_count": self.bone_count,
            "submeshes": [submesh.to_dict() for submesh in self.submeshes],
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


@dataclass(frozen=True)
class RenderSubmesh:
    name: str
    material: str
    vertices: tuple[RenderVertex, ...]
    indices: tuple[int, ...]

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
                        [vertex.px, vertex.py, vertex.pz, vertex.nx, vertex.ny, vertex.nz, vertex.u, vertex.v]
                        for vertex in submesh.vertices
                    ],
                    "indices": list(submesh.indices),
                }
                for submesh in self.submeshes
            ],
            "digest": f"{self.digest:016x}",
        }


def _field(struct_value: Struct, label: int) -> object | None:
    value = struct_value.get(label)
    return None if value is None else value.value


def _require_string(struct_value: Struct, label: int, context: str) -> str:
    value = _field(struct_value, label)
    if not isinstance(value, str):
        raise ModelError(f"{context} is missing string field {label}")
    return value.rstrip("\x00")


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
        digest = _digest_text(digest, submesh.material)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(submesh.bone_palette)))
        for bone in submesh.bone_palette:
            digest = _fnv1a64_update(digest, struct.pack("<I", bone))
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
        submeshes.append(
            ModelSubmesh(
                name=_require_string(node, MSHH_NAME, "submesh"),
                material=_require_string(node, MSHH_MATERIAL, "submesh"),
                bone_palette=palette,
            )
        )

    hierarchy = ModelHierarchy(
        name=name,
        mesh_name=mesh_name,
        bone_count=bone_count,
        submeshes=tuple(submeshes),
        digest=0,
    )
    digest = _compute_hierarchy_digest(hierarchy)
    return ModelHierarchy(
        name=name,
        mesh_name=mesh_name,
        bone_count=bone_count,
        submeshes=tuple(submeshes),
        digest=digest,
    )


def read_mmh(path: str | Path, *, max_elements: int = 1_000_000) -> ModelHierarchy:
    return read_mmh_bytes(Path(path).read_bytes(), max_elements=max_elements)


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
    for index, element in enumerate(chunk.declaration):
        if element.usage == 0 and position_index is None:
            position_index = index
        elif element.usage == 3 and normal_index is None:
            normal_index = index
        elif element.usage == 5 and texcoord_index is None:
            texcoord_index = index

    vertices: list[RenderVertex] = []
    for raw in chunk.decode_vertices():
        px = py = pz = 0.0
        nx = ny = nz = 0.0
        u = v = 0.0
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
        vertices.append(RenderVertex(px=px, py=py, pz=pz, nx=nx, ny=ny, nz=nz, u=u, v=v))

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
        digest = _fnv1a64_update(digest, struct.pack("<I", submesh.vertex_count))
        for vertex in submesh.vertices:
            digest = _fnv1a64_update(
                digest,
                struct.pack(
                    "<8f",
                    vertex.px, vertex.py, vertex.pz,
                    vertex.nx, vertex.ny, vertex.nz,
                    vertex.u, vertex.v,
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
        material = hierarchy.material_for(chunk.name) or ""
        submeshes.append(_assemble_chunk(chunk, material))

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
