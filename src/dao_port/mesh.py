"""Read Dragon Age: Origins PC mesh payloads (``MESH V0.1``).

The shipped ``.msh`` resources are GFF V4.0 files. A mesh owns a vertex buffer
(``8022``) and an index buffer (``8023``) plus a list of chunks (``8021``).
Every chunk carries a Direct3D 9 vertex declaration (``8025``), the vertex
stride and element counts, and a bounding box/sphere (``8020``).

Facts implemented here were observed in the retail installation and are
recorded in ``docs/native/phase-18-mesh.md``. The reader never writes to the
input and never assumes a file extension: it validates the GFF type and
version.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, read_gff4_bytes

MESH_FILE_TYPE = "MESH"
MESH_TYPE_VERSION = "V0.1"

# Direct3D 9 declaration type identifiers. ``components`` is the number of
# logical components; ``storage`` is the size in bytes of the stored element.
# ``normalized`` scales integer components into [0, 1] or [-1, 1].
DECL_TYPES: dict[int, tuple[str, int, int, bool]] = {
    0: ("float1", 1, 4, False),
    1: ("float2", 2, 8, False),
    2: ("float3", 3, 12, False),
    3: ("float4", 4, 16, False),
    4: ("d3dcolor", 4, 4, False),
    5: ("ubyte4", 4, 4, False),
    6: ("short2", 2, 4, False),
    7: ("short4", 4, 8, False),
    8: ("ubyte4n", 4, 4, True),
    9: ("short2n", 2, 4, True),
    10: ("short4n", 4, 8, True),
    11: ("ushort2n", 2, 4, True),
    12: ("ushort4n", 4, 8, True),
    13: ("udec3", 3, 4, False),
    14: ("dec3n", 3, 4, True),
    15: ("float16_2", 2, 4, False),
    16: ("float16_4", 4, 8, False),
}

DECL_USAGES: dict[int, str] = {
    0: "position",
    1: "blend_weight",
    2: "blend_indices",
    3: "normal",
    4: "point_size",
    5: "texcoord",
    6: "tangent",
    7: "binormal",
    8: "tessfactor",
    9: "position_transformed",
    10: "color",
    11: "fog",
    12: "depth",
    13: "sample",
}

# GFF4 labels used by ``MESH V0.1``.
MESH_NAME = 2
MESH_CHUNKS = 8021
MESH_VERTEX_DATA = 8022
MESH_INDEX_DATA = 8023
MESH_FLAGS = 8032
MESH_FLAG_BYTE = 8033

CHUNK_NAME = 2
CHUNK_VERTEX_STRIDE = 8000
CHUNK_VERTEX_COUNT = 8001
CHUNK_INDEX_COUNT = 8002
CHUNK_VERTEX_OFFSET = 8006
CHUNK_VERTEX_COUNT_ALT = 8008
CHUNK_INDEX_START = 8009
CHUNK_STREAMS = 8011
CHUNK_BOUNDS = 8020
CHUNK_DECLARATION = 8025
CHUNK_INDEX_WIDTH = 8034

BOUNDS_MIN = 8017
BOUNDS_MAX = 8018
BOUNDS_SPHERE = 8019

DECL_STREAM = 8026
DECL_OFFSET = 8027
DECL_TYPE = 8028
DECL_USAGE = 8029
DECL_METHOD = 8030
DECL_USAGE_INDEX = 8031

NO_OFFSET = 0xFFFFFFFF


class MeshError(ValueError):
    """Raised when a ``.msh`` payload violates the observed structure."""


@dataclass(frozen=True)
class VertexElement:
    """One entry of a Direct3D 9 vertex declaration."""

    usage: int
    usage_name: str
    type: int
    type_name: str
    offset: int
    stream: int
    method: int
    usage_index: int
    components: int
    storage: int
    normalized: bool

    def to_dict(self) -> dict[str, object]:
        return {
            "usage": self.usage,
            "usage_name": self.usage_name,
            "type": self.type,
            "type_name": self.type_name,
            "offset": self.offset,
            "stream": self.stream,
            "method": self.method,
            "usage_index": self.usage_index,
            "components": self.components,
            "storage": self.storage,
            "normalized": self.normalized,
        }


@dataclass(frozen=True)
class MeshBounds:
    minimum: tuple[float, float, float]
    maximum: tuple[float, float, float]
    sphere_center: tuple[float, float, float]
    sphere_radius: float

    def to_dict(self) -> dict[str, object]:
        return {
            "minimum": list(self.minimum),
            "maximum": list(self.maximum),
            "sphere_center": list(self.sphere_center),
            "sphere_radius": self.sphere_radius,
        }


@dataclass(frozen=True)
class MeshChunk:
    name: str
    vertex_stride: int
    vertex_count: int
    index_count: int
    vertex_offset: int
    index_start: int
    vertex_count_alt: int
    index_width: int
    declaration: tuple[VertexElement, ...]
    bounds: MeshBounds | None
    vertex_data: bytes
    index_data: bytes

    def vertex_slice(self) -> bytes:
        start = self.vertex_offset
        return self.vertex_data[start : start + self.vertex_stride * self.vertex_count]

    def index_slice(self) -> bytes:
        # ``index_start`` is an index element offset (always zero in shipped
        # files); the index width is taken from ``8034`` (1 -> 16 bit).
        width = 2 if self.index_width == 1 else 4
        start = self.index_start * width
        return self.index_data[start : start + width * self.index_count]

    def decode_vertices(self) -> tuple[tuple[object, ...], ...]:
        raw = self.vertex_slice()
        expected = self.vertex_stride * self.vertex_count
        if len(raw) != expected:
            raise MeshError(
                f"chunk {self.name!r} vertex buffer has {len(raw)} bytes, expected {expected}"
            )
        vertices: list[tuple[object, ...]] = []
        for index in range(self.vertex_count):
            base = index * self.vertex_stride
            vertices.append(
                tuple(
                    _decode_element(raw, base + element.offset, element)
                    for element in self.declaration
                )
            )
        return tuple(vertices)

    def decode_indices(self) -> tuple[int, ...]:
        raw = self.index_slice()
        width = 2 if self.index_width == 1 else 4
        expected = width * self.index_count
        if len(raw) != expected:
            raise MeshError(
                f"chunk {self.name!r} index buffer has {len(raw)} bytes, expected {expected}"
            )
        code = "H" if width == 2 else "I"
        return struct.unpack(f"<{self.index_count}{code}", raw)

    def to_dict(self, *, include_vertices: bool = False) -> dict[str, object]:
        result: dict[str, object] = {
            "name": self.name,
            "vertex_stride": self.vertex_stride,
            "vertex_count": self.vertex_count,
            "index_count": self.index_count,
            "vertex_offset": self.vertex_offset,
            "index_start": self.index_start,
            "vertex_count_alt": self.vertex_count_alt,
            "index_width": self.index_width,
            "declaration": [element.to_dict() for element in self.declaration],
            "bounds": self.bounds.to_dict() if self.bounds is not None else None,
        }
        if include_vertices:
            result["vertices"] = [list(vertex) for vertex in self.decode_vertices()]
            result["indices"] = list(self.decode_indices())
        return result


@dataclass(frozen=True)
class Mesh:
    name: str
    chunks: tuple[MeshChunk, ...]
    flags: int
    flag_byte: int
    vertex_data: bytes
    index_data: bytes
    digest: int

    def to_dict(self, *, include_vertices: bool = False) -> dict[str, object]:
        return {
            "name": self.name,
            "flags": self.flags,
            "flag_byte": self.flag_byte,
            "vertex_data_size": len(self.vertex_data),
            "index_data_size": len(self.index_data),
            "chunks": [chunk.to_dict(include_vertices=include_vertices) for chunk in self.chunks],
            "digest": f"{self.digest:016x}",
        }


def _field(struct_value: Struct, label: int) -> object | None:
    value = struct_value.get(label)
    return None if value is None else value.value


def _require_int(struct_value: Struct, label: int, context: str) -> int:
    value = _field(struct_value, label)
    if not isinstance(value, int):
        raise MeshError(f"{context} is missing integer field {label}")
    return value


def _require_string(struct_value: Struct, label: int, context: str) -> str:
    value = _field(struct_value, label)
    if not isinstance(value, str):
        raise MeshError(f"{context} is missing string field {label}")
    return value.rstrip("\x00")


def _vector4(struct_value: Struct, label: int, context: str) -> tuple[float, float, float, float]:
    value = _field(struct_value, label)
    if not isinstance(value, list) or len(value) != 4:
        raise MeshError(f"{context} is missing vector4 field {label}")
    return (float(value[0]), float(value[1]), float(value[2]), float(value[3]))


def _decode_declaration(chunk: Struct, context: str) -> tuple[VertexElement, ...]:
    raw = _field(chunk, CHUNK_DECLARATION)
    if not isinstance(raw, list):
        raise MeshError(f"{context} has no vertex declaration")
    elements: list[VertexElement] = []
    for entry in raw:
        if not isinstance(entry, Struct):
            raise MeshError(f"{context} has a non-struct declaration entry")
        type_id = _require_int(entry, DECL_TYPE, context)
        if type_id == NO_OFFSET:
            continue
        usage = _require_int(entry, DECL_USAGE, context)
        descriptor = DECL_TYPES.get(type_id)
        if descriptor is None:
            raise MeshError(f"{context} uses unsupported declaration type {type_id}")
        type_name, components, storage, normalized = descriptor
        elements.append(
            VertexElement(
                usage=usage,
                usage_name=DECL_USAGES.get(usage, f"usage_{usage}"),
                type=type_id,
                type_name=type_name,
                offset=_require_int(entry, DECL_OFFSET, context),
                stream=_require_int(entry, DECL_STREAM, context),
                method=_require_int(entry, DECL_METHOD, context),
                usage_index=_require_int(entry, DECL_USAGE_INDEX, context),
                components=components,
                storage=storage,
                normalized=normalized,
            )
        )
    if not elements:
        raise MeshError(f"{context} has an empty vertex declaration")
    return tuple(elements)


def _decode_bounds(chunk: Struct, context: str) -> MeshBounds | None:
    raw = _field(chunk, CHUNK_BOUNDS)
    if not isinstance(raw, Struct):
        return None
    minimum = _vector4(raw, BOUNDS_MIN, context)
    maximum = _vector4(raw, BOUNDS_MAX, context)
    sphere = _vector4(raw, BOUNDS_SPHERE, context)
    return MeshBounds(
        minimum=(minimum[0], minimum[1], minimum[2]),
        maximum=(maximum[0], maximum[1], maximum[2]),
        sphere_center=(sphere[0], sphere[1], sphere[2]),
        sphere_radius=sphere[3],
    )


def _decode_element(raw: bytes, offset: int, element: VertexElement) -> object:
    """Decode one vertex component tuple from ``raw`` at ``offset``."""

    if offset + element.storage > len(raw):
        raise MeshError(f"vertex element {element.usage_name} exceeds the vertex buffer")
    type_id = element.type
    if type_id == 4:  # D3DCOLOR: packed 0xAARRGGBB, stored little-endian as BGRA
        (packed,) = struct.unpack_from("<I", raw, offset)
        return (
            (packed >> 16) & 0xFF,
            (packed >> 8) & 0xFF,
            packed & 0xFF,
            (packed >> 24) & 0xFF,
        )
    if type_id in (0, 1, 2, 3):
        return struct.unpack_from(f"<{element.components}f", raw, offset)
    if type_id in (15, 16):
        return struct.unpack_from(f"<{element.components}e", raw, offset)
    if type_id in (5, 8):
        values = struct.unpack_from(f"<{element.components}B", raw, offset)
        return tuple(value / 255.0 for value in values) if element.normalized else values
    if type_id in (6, 7, 9, 10):
        values = struct.unpack_from(f"<{element.components}h", raw, offset)
        return tuple(value / 32767.0 for value in values) if element.normalized else values
    if type_id in (11, 12):
        values = struct.unpack_from(f"<{element.components}H", raw, offset)
        return tuple(value / 65535.0 for value in values) if element.normalized else values
    if type_id in (13, 14):
        (packed,) = struct.unpack_from("<I", raw, offset)
        if type_id == 13:
            return (packed & 0x3FF, (packed >> 10) & 0x3FF, (packed >> 20) & 0x3FF)
        signed = [(packed >> shift) & 0x3FF for shift in (0, 10, 20)]
        return tuple((value - 1024) / 511.0 if value >= 512 else value / 511.0 for value in signed)
    raise MeshError(f"unsupported declaration type {type_id}")


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest ^= byte
        digest = (digest * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _digest_text(digest: int, text: str) -> int:
    encoded = text.encode("utf-8")
    digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
    return _fnv1a64_update(digest, encoded)


def _compute_digest(mesh_name: str, chunks: tuple[MeshChunk, ...], flags: int, flag_byte: int) -> int:
    digest = 0xCBF29CE484222325
    digest = _digest_text(digest, mesh_name)
    digest = _fnv1a64_update(digest, struct.pack("<I", flags))
    digest = _fnv1a64_update(digest, struct.pack("<B", flag_byte))
    digest = _fnv1a64_update(digest, struct.pack("<I", len(chunks)))
    for chunk in chunks:
        digest = _digest_text(digest, chunk.name)
        digest = _fnv1a64_update(
            digest,
            struct.pack(
                "<IIIIII",
                chunk.vertex_stride,
                chunk.vertex_count,
                chunk.index_count,
                chunk.vertex_offset,
                chunk.index_start,
                chunk.index_width,
            ),
        )
        digest = _fnv1a64_update(digest, struct.pack("<I", len(chunk.declaration)))
        for element in chunk.declaration:
            digest = _fnv1a64_update(
                digest,
                struct.pack(
                    "<IIIIIII",
                    element.usage,
                    element.type,
                    element.offset,
                    element.stream,
                    element.method,
                    element.usage_index,
                    element.components,
                ),
            )
        if chunk.bounds is None:
            digest = _fnv1a64_update(digest, b"\x00")
        else:
            digest = _fnv1a64_update(digest, b"\x01")
            digest = _fnv1a64_update(
                digest,
                struct.pack(
                    "<10f",
                    *chunk.bounds.minimum,
                    *chunk.bounds.maximum,
                    *chunk.bounds.sphere_center,
                    chunk.bounds.sphere_radius,
                ),
            )
        vertex = chunk.vertex_slice()
        index = chunk.index_slice()
        digest = _fnv1a64_update(digest, struct.pack("<I", len(vertex)))
        digest = _fnv1a64_update(digest, vertex)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(index)))
        digest = _fnv1a64_update(digest, index)
    return digest


def read_msh_bytes(data: bytes, *, max_elements: int = 10_000_000) -> Mesh:
    """Read one in-memory ``.msh`` payload."""

    try:
        document = read_gff4_bytes(data, max_elements)
    except GFF4Error as error:
        raise MeshError(f"not a readable MESH payload: {error}") from error
    header = document.header
    if header.file_type.strip() != MESH_FILE_TYPE:
        raise MeshError(f"not a MESH payload: {header.file_type!r}")
    if header.type_version != MESH_TYPE_VERSION:
        raise MeshError(f"unsupported MESH version: {header.type_version!r}")

    top = document.top_level
    name = _require_string(top, MESH_NAME, "mesh")
    vertex_data = _field(top, MESH_VERTEX_DATA)
    index_data = _field(top, MESH_INDEX_DATA)
    if not isinstance(vertex_data, list):
        raise MeshError("mesh has no vertex buffer")
    if not isinstance(index_data, list):
        raise MeshError("mesh has no index buffer")
    vertex_bytes = bytes(vertex_data)
    index_bytes = bytes(index_data)
    flags = _field(top, MESH_FLAGS)
    flag_byte = _field(top, MESH_FLAG_BYTE)
    flags = flags if isinstance(flags, int) else 0
    flag_byte = flag_byte if isinstance(flag_byte, int) else 0

    raw_chunks = _field(top, MESH_CHUNKS)
    if not isinstance(raw_chunks, list):
        raise MeshError("mesh has no chunk list")
    chunks: list[MeshChunk] = []
    for index, raw_chunk in enumerate(raw_chunks):
        if not isinstance(raw_chunk, Struct):
            raise MeshError(f"mesh chunk {index} is not a struct")
        context = f"mesh chunk {index}"
        chunk = MeshChunk(
            name=_require_string(raw_chunk, CHUNK_NAME, context),
            vertex_stride=_require_int(raw_chunk, CHUNK_VERTEX_STRIDE, context),
            vertex_count=_require_int(raw_chunk, CHUNK_VERTEX_COUNT, context),
            index_count=_require_int(raw_chunk, CHUNK_INDEX_COUNT, context),
            vertex_offset=_require_int(raw_chunk, CHUNK_VERTEX_OFFSET, context),
            index_start=_require_int(raw_chunk, CHUNK_INDEX_START, context),
            vertex_count_alt=_require_int(raw_chunk, CHUNK_VERTEX_COUNT_ALT, context),
            index_width=_require_int(raw_chunk, CHUNK_INDEX_WIDTH, context),
            declaration=_decode_declaration(raw_chunk, context),
            bounds=_decode_bounds(raw_chunk, context),
            vertex_data=vertex_bytes,
            index_data=index_bytes,
        )
        if chunk.vertex_stride <= 0:
            raise MeshError(f"{context} has a non-positive vertex stride")
        if chunk.index_width not in (1, 2):
            raise MeshError(f"{context} has an unsupported index width {chunk.index_width}")
        required_vertex = chunk.vertex_offset + chunk.vertex_stride * chunk.vertex_count
        if required_vertex > len(vertex_bytes):
            raise MeshError(
                f"{context} needs {required_vertex} vertex bytes but the buffer has {len(vertex_bytes)}"
            )
        width = 2 if chunk.index_width == 1 else 4
        required_index = (chunk.index_start + chunk.index_count) * width
        if required_index > len(index_bytes):
            raise MeshError(
                f"{context} needs {required_index} index bytes but the buffer has {len(index_bytes)}"
            )
        chunks.append(chunk)

    return Mesh(
        name=name,
        chunks=tuple(chunks),
        flags=flags,
        flag_byte=flag_byte,
        vertex_data=vertex_bytes,
        index_data=index_bytes,
        digest=_compute_digest(name, tuple(chunks), flags, flag_byte),
    )


def read_msh(path: str | Path, *, max_elements: int = 10_000_000) -> Mesh:
    return read_msh_bytes(Path(path).read_bytes(), max_elements=max_elements)


def to_dict(mesh: Mesh, *, include_vertices: bool = False) -> dict[str, object]:
    return mesh.to_dict(include_vertices=include_vertices)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a MESH V0.1 payload")
    parser.add_argument("path", type=Path, help="path to a .msh file")
    parser.add_argument("--vertices", action="store_true", help="include decoded vertices and indices")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    mesh = read_msh(args.path)
    indent = 2 if args.pretty else None
    print(json.dumps(mesh.to_dict(include_vertices=args.vertices), indent=indent, sort_keys=False))
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
