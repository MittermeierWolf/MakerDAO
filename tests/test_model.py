import struct

import pytest

from dao_port.gff4 import FieldValue, Struct
from dao_port.mesh import Mesh, MeshChunk, VertexElement
from dao_port.model import (
    ModelError,
    ModelHierarchy,
    ModelSubmesh,
    RenderModel,
    _collect_nodes,
    build_render_model,
    read_mmh_bytes,
    read_skin_data,
)


def _half(value: float) -> bytes:
    return struct.pack("<e", value)


def _render_chunk() -> MeshChunk:
    """One chunk with float16 position/texcoord/normal and three 16-bit indices."""
    position = VertexElement(
        usage=0, usage_name="position", type=16, type_name="float16_4",
        offset=0, stream=0, method=0, usage_index=0, components=4, storage=8,
        normalized=False,
    )
    texcoord = VertexElement(
        usage=5, usage_name="texcoord", type=15, type_name="float16_2",
        offset=8, stream=0, method=0, usage_index=0, components=2, storage=4,
        normalized=False,
    )
    normal = VertexElement(
        usage=3, usage_name="normal", type=16, type_name="float16_4",
        offset=12, stream=0, method=0, usage_index=0, components=4, storage=8,
        normalized=False,
    )
    vertex_data = (
        _half(0.0) + _half(0.0) + _half(0.0) + _half(1.0)  # position
        + _half(0.0) + _half(0.0)                           # uv
        + _half(0.0) + _half(0.0) + _half(1.0) + _half(0.0)  # normal
        + _half(1.0) + _half(0.0) + _half(0.0) + _half(1.0)
        + _half(1.0) + _half(0.0)
        + _half(0.0) + _half(0.0) + _half(1.0) + _half(0.0)
        + _half(0.0) + _half(1.0) + _half(0.0) + _half(1.0)
        + _half(0.0) + _half(1.0)
        + _half(0.0) + _half(0.0) + _half(1.0) + _half(0.0)
    )
    return MeshChunk(
        name="t0",
        vertex_stride=20,
        vertex_count=3,
        index_count=3,
        vertex_offset=0,
        index_start=0,
        vertex_count_alt=3,
        index_width=1,
        declaration=(position, texcoord, normal),
        bounds=None,
        vertex_data=vertex_data,
        index_data=struct.pack("<3H", 0, 1, 2),
    )


def _hierarchy(material: str = "Prop") -> ModelHierarchy:
    return ModelHierarchy(
        name="model.mmh",
        mesh_name="model.msh",
        bone_count=0,
        submeshes=(ModelSubmesh(name="t0", group="t0", material=material, suffix="", bone_palette=()),),
        digest=0,
    )


def test_build_render_model_decodes_vertices() -> None:
    mesh = Mesh(name="model", flags=0, flag_byte=0, vertex_data=b"",
                index_data=b"", chunks=(_render_chunk(),), digest=0)
    model = build_render_model(mesh, _hierarchy())

    assert isinstance(model, RenderModel)
    assert model.name == "model"
    assert model.vertex_count == 3
    assert model.triangle_count == 1
    assert len(model.submeshes) == 1
    submesh = model.submeshes[0]
    assert submesh.name == "t0"
    assert submesh.material == "Prop"
    assert submesh.indices == (0, 1, 2)

    v0, v1, v2 = submesh.vertices
    assert (v0.px, v0.py, v0.pz) == (0.0, 0.0, 0.0)
    assert (v1.px, v1.py, v1.pz) == (1.0, 0.0, 0.0)
    assert (v2.px, v2.py, v2.pz) == (0.0, 1.0, 0.0)
    assert (v0.nx, v0.ny, v0.nz) == (0.0, 0.0, 1.0)
    assert (v0.u, v0.v) == (0.0, 0.0)
    assert isinstance(model.digest, int)


def test_build_render_model_binds_material_by_chunk_name() -> None:
    mesh = Mesh(name="model", flags=0, flag_byte=0, vertex_data=b"",
                index_data=b"", chunks=(_render_chunk(),), digest=0)
    hierarchy = ModelHierarchy(
        name="model.mmh", mesh_name="model.msh", bone_count=0,
        submeshes=(ModelSubmesh(name="T0", group="", material="Diffuse.mat", suffix="", bone_palette=()),),
        digest=0,
    )
    model = build_render_model(mesh, hierarchy)
    assert model.submeshes[0].material == "Diffuse.mat"


def test_build_render_model_missing_material_is_empty() -> None:
    mesh = Mesh(name="model", flags=0, flag_byte=0, vertex_data=b"",
                index_data=b"", chunks=(_render_chunk(),), digest=0)
    hierarchy = ModelHierarchy(name="m", mesh_name="m.msh", bone_count=0,
                               submeshes=(), digest=0)
    model = build_render_model(mesh, hierarchy)
    assert model.submeshes[0].material == ""


def _minimal_mmh(*, file_type: str = "MMH ", version: str = "V0.1") -> bytes:
    """A minimal MMH with name/mesh_name/bone_count and no node tree."""
    def tag(s: str) -> bytes:
        return s.encode("ascii")[:4].ljust(4, b" ")

    header_size = 0x1C
    field_size = 12
    fields_base = header_size + 16  # one template
    data_offset = (fields_base + 3 * field_size + 15) & ~15

    name_text = "model.mmh\x00"
    mesh_text = "model.msh\x00"
    name_at = 0x10  # relative to data_offset
    mesh_at = 0x30  # relative to data_offset

    out = bytearray(data_offset + 0x80)
    out[0:4] = b"GFF "
    out[4:8] = b"V4.0"
    out[8:12] = tag("PC")
    out[12:16] = tag(file_type)
    out[16:20] = tag(version)
    struct.pack_into("<I", out, 0x14, 1)  # one template
    struct.pack_into("<I", out, 0x18, data_offset)

    # Template 0 (mdlh): 6000 string, 6005 string, 6256 uint32.
    out[header_size:header_size + 4] = struct.pack(">I", int.from_bytes(tag("mdlh"), "big"))
    struct.pack_into("<I", out, header_size + 4, 3)  # field count
    struct.pack_into("<I", out, header_size + 8, fields_base)
    struct.pack_into("<I", out, header_size + 12, 12)
    for i, (label, type_id, offset) in enumerate(((6000, 14, 0), (6005, 14, 4), (6256, 4, 8))):
        base = fields_base + i * field_size
        struct.pack_into("<I", out, base, label)
        struct.pack_into("<I", out, base + 4, type_id)  # flags<<16 | type
        struct.pack_into("<I", out, base + 8, offset)

    # Struct instance at data_offset: name pointer, mesh pointer, bone count.
    struct.pack_into("<I", out, data_offset, name_at)
    struct.pack_into("<I", out, data_offset + 4, mesh_at)
    struct.pack_into("<I", out, data_offset + 8, 0)
    # Strings live at data_offset + name_at / mesh_at.
    struct.pack_into("<I", out, data_offset + name_at, len(name_text))
    out[data_offset + name_at + 4 : data_offset + name_at + 4 + 2 * len(name_text)] = (
        name_text.encode("utf-16-le")
    )
    struct.pack_into("<I", out, data_offset + mesh_at, len(mesh_text))
    out[data_offset + mesh_at + 4 : data_offset + mesh_at + 4 + 2 * len(mesh_text)] = (
        mesh_text.encode("utf-16-le")
    )
    return bytes(out)


def test_reads_minimal_mmh() -> None:
    hierarchy = read_mmh_bytes(_minimal_mmh())
    assert hierarchy.name == "model.mmh"
    assert hierarchy.mesh_name == "model.msh"
    assert hierarchy.bone_count == 0
    assert hierarchy.submeshes == ()
    assert isinstance(hierarchy.digest, int)


def test_rejects_non_mmh() -> None:
    with pytest.raises(ModelError, match="not an MMH payload"):
        read_mmh_bytes(_minimal_mmh(file_type="CIF "))


def test_rejects_wrong_version() -> None:
    with pytest.raises(ModelError, match="unsupported MMH version"):
        read_mmh_bytes(_minimal_mmh(version="V9.9"))


def _skinned_chunk() -> MeshChunk:
    """One chunk with float16 position/texcoord/normal plus blend weights and indices."""
    position = VertexElement(usage=0, usage_name="position", type=16, type_name="float16_4",
                             offset=0, stream=0, method=0, usage_index=0, components=4, storage=8,
                             normalized=False)
    texcoord = VertexElement(usage=5, usage_name="texcoord", type=15, type_name="float16_2",
                             offset=8, stream=0, method=0, usage_index=0, components=2, storage=4,
                             normalized=False)
    normal = VertexElement(usage=3, usage_name="normal", type=16, type_name="float16_4",
                           offset=12, stream=0, method=0, usage_index=0, components=4, storage=8,
                           normalized=False)
    blend_weight = VertexElement(usage=1, usage_name="blend_weight", type=16, type_name="float16_4",
                                 offset=20, stream=0, method=0, usage_index=0, components=4, storage=8,
                                 normalized=False)
    blend_indices = VertexElement(usage=2, usage_name="blend_indices", type=7, type_name="short4",
                                  offset=28, stream=0, method=0, usage_index=0, components=4, storage=8,
                                  normalized=False)

    def vertex(pos, weight, indices):
        return (
            _half(pos[0]) + _half(pos[1]) + _half(pos[2]) + _half(1.0)   # position
            + _half(0.0) + _half(0.0)                                    # uv
            + _half(0.0) + _half(0.0) + _half(1.0) + _half(0.0)          # normal
            + _half(weight[0]) + _half(weight[1]) + _half(weight[2]) + _half(weight[3])
            + struct.pack("<4h", *indices)
        )

    vertex_data = (
        vertex((0.0, 0.0, 0.0), (1.0, 0.0, 0.0, 0.0), (0, 0, 0, 0))
        + vertex((1.0, 0.0, 0.0), (0.5, 0.5, 0.0, 0.0), (1, 2, 0, 0))
        + vertex((0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 0.0), (0, 0, 0, 0))
    )
    return MeshChunk(
        name="t0",
        vertex_stride=36,
        vertex_count=3,
        index_count=3,
        vertex_offset=0,
        index_start=0,
        vertex_count_alt=3,
        index_width=1,
        declaration=(position, texcoord, normal, blend_weight, blend_indices),
        bounds=None,
        vertex_data=vertex_data,
        index_data=struct.pack("<3H", 0, 1, 2),
    )


def test_reads_skin_data() -> None:
    mesh = Mesh(name="model", flags=0, flag_byte=0, vertex_data=b"",
                index_data=b"", chunks=(_skinned_chunk(),), digest=0)
    hierarchy = ModelHierarchy(
        name="model.mmh", mesh_name="model.msh", bone_count=3,
        submeshes=(ModelSubmesh(name="t0", group="t0", material="Mat", suffix="",
                                bone_palette=(9, 1, 2, 4, 8)),),
        digest=0,
    )
    skin = read_skin_data(mesh)
    assert len(skin.chunks) == 1
    assert skin.vertex_count == 3
    v0, v1, v2 = skin.chunks[0].vertices
    assert v0.weights == (1.0, 0.0, 0.0, 0.0)
    assert v0.indices == (0, 0, 0, 0)
    assert v1.weights == (0.5, 0.5, 0.0, 0.0)
    assert v1.indices == (1, 2, 0, 0)
    assert v2.weights == (0.0, 0.0, 0.0, 0.0)
    assert v2.indices == (0, 0, 0, 0)
    assert hierarchy.palette_for("t0") == (9, 1, 2, 4, 8)
    assert isinstance(skin.digest, int)


def _node_struct(name: str, bone: int, children: tuple["Struct", ...] = ()) -> Struct:
    child_fields = tuple(
        FieldValue(label=index, label_tag=None, type=65534, type_name="struct",
                   is_list=False, value=child)
        for index, child in enumerate(children)
    )
    children_struct = Struct(template_index=-1, label=0, label_tag=None, fields=child_fields)
    fields = (
        FieldValue(label=6000, label_tag=None, type=14, type_name="string",
                   is_list=False, value=name),
        FieldValue(label=6254, label_tag=None, type=5, type_name="sint32",
                   is_list=False, value=bone),
        FieldValue(label=6999, label_tag=None, type=65535, type_name="generic",
                   is_list=False, value=children_struct),
    )
    return Struct(template_index=33, label=0, label_tag="node", fields=fields)


def test_collects_skeleton_nodes_in_depth_first_order() -> None:
    c = _node_struct("C", 2)
    b = _node_struct("B", 1, children=(c,))
    a = _node_struct("A", -1, children=(b,))
    nodes = []
    _collect_nodes(a, -1, nodes)
    assert [(n.name, n.bone_index, n.parent_index) for n in nodes] == [
        ("A", -1, -1),
        ("B", 1, 0),
        ("C", 2, 1),
    ]
