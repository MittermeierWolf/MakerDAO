import struct

import pytest

from dao_port.mesh import MeshError, read_msh_bytes


def _u32(value: int) -> bytes:
    return struct.pack("<I", value & 0xFFFFFFFF)


def _tag(value: str) -> bytes:
    return value.encode("ascii")[:4].ljust(4, b" ")


class _Builder:
    """Minimal GFF V4.0 writer used to build deterministic test payloads."""

    def __init__(self) -> None:
        self._templates: list[dict[str, object]] = []

    def add_template(self, label: str, size: int) -> int:
        self._templates.append({"label": label, "size": size, "fields": []})
        return len(self._templates) - 1

    def add_field(
        self, template: int, label: int, type_id: int, flags: int, offset: int
    ) -> None:
        fields = self._templates[template]["fields"]
        assert isinstance(fields, list)
        fields.append((label, type_id, flags, offset))

    def build(self, data: bytes) -> bytes:
        header_size = 0x1C
        template_size = 16
        field_size = 12
        fields_base = header_size + len(self._templates) * template_size
        field_count = sum(len(template["fields"]) for template in self._templates)  # type: ignore[arg-type]
        data_offset = (fields_base + field_count * field_size + 15) & ~15

        out = bytearray(data_offset + len(data))
        out[0:4] = b"GFF "
        out[4:8] = b"V4.0"
        out[8:12] = _tag("PC")
        out[12:16] = _tag("MESH")
        out[16:20] = _tag("V0.1")
        struct.pack_into("<I", out, 0x14, len(self._templates))
        struct.pack_into("<I", out, 0x18, data_offset)

        cursor = 0
        for index, template in enumerate(self._templates):
            base = header_size + index * template_size
            out[base : base + 4] = struct.pack(">I", int.from_bytes(_tag(template["label"]), "big"))  # type: ignore[arg-type]
            fields = template["fields"]
            assert isinstance(fields, list)
            struct.pack_into("<I", out, base + 4, len(fields))
            field_offset = 0xFFFFFFFF if not fields else fields_base + cursor * field_size
            struct.pack_into("<I", out, base + 8, field_offset)
            struct.pack_into("<I", out, base + 12, template["size"])  # type: ignore[arg-type]
            for label, type_id, flags, offset in fields:
                field_base = fields_base + cursor * field_size
                struct.pack_into("<I", out, field_base, label)
                struct.pack_into("<I", out, field_base + 4, (flags << 16) | type_id)
                struct.pack_into("<I", out, field_base + 8, offset)
                cursor += 1

        out[data_offset:] = data
        return bytes(out)


def _mesh_sample(*, index_width: int = 1) -> bytes:
    """One chunk with three half4 positions and three 16-bit indices."""

    builder = _Builder()
    root = builder.add_template("MESH", 0x20)
    chunk = builder.add_template("chnk", 0x60)
    bounds = builder.add_template("bnds", 0x30)
    declaration = builder.add_template("decl", 0x18)

    builder.add_field(root, 2, 14, 0, 0x00)
    builder.add_field(root, 8021, chunk, 0xE000, 0x04)
    builder.add_field(root, 8022, 0, 0x8000, 0x08)
    builder.add_field(root, 8023, 0, 0x8000, 0x0C)
    builder.add_field(root, 8032, 4, 0, 0x10)
    builder.add_field(root, 8033, 0, 0, 0x14)

    builder.add_field(chunk, 2, 14, 0, 0x00)
    builder.add_field(chunk, 8000, 4, 0, 0x04)
    builder.add_field(chunk, 8001, 4, 0, 0x08)
    builder.add_field(chunk, 8002, 4, 0, 0x0C)
    builder.add_field(chunk, 8006, 4, 0, 0x10)
    builder.add_field(chunk, 8008, 4, 0, 0x14)
    builder.add_field(chunk, 8009, 4, 0, 0x18)
    builder.add_field(chunk, 8020, bounds, 0x4000, 0x1C)
    builder.add_field(chunk, 8025, declaration, 0xC000, 0x4C)
    builder.add_field(chunk, 8034, 4, 0, 0x50)

    builder.add_field(bounds, 8017, 12, 0, 0x00)
    builder.add_field(bounds, 8018, 12, 0, 0x10)
    builder.add_field(bounds, 8019, 12, 0, 0x20)

    builder.add_field(declaration, 8026, 5, 0, 0x00)
    builder.add_field(declaration, 8027, 5, 0, 0x04)
    builder.add_field(declaration, 8028, 4, 0, 0x08)
    builder.add_field(declaration, 8029, 4, 0, 0x0C)
    builder.add_field(declaration, 8030, 4, 0, 0x10)
    builder.add_field(declaration, 8031, 4, 0, 0x14)

    data = bytearray(0x200)
    # Root struct: name pointer, chunk list, vertex list, index list.
    struct.pack_into("<I", data, 0x00, 0x180)
    struct.pack_into("<I", data, 0x04, 0x40)
    struct.pack_into("<I", data, 0x08, 0x140)
    struct.pack_into("<I", data, 0x0C, 0x160)
    # Chunk list -> one referenced chunk struct at 0x60.
    struct.pack_into("<I", data, 0x40, 1)
    struct.pack_into("<I", data, 0x44, 0x60)
    # Chunk struct.
    struct.pack_into("<I", data, 0x60, 0x1A0)  # chunk name
    struct.pack_into("<I", data, 0x64, 8)  # stride
    struct.pack_into("<I", data, 0x68, 3)  # vertex count
    struct.pack_into("<I", data, 0x6C, 3)  # index count
    struct.pack_into("<I", data, 0x70, 0)  # vertex offset
    struct.pack_into("<I", data, 0x74, 3)  # vertex count alt
    struct.pack_into("<I", data, 0x78, 0)  # index start
    # Bounds: min, max, sphere.
    struct.pack_into("<4f", data, 0x7C, 0.0, 0.0, 0.0, 1.0)
    struct.pack_into("<4f", data, 0x8C, 1.0, 1.0, 0.0, 1.0)
    struct.pack_into("<4f", data, 0x9C, 0.5, 0.5, 0.0, 0.70710678)
    # Declaration list: relative pointer to a count block at 0x100.
    struct.pack_into("<I", data, 0xAC, 0x100)
    struct.pack_into("<I", data, 0xB0, 1)  # index width (16 bit)
    struct.pack_into("<I", data, 0x100, 2)
    struct.pack_into("<i", data, 0x104, 0)  # stream
    struct.pack_into("<i", data, 0x108, 0)  # offset
    struct.pack_into("<I", data, 0x10C, 16)  # float16_4
    struct.pack_into("<I", data, 0x110, 0)  # position
    struct.pack_into("<I", data, 0x114, 0)  # method
    struct.pack_into("<I", data, 0x118, 0)  # usage index
    struct.pack_into("<i", data, 0x11C, -1)  # terminator
    struct.pack_into("<i", data, 0x120, 0)
    struct.pack_into("<I", data, 0x124, 0xFFFFFFFF)
    struct.pack_into("<I", data, 0x128, 0xFFFFFFFF)
    struct.pack_into("<I", data, 0x12C, 0)
    struct.pack_into("<I", data, 0x130, 0)
    # Vertex buffer: three half4 positions.
    struct.pack_into("<I", data, 0x140, 24)
    struct.pack_into("<4e", data, 0x144, 0.0, 0.0, 0.0, 1.0)
    struct.pack_into("<4e", data, 0x14C, 1.0, 0.0, 0.0, 1.0)
    struct.pack_into("<4e", data, 0x154, 0.0, 1.0, 0.0, 1.0)
    # Index buffer: byte count followed by three 16-bit indices.
    struct.pack_into("<I", data, 0x160, 6)
    struct.pack_into("<3H", data, 0x164, 0, 1, 2)
    # Strings.
    struct.pack_into("<I", data, 0x180, 5)
    data[0x184 : 0x184 + 10] = "test\x00".encode("utf-16-le")
    struct.pack_into("<I", data, 0x1A0, 6)
    data[0x1A4 : 0x1A4 + 12] = "chunk\x00".encode("utf-16-le")

    return builder.build(bytes(data))


def test_reads_single_chunk_mesh() -> None:
    mesh = read_msh_bytes(_mesh_sample())

    assert mesh.name == "test"
    assert len(mesh.chunks) == 1
    chunk = mesh.chunks[0]
    assert chunk.name == "chunk"
    assert chunk.vertex_stride == 8
    assert chunk.vertex_count == 3
    assert chunk.index_count == 3
    assert chunk.index_width == 1
    assert [(element.usage_name, element.type_name) for element in chunk.declaration] == [
        ("position", "float16_4")
    ]
    assert chunk.bounds is not None
    assert chunk.bounds.minimum == (0.0, 0.0, 0.0)
    assert chunk.bounds.maximum == (1.0, 1.0, 0.0)
    assert chunk.bounds.sphere_radius == pytest.approx(0.70710678, rel=1e-6)
    assert chunk.decode_vertices() == (
        ((0.0, 0.0, 0.0, 1.0),),
        ((1.0, 0.0, 0.0, 1.0),),
        ((0.0, 1.0, 0.0, 1.0),),
    )
    assert chunk.decode_indices() == (0, 1, 2)
    assert isinstance(mesh.digest, int)


def test_rejects_non_mesh_payload() -> None:
    payload = bytearray(_mesh_sample())
    payload[12:16] = _tag("CIF")

    with pytest.raises(MeshError, match="not a MESH payload"):
        read_msh_bytes(bytes(payload))


def test_rejects_truncated_vertex_buffer() -> None:
    payload = bytearray(_mesh_sample())
    # Clear the vertex count so the buffer cannot satisfy the chunk.
    struct.pack_into("<I", payload, len(payload) - 0x200 + 0x68, 9999)

    with pytest.raises(MeshError):
        read_msh_bytes(bytes(payload))
