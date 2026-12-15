import struct
from pathlib import Path

import pytest

from dao_port.physics_scene import (
    PhysicsSceneError,
    actors_to_dict,
    meshes_to_dict,
    read_physics_scene,
    summary,
)

_XML = b"""<NXUSTREAM2>
<NxuPhysicsCollection id="Static Physics" sdkVersion="272" nxuVersion="103">
  <NxTriangleMeshDesc id="TriangleMesh_0">
    <NxSimpleTriangleMesh>
      <points>0 0 0  1 0 0  1 1 0</points>
      <triangles>0 1 2</triangles>
    </NxSimpleTriangleMesh>
  </NxTriangleMeshDesc>
  <NxActorDesc id="Actor_0" name="prop.GOB" hasBody="false">
    <globalPose>1 0 0  0 1 0  0 0 1  10 20 30</globalPose>
    <NxTriangleMeshShapeDesc meshData="TriangleMesh_0">
      <NxShapeDesc name="mesh">
        <localPose>1 0 0  0 1 0  0 0 1  0 0 0</localPose>
        <group>5</group>
      </NxShapeDesc>
    </NxTriangleMeshShapeDesc>
    <NxBoxShapeDesc dimensions="1 2 3">
      <NxShapeDesc name="box">
        <localPose>1 0 0  0 1 0  0 0 1  0 0 0</localPose>
        <group>7</group>
        <skinWidth>0.050000001</skinWidth>
      </NxShapeDesc>
    </NxBoxShapeDesc>
  </NxActorDesc>
</NxuPhysicsCollection>
</NXUSTREAM2>"""


def _opf(tmp_path: Path, xml: bytes = _XML, trailing: bytes = b"") -> Path:
    total = 8 + len(xml) + len(trailing)
    path = tmp_path / "scene.opf"
    path.write_bytes(struct.pack("<II", total, len(xml)) + xml + trailing)
    return path


def test_reads_meshes_actors_and_shapes(tmp_path: Path) -> None:
    scene = read_physics_scene(_opf(tmp_path, trailing=b"\x00\x01\x02"))

    assert scene.collection_id == "Static Physics"
    assert scene.sdk_version == "272"
    assert scene.nxu_version == "103"
    assert len(scene.meshes) == 1
    assert scene.meshes[0].vertices == 3
    assert scene.meshes[0].triangles == 1
    assert scene.meshes[0].bounds_min == (0.0, 0.0, 0.0)
    assert scene.meshes[0].bounds_max == (1.0, 1.0, 0.0)
    assert len(scene.actors) == 1
    actor = scene.actors[0]
    assert actor.name == "prop.GOB"
    assert actor.has_body is False
    assert actor.global_pose == (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 10.0, 20.0, 30.0)
    assert [shape.kind for shape in actor.shapes] == ["triangle_mesh", "box"]
    assert actor.shapes[0].mesh_data == "TriangleMesh_0"
    assert actor.shapes[0].group == 5
    assert actor.shapes[1].dimensions == (1.0, 2.0, 3.0)
    assert actor.shapes[1].group == 7
    assert actor.shapes[1].skin_width == pytest.approx(0.05)
    assert actor.shapes[0].skin_width is None


def test_summary_counts_geometry_and_shapes(tmp_path: Path) -> None:
    scene = read_physics_scene(_opf(tmp_path))

    result = summary(scene)

    assert result["meshes"] == 1
    assert result["vertices"] == 3
    assert result["triangles"] == 1
    assert result["actors"] == 1
    assert result["shapes"] == {"triangle_mesh": 1, "box": 1}
    assert result["body_actors"] == 0
    assert result["named_actors"] == 1


def test_serializes_meshes_and_actors(tmp_path: Path) -> None:
    scene = read_physics_scene(_opf(tmp_path))

    meshes = meshes_to_dict(scene)
    actors = actors_to_dict(scene)

    assert meshes[0]["id"] == "TriangleMesh_0"
    assert meshes[0]["bounds_max"] == [1.0, 1.0, 0.0]
    assert actors[0]["name"] == "prop.GOB"
    assert actors[0]["shapes"][1]["dimensions"] == [1.0, 2.0, 3.0]


def test_rejects_size_mismatch(tmp_path: Path) -> None:
    path = tmp_path / "broken.opf"
    path.write_bytes(struct.pack("<II", 999, 0) + _XML)

    with pytest.raises(PhysicsSceneError, match="declared size"):
        read_physics_scene(path)


def test_rejects_missing_document(tmp_path: Path) -> None:
    path = tmp_path / "broken.opf"
    data = b"not xml"
    path.write_bytes(struct.pack("<II", 8 + len(data), len(data)) + data)

    with pytest.raises(PhysicsSceneError, match="NXUSTREAM2"):
        read_physics_scene(path)
