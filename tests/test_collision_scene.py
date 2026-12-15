import struct
from array import array
from pathlib import Path

import pytest

from dao_port.collision_scene import (
    CollisionSceneError,
    build_triangle_soup,
    compose,
    read_collision_scene,
    summary,
    transform_points,
)

_XML = b"""<NXUSTREAM2>
<NxuPhysicsCollection id="Static Physics" sdkVersion="272" nxuVersion="103">
  <NxTriangleMeshDesc id="TriangleMesh_0">
    <NxSimpleTriangleMesh>
      <points>0 0 0  1 0 0  1 1 0  0 1 0</points>
      <triangles>0 1 2  0 2 3</triangles>
    </NxSimpleTriangleMesh>
  </NxTriangleMeshDesc>
  <NxActorDesc id="Actor_0" name="prop.GOB" hasBody="false">
    <globalPose>1 0 0  0 1 0  0 0 1  10 20 30</globalPose>
    <NxTriangleMeshShapeDesc meshData="TriangleMesh_0">
      <NxShapeDesc name="mesh">
        <localPose>1 0 0  0 1 0  0 0 1  0 0 5</localPose>
        <group>5</group>
      </NxShapeDesc>
    </NxTriangleMeshShapeDesc>
    <NxBoxShapeDesc dimensions="1 2 3">
      <NxShapeDesc name="box">
        <localPose>2 0 0  0 2 0  0 0 2  1 2 3</localPose>
        <group>7</group>
        <skinWidth>0.050000001</skinWidth>
      </NxShapeDesc>
    </NxBoxShapeDesc>
  </NxActorDesc>
</NxuPhysicsCollection>
</NXUSTREAM2>"""


def _opf(tmp_path: Path, xml: bytes = _XML, trailing: bytes = b"\x00\x01") -> Path:
    total = 8 + len(xml) + len(trailing)
    path = tmp_path / "scene.opf"
    path.write_bytes(struct.pack("<II", total, len(xml)) + xml + trailing)
    return path


def test_reads_mesh_instances_and_primitives(tmp_path: Path) -> None:
    scene = read_collision_scene(_opf(tmp_path))

    assert len(scene.meshes) == 1
    assert scene.meshes["TriangleMesh_0"].triangle_count == 2
    assert len(scene.actors) == 1
    actor = scene.actors[0]
    assert actor.name == "prop.GOB"
    assert actor.meshes[0].mesh_id == "TriangleMesh_0"
    assert actor.meshes[0].group == 5
    assert actor.meshes[0].pose[9:] == (10.0, 20.0, 35.0)
    assert len(actor.primitives) == 1
    assert actor.primitives[0].kind == "box"
    assert actor.primitives[0].group == 7
    assert actor.primitives[0].dimensions == (1.0, 2.0, 3.0)
    assert actor.primitives[0].pose[9:] == (11.0, 22.0, 33.0)
    assert actor.primitives[0].skin_width == pytest.approx(0.05)


def test_builds_world_space_triangle_soup(tmp_path: Path) -> None:
    soup = build_triangle_soup(read_collision_scene(_opf(tmp_path)))

    assert soup.triangle_count == 2
    assert list(soup.vertices) == [10.0, 20.0, 35.0, 11.0, 20.0, 35.0, 11.0, 21.0, 35.0, 10.0, 21.0, 35.0]
    assert list(soup.triangles) == [0, 1, 2, 0, 2, 3]
    assert list(soup.groups) == [5, 5]
    assert soup.bounds_min == (10.0, 20.0, 35.0)
    assert soup.bounds_max == (11.0, 21.0, 35.0)


def test_summary_reports_shapes_groups_and_bounds(tmp_path: Path) -> None:
    result = summary(read_collision_scene(_opf(tmp_path)))

    assert result["meshes"] == 1
    assert result["vertices"] == 4
    assert result["triangles"] == 2
    assert result["instanced_triangles"] == 2
    assert result["shapes"] == {"triangle_mesh": 1, "box": 1, "capsule": 0, "sphere": 0}
    assert result["groups"] == {"5": 1, "7": 1}
    assert result["missing_meshes"] == []
    assert result["soup"]["bounds_min"] == [10.0, 20.0, 35.0]


def test_compose_applies_rotation_before_translation() -> None:
    rotation = (0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)
    translation = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 1.0, 2.0, 3.0)

    result = compose(rotation, translation)

    assert result[9:] == (-2.0, 1.0, 3.0)
    points = transform_points(array("f", [1.0, 0.0, 0.0]), result)
    assert list(points) == pytest.approx([-2.0, 2.0, 3.0])


def test_missing_mesh_is_reported(tmp_path: Path) -> None:
    xml = _XML.replace(b'meshData="TriangleMesh_0"', b'meshData="Missing"')
    scene = read_collision_scene(_opf(tmp_path, xml))
    soup = build_triangle_soup(scene)

    assert summary(scene)["missing_meshes"] == ["Missing"]
    assert soup.triangle_count == 0
    assert soup.bounds_min is None


def test_triangle_limit_is_enforced(tmp_path: Path) -> None:
    path = _opf(tmp_path)

    with pytest.raises(CollisionSceneError, match="exceed the caller limit"):
        read_collision_scene(path, max_triangles=1)


def test_static_world_bits_separate_level_geometry_from_actors():
    from types import SimpleNamespace

    from dao_port.collision_scene import is_static_world

    # Measured masks: level meshes carry 0x20 or 0x10000, character shapes 0x2.
    assert is_static_world(SimpleNamespace(collision_mask=0x82002020))
    assert is_static_world(SimpleNamespace(collision_mask=0x80010000))
    assert not is_static_world(SimpleNamespace(collision_mask=0x81000002))
    assert not is_static_world(SimpleNamespace(collision_mask=0))


def _quad_soup(z: float):
    from array import array

    from dao_port.collision_scene import TriangleSoup

    vertices = array("f", [-1.0, -1.0, z, 1.0, -1.0, z, 1.0, 1.0, z, -1.0, 1.0, z])
    triangles = array("i", [0, 1, 2, 0, 2, 3])
    return TriangleSoup(vertices, triangles, array("i", [0, 0]), (-1.0, -1.0, z), (1.0, 1.0, z))


def test_height_at_finds_the_floor_under_a_point():
    from dao_port.collision_scene import height_at

    soup = _quad_soup(5.0)
    assert height_at(soup, 0.0, 0.0) == pytest.approx(5.0)
    assert height_at(soup, 0.9, -0.9) == pytest.approx(5.0)
    # Outside the quad there is no support at all.
    assert height_at(soup, 2.0, 0.0) is None


def test_height_at_picks_the_highest_surface_below_the_ceiling():
    from array import array

    from dao_port.collision_scene import TriangleSoup, height_at

    lower = _quad_soup(1.0)
    upper = _quad_soup(3.0)
    vertices = array("f", list(lower.vertices) + list(upper.vertices))
    triangles = array("i", list(lower.triangles) + [i + 4 for i in upper.triangles])
    soup = TriangleSoup(vertices, triangles, array("i", [0] * 4), (-1.0, -1.0, 1.0), (1.0, 1.0, 3.0))
    assert height_at(soup, 0.0, 0.0) == pytest.approx(3.0)
    # A ceiling below the upper slab leaves only the lower one.
    assert height_at(soup, 0.0, 0.0, ceiling=2.0) == pytest.approx(1.0)
