from __future__ import annotations

import math

import pytest

from dao_port.facefx import (
    FaceBonePose,
    FxActorBlueprint,
    FxAnim,
    FxAnimCurve,
    FxAnimSet,
    FxBone,
    FxGraphNode,
    FxMasterBoneEntry,
    FxMasterBonePose,
    FxQuat,
    canonical_fxa_bytes,
    canonical_fxe_bytes,
    canonical_pose_bytes,
    digest_bytes,
    evaluate_bone_poses,
    evaluate_graph,
    fnv1a64,
)


def _curve(name: str, interpolation: int = 0) -> FxAnimCurve:
    return FxAnimCurve(
        name=name,
        keys=((0.0, 0.0, 0.0, 0.0), (1.0, 1.0, 0.0, 0.0)),
        interpolation_type=interpolation,
    )


def _blueprint() -> FxActorBlueprint:
    half = math.sqrt(0.5)
    pose_bone = FxBone(
        name="Head",
        position=(0.0, 0.0, 20.0),
        rotation=FxQuat(w=half, x=0.0, y=0.0, z=half),
        scale=(0.0, 0.0, 0.0),
    )
    entry = FxMasterBoneEntry(
        bone=FxBone(name="default_Head", position=(0.0, 0.0, 0.0), rotation=FxQuat(1, 0, 0, 0), scale=(1, 1, 1)),
        inverse_rotation=FxQuat(1, 0, 0, 0),
        index=0,
        default_weight=1.0,
        poses=(FxMasterBonePose(node_index=0, bone=pose_bone),),
    )
    node = FxGraphNode(
        node_type=4,
        name="jawOpen",
        minimum=0.0,
        one_over_minimum=0.0,
        maximum=1.0,
        one_over_maximum=1.0,
        operation=0,
        links=(),
        properties=(),
    )
    return FxActorBlueprint(name="test", bones=(entry,), graph=(node,))


def _anim(interpolation: int = 0) -> FxAnim:
    return FxAnim(
        name="test",
        curves=(_curve("jawOpen", interpolation),),
        start_time=0.0,
        end_time=1.0,
        fade_in_time=0.0,
        fade_out_time=0.0,
        values=(),
    )


def test_curve_hermite_and_linear() -> None:
    hermite = _curve("jawOpen")
    # Zero slopes between 0 and 1 give the smoothstep t^2 (3 - 2t).
    assert hermite.evaluate_at(0.25) == pytest.approx(0.15625)
    linear = _curve("jawOpen", 1)
    assert linear.evaluate_at(0.25) == pytest.approx(0.25)
    # Keys clamp outside their range.
    assert linear.evaluate_at(-3.0) == 0.0
    assert linear.evaluate_at(9.0) == 1.0


def test_evaluate_graph_and_pose_conversion() -> None:
    blueprint = _blueprint()
    anim = _anim(interpolation=0)
    assert evaluate_graph(blueprint, anim, 0.25) == pytest.approx([0.15625])
    poses = evaluate_bone_poses(blueprint, anim, 0.5)
    pose = poses["Head"]
    # z-up FaceFX centimetres become Y-up metres: pose z 20 * 0.5 = 10 cm -> 0.1 m on Y.
    assert pose.translation[0] == pytest.approx(0.0, abs=1e-12)
    assert pose.translation[1] == pytest.approx(0.1, abs=1e-9)
    assert pose.translation[2] == pytest.approx(0.0, abs=1e-12)
    # Half of a 90 degree z rotation, written in engine (x, z, y, -w).
    assert pose.rotation[0] == pytest.approx(0.0, abs=1e-9)
    assert pose.rotation[1] == pytest.approx(math.sin(math.pi / 8.0), abs=1e-6)
    assert pose.rotation[2] == pytest.approx(0.0, abs=1e-9)
    assert pose.rotation[3] == pytest.approx(-math.cos(math.pi / 8.0), abs=1e-6)
    assert pose.scale == (1.0, 1.0, 1.0)


def test_canonical_bytes_and_digests() -> None:
    blueprint = _blueprint()
    anim_set = FxAnimSet(name="set", owning_actor="human", group_name="set", anims=(_anim(),))
    fxa_bytes = canonical_fxa_bytes(blueprint)
    fxe_bytes = canonical_fxe_bytes(anim_set)
    assert fxa_bytes and fxe_bytes
    assert digest_bytes(fxa_bytes) == f"{fnv1a64(fxa_bytes):016x}"
    poses = {"Head": FaceBonePose("Head", (0.0, 0.0, 0.0, -1.0), (0.0, 0.1, 0.0), (1.0, 1.0, 1.0))}
    canonical = canonical_pose_bytes(poses)
    assert b"Head" in canonical
    assert fnv1a64(canonical) != 0
