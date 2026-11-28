import math
from array import array
from pathlib import Path

import pytest

from dao_port.model_collision import (
    ModelCollisionError,
    place_scene,
    read_model_collision,
    pose_from,
    quaternion_matrix,
    room_model_pose,
    shape_pose,
    to_dict,
)
from dao_port.phy_scene import PhyMesh, PhyScene, PhyShape
from dao_port.room_layout import RoomLayout, RoomModel


def _quat_z(degrees: float) -> tuple[float, float, float, float]:
    half = math.radians(degrees) / 2.0
    return (0.0, 0.0, math.sin(half), math.cos(half))


def test_quaternion_matrix_is_row_major_xyzw() -> None:
    assert quaternion_matrix(None) == (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    rotation = quaternion_matrix(_quat_z(90.0))
    assert rotation == pytest.approx((0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0), abs=1e-6)


def test_pose_from_applies_translation_and_uniform_scale() -> None:
    pose = pose_from((1.0, 2.0, 3.0), _quat_z(90.0), 2.0)

    assert pose[9:] == (1.0, 2.0, 3.0)
    assert pose[:9] == pytest.approx((0.0, -2.0, 0.0, 2.0, 0.0, 0.0, 0.0, 0.0, 2.0), abs=1e-6)


def _room(position=(0.0, 0.0, 0.0), orientation=(0.0, 0.0, 0.0, 1.0)) -> RoomLayout:
    return RoomLayout(
        container=Path("area.rim"),
        entry="room.rml",
        position=position,
        orientation=orientation,
        models=(),
        fog=None,  # type: ignore[arg-type]
        scatter_prototype="",
        scatter_msi_data="",
    )


def _model(
    position=(0.0, 0.0, 0.0),
    orientation=(0.0, 0.0, 0.0, 1.0),
    scale: float | None = 1.0,
) -> RoomModel:
    return RoomModel(
        model_id=1,
        name="prop",
        file="prop_0",
        scale=scale,
        position=position,
        orientation=orientation,
        bounds_center=None,
        bounds_radius=None,
        instance_id="",
        default_animation="",
        blend_tree="",
    )


def test_room_model_pose_composes_room_then_model() -> None:
    pose = room_model_pose(
        _room((100.0, 0.0, 0.0), _quat_z(90.0)),
        _model((10.0, 0.0, 0.0), _quat_z(0.0), 1.0),
    )

    # The room rotation moves the model offset (10, 0, 0) to (0, 10, 0).
    assert pose[9:] == pytest.approx((100.0, 10.0, 0.0), abs=1e-5)
    assert pose[:9] == pytest.approx((0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0), abs=1e-6)


def test_room_model_pose_multiplies_the_model_scale() -> None:
    pose = room_model_pose(_room(), _model(scale=2.0))

    assert pose[:9] == pytest.approx((2.0, 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0), abs=1e-6)


def _mesh_shape(
    position=(0.0, 0.0, 0.0),
    rotation=(0.0, 0.0, 0.0, 1.0),
    points=(0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0),
) -> PhyShape:
    return PhyShape(
        kind="mesh",
        name="",
        rotation=rotation,
        position=position,
        parameter=0.0,
        radius=None,
        height=None,
        dimensions=None,
        mesh=PhyMesh(
            vertices=array("f", points),
            triangles=array("I", [0, 1, 2]),
            flags=18,
            scale=0.001,
        ),
    )


def test_shape_pose_ignores_the_unknown_parameter() -> None:
    pose = shape_pose(_mesh_shape((1.0, 2.0, 3.0)))

    assert pose == (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 1.0, 2.0, 3.0)


def test_place_scene_moves_baked_and_local_meshes() -> None:
    baked = _mesh_shape(position=(-100.0, 0.0, 0.0), points=(100.0, 0.0, 0.0, 101.0, 0.0, 0.0, 100.0, 1.0, 0.0))
    local = _mesh_shape(points=(0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0))
    scene = PhyScene(
        name="prop_0",
        entry="prop_0.phy",
        shapes=(
            baked,
            local,
            PhyShape(
                kind="box",
                name="",
                rotation=None,
                position=(0.0, 0.0, 1.0),
                parameter=0.01,
                radius=None,
                height=None,
                dimensions=(2.0, 4.0, 6.0),
                mesh=None,
            ),
        ),
    )

    collision = place_scene(scene, pose_from((100.0, 0.0, 0.0), None))

    assert len(collision.meshes) == 2
    assert list(collision.meshes[0].vertices) == pytest.approx(
        [100.0, 0.0, 0.0, 101.0, 0.0, 0.0, 100.0, 1.0, 0.0]
    )
    assert list(collision.meshes[1].vertices) == pytest.approx(
        [100.0, 0.0, 0.0, 101.0, 0.0, 0.0, 100.0, 1.0, 0.0]
    )
    assert collision.bounds_min == pytest.approx((100.0, 0.0, 0.0))
    assert collision.bounds_max == pytest.approx((101.0, 1.0, 0.0))
    assert collision.triangle_count == 2

    primitive = collision.primitives[0]
    assert primitive.pose[9:] == pytest.approx((100.0, 0.0, 1.0), abs=1e-6)
    assert primitive.dimensions == (2.0, 4.0, 6.0)


def test_to_dict_reports_bounds_and_primitives() -> None:
    scene = PhyScene(name="prop_0", entry="prop_0.phy", shapes=(_mesh_shape(),))
    payload = to_dict(place_scene(scene, pose_from((3.0, 4.0, 5.0), None)))

    assert payload["meshes"] == 1
    assert payload["triangles"] == 1
    assert payload["bounds_min"] == pytest.approx((3.0, 4.0, 5.0))
    assert payload["bounds_max"] == pytest.approx((4.0, 5.0, 5.0))


def test_read_model_collision_rejects_unknown_models(tmp_path: Path) -> None:
    with pytest.raises(ModelCollisionError):
        read_model_collision(tmp_path / "missing.rim", "room.rml", "prop_0")
