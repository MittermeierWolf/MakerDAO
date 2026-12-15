import struct
from array import array

import pytest

from dao_port.gff4 import read_gff4_selected_bytes
from dao_port.phy_scene import (
    PhyMesh,
    PhyScene,
    PhySceneError,
    PhyShape,
    index_code,
    parse_mesh_blob,
    read_phy_bytes,
    summary,
    to_dict,
)


def _u32(value: int) -> bytes:
    return struct.pack("<I", value & 0xFFFFFFFF)


def _tag(value: str) -> bytes:
    return value.encode("ascii")[:4].ljust(4, b" ")


def _mesh_blob(
    points: list[tuple[float, float, float]],
    triangles: list[tuple[int, int, int]],
    *,
    flags: int = 18,
    scale: float = 0.001,
) -> bytes:
    """Build one PhysX ``NXS``/``MESH`` chunk with packed vertices."""

    header = (
        b"NXS\x01"
        + b"MESH"
        + _u32(1)
        + _u32(flags)
        + struct.pack("<f", scale)
        + _u32(2)
        + struct.pack("<f", -5000.0)
        + _u32(len(points))
        + _u32(len(triangles))
    )
    vertices = b"".join(struct.pack("<3f", *point) for point in points)
    code = index_code(len(points))
    flat = [index for triangle in triangles for index in triangle]
    return header + vertices + array(code, flat).tobytes()


def test_parse_mesh_blob_reads_vertices_and_triangles() -> None:
    blob = _mesh_blob([(0, 0, 0), (1, 0, 0), (1, 1, 0)], [(0, 1, 2)])

    mesh = parse_mesh_blob(blob)

    assert isinstance(mesh, PhyMesh)
    assert mesh.vertex_count == 3
    assert mesh.triangle_count == 1
    assert list(mesh.vertices) == [0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 1.0, 0.0]
    assert list(mesh.triangles) == [0, 1, 2]
    assert mesh.flags == 18
    assert mesh.scale == pytest.approx(0.001)


@pytest.mark.parametrize("vertex_count,code", [(255, "B"), (256, "B"), (257, "H"), (65536, "H"), (65537, "I")])
def test_index_width_grows_at_256_and_65536(vertex_count: int, code: str) -> None:
    assert index_code(vertex_count) == code


def test_parse_mesh_blob_accepts_threshold_vertex_counts() -> None:
    points = [(float(index), 0.0, 0.0) for index in range(256)]
    blob = _mesh_blob(points, [(0, 1, 255)])

    mesh = parse_mesh_blob(blob)

    assert mesh.vertex_count == 256
    assert list(mesh.triangles) == [0, 1, 255]


def test_parse_mesh_blob_rejects_bad_signature_and_short_header() -> None:
    with pytest.raises(PhySceneError, match="shorter"):
        parse_mesh_blob(b"NXS\x01")
    with pytest.raises(PhySceneError, match="signature"):
        parse_mesh_blob(b"XYZ\x01" + b"\x00" * 40)
    with pytest.raises(PhySceneError, match="chunk"):
        parse_mesh_blob(b"NXS\x01NOPE" + b"\x00" * 40)


def test_parse_mesh_blob_rejects_truncated_and_out_of_range_indexes() -> None:
    blob = _mesh_blob([(0, 0, 0), (1, 0, 0), (1, 1, 0)], [(0, 1, 2)])

    with pytest.raises(PhySceneError, match="needs"):
        parse_mesh_blob(blob[:-1])

    broken = blob[:36] + blob[36:-2] + struct.pack("<H", 9)
    with pytest.raises(PhySceneError, match="outside"):
        parse_mesh_blob(broken)


def _phy_payload(blob: bytes, shape_position=(1.5, -2.5, 3.5)) -> bytes:
    """Build a minimal ``PHY V0.1`` payload with one mesh shape.

    The shapes are reached through nested ``generic`` fields, so the payload
    also covers skip propagation through generic structs: the ``6077`` blob is
    skipped while the enclosing ``mshs`` struct is decoded.
    """

    data_offset = 0x400
    template_count = 3

    def _template(label: str, count: int, offset: int, size: int) -> bytes:
        return struct.pack(">I", int.from_bytes(_tag(label), "big")) + _u32(count) + _u32(offset) + _u32(size)

    header = (
        b"GFF "
        + b"V4.0"
        + _tag("PC")
        + _tag("PHY")
        + _tag("V0.1")
        + _u32(template_count)
        + _u32(data_offset)
    )

    # 0: mdlh (name, children), 1: shap (kind, rotation, position, children),
    # 2: mshs (scale, blob).
    fields_offset = 0x1C + 16 * template_count
    templates = (
        _template("mdlh", 2, fields_offset, 8)
        + _template("shap", 4, fields_offset + 24, 0x28)
        + _template("mshs", 2, fields_offset + 72, 8)
    )
    fields = b"".join(
        [
            _u32(6000) + _u32(14) + _u32(0x00),
            _u32(6999) + _u32((0x8000 | 0x2000) << 16 | 65535) + _u32(0x04),
            _u32(6058) + _u32(4) + _u32(0x00),
            _u32(6060) + _u32(13) + _u32(0x04),
            _u32(6061) + _u32(12) + _u32(0x14),
            _u32(6999) + _u32((0x8000 | 0x2000) << 16 | 65535) + _u32(0x24),
            _u32(6076) + _u32(8) + _u32(0x00),
            _u32(6077) + _u32(0x8000 << 16 | 0) + _u32(0x04),
        ]
    )

    data = bytearray(data_offset + 0x700)
    struct.pack_into("<I", data, data_offset + 0x00, 0x0C0)  # name string
    struct.pack_into("<I", data, data_offset + 0x04, 0x0D0)  # children list
    struct.pack_into("<I", data, data_offset + 0x0C0, 5)
    data[data_offset + 0x0C4 : data_offset + 0x0CE] = "phys\x00".encode("utf-16-le")

    # Shap: generic list with one referenced struct element (template 1).
    struct.pack_into("<I", data, data_offset + 0x0D0, 1)
    struct.pack_into("<I", data, data_offset + 0x0D4, 0x4000 << 16 | 1)
    struct.pack_into("<I", data, data_offset + 0x0D8, 0x100)

    struct.pack_into("<I", data, data_offset + 0x100, 5)
    struct.pack_into("<4f", data, data_offset + 0x104, 0.0, 0.0, 0.0, 1.0)
    struct.pack_into("<4f", data, data_offset + 0x114, *shape_position, 1.0)
    struct.pack_into("<I", data, data_offset + 0x124, 0x140)  # shape children

    # mshs nested in the shape.
    struct.pack_into("<I", data, data_offset + 0x140, 1)
    struct.pack_into("<I", data, data_offset + 0x144, 0x4000 << 16 | 2)
    struct.pack_into("<I", data, data_offset + 0x148, 0x160)

    struct.pack_into("<f", data, data_offset + 0x160, 0.001)
    struct.pack_into("<I", data, data_offset + 0x164, 0x190)  # inline list block
    struct.pack_into("<I", data, data_offset + 0x190, len(blob))
    data[data_offset + 0x194 : data_offset + 0x194 + len(blob)] = blob

    return header + templates + fields + bytes(data_offset - (0x1C + 16 * template_count + len(fields))) + bytes(
        data[data_offset:]
    )


def test_read_phy_bytes_reads_shapes_and_skips_mesh_blob() -> None:
    blob = _mesh_blob([(0, 0, 0), (1, 0, 0), (1, 1, 0)], [(0, 1, 2)])
    payload = _phy_payload(blob)

    # The skipped blob holds a byte list that would decode as millions of
    # scalar elements if ``skip`` did not propagate through the generics.
    document = read_gff4_selected_bytes(payload, skip=frozenset({6077}))
    assert document.header.file_type == "PHY "

    scene = read_phy_bytes(payload, "phys.phy")

    assert scene.name == "phys"
    assert scene.entry == "phys.phy"
    assert len(scene.shapes) == 1
    shape = scene.shapes[0]
    assert shape.kind == "mesh"
    assert shape.position == (1.5, -2.5, 3.5)
    assert shape.rotation == (0.0, 0.0, 0.0, 1.0)
    assert shape.bone == ""
    assert shape.mesh is not None
    assert shape.mesh.triangle_count == 1
    assert scene.triangle_count == 1
    assert scene.vertex_count == 3


def test_read_phy_bytes_rejects_other_file_types() -> None:
    payload = bytearray(_phy_payload(_mesh_blob([(0, 0, 0)], [])))
    payload[12:16] = _tag("CIF")

    with pytest.raises(PhySceneError, match="not a PHY payload"):
        read_phy_bytes(bytes(payload))


def _shape(kind: str, **overrides: object) -> PhyShape:
    values: dict[str, object] = {
        "kind": kind,
        "name": "",
        "rotation": None,
        "position": None,
        "parameter": None,
        "radius": None,
        "height": None,
        "dimensions": None,
        "mesh": None,
    }
    values.update(overrides)
    return PhyShape(**values)  # type: ignore[arg-type]


def test_summary_and_to_dict_report_shapes() -> None:
    mesh = PhyMesh(vertices=array("f", [0, 0, 0, 1, 2, 3]), triangles=array("I", [0, 1, 0]), flags=8, scale=0.001)
    scene = PhyScene(
        name="room",
        entry="room.phy",
        shapes=(
            _shape("mesh", position=(1.0, 2.0, 3.0), mesh=mesh),
            _shape("box", dimensions=(1.0, 2.0, 3.0)),
            _shape("capsule", radius=0.5, height=2.0),
        ),
    )

    assert summary(scene) == {
        "name": "room",
        "entry": "room.phy",
        "shapes": 3,
        "kinds": {"sphere": 0, "box": 1, "capsule": 1, "mesh": 1},
        "meshes": 1,
        "vertices": 2,
        "triangles": 1,
    }

    payload = to_dict(scene, include_meshes=True)
    first, second, third = payload["shape_list"]
    assert first["bounds_min"] == [0.0, 0.0, 0.0]
    assert first["bounds_max"] == [1.0, 2.0, 3.0]
    assert first["mesh_flags"] == 8
    assert second["dimensions"] == [1.0, 2.0, 3.0]
    assert third["radius"] == 0.5


def test_collision_mask_assembles_the_engine_bits():
    from dao_port.phy_scene import _collision_mask

    # No bits set at all: zero, and no high bit added.
    assert _collision_mask({}) == 0
    # Bit 0x2 from 6066, 0x1000000 from 6070; the high bit is added because the
    # mask is non-zero.
    mask = _collision_mask({6066: 1, 6070: 1})
    assert mask == 0x81000002
    # 6063 makes every bit set; the high bit is then already included.
    assert _collision_mask({6063: 1}) == 0xFFFFFFFF
    # A non-fadeable shape with bit 0x20 also gains the 0x2000 bit.
    assert _collision_mask({6069: 1, 6252: 0}) == 0x80002020
    # A fadeable one does not.
    assert _collision_mask({6069: 1, 6252: 1}) == 0x80000020
