"""Tests for the ``.ani`` animation oracle."""

from __future__ import annotations

import math

from dao_port.animation import (
    Animation,
    AnimationChannel,
    Keyframe,
    decode_quat32,
    sample_channel,
    sample_local,
)
from dao_port.model import Skeleton, SkeletonNode


def _node(name, bone, parent):
    return SkeletonNode(
        name=name,
        bone_index=bone,
        parent_index=parent,
        translation=(0.0, 0.0, 0.0),
        rotation=(0.0, 0.0, 0.0, 1.0),
    )


def _channel(name, rotation, keyframes):
    return AnimationChannel(name=name, kind="rotation" if rotation else "translation",
                            keyframes=tuple(keyframes))


def _frame(time, value):
    return Keyframe(time=time, raw_time=int(time * 65535 / 2.0), value=tuple(value))


def test_decode_identity():
    # Three zero components (512 each), w reconstructed.
    quaternion = decode_quat32(0x80200803)
    assert abs(quaternion[0]) < 1e-9
    assert abs(quaternion[1]) < 1e-9
    assert abs(quaternion[2]) < 1e-9
    assert abs(quaternion[3] - 1.0) < 1e-9


def test_decode_half_turn():
    quaternion = decode_quat32(0x80200802)
    assert abs(quaternion[0]) < 1e-9
    assert abs(quaternion[1]) < 1e-9
    assert abs(quaternion[2] - 1.0) < 1e-9
    assert abs(quaternion[3]) < 1e-9


def test_sample_endpoints():
    channel = _channel("root_rotation", True, [_frame(0.0, (0, 0, 0, 1)), _frame(2.0, (0, 0, 1, 0))])
    assert sample_channel(channel, 0.0)[3] == 1.0
    assert sample_channel(channel, 2.0)[2] == 1.0
    mid = sample_channel(channel, 1.0)
    assert abs(mid[2] - math.sqrt(0.5)) < 1e-9
    assert abs(mid[3] - math.sqrt(0.5)) < 1e-9


def test_sample_local_applies_channel():
    skeleton = Skeleton(bone_count=1, nodes=(_node("Root", 0, -1),), digest=0)
    animation = Animation(
        name="A",
        length=2.0,
        channels=(_channel("root_rotation", True,
                           [_frame(0.0, (0, 0, 0, 1)), _frame(2.0, (0, 0, 1, 0))]),),
        digest=0,
    )
    (translation, rotation) = sample_local(animation, skeleton, 2.0)[0]
    assert rotation == (0.0, 0.0, 1.0, 0.0)
    assert translation == (0.0, 0.0, 0.0)


def test_sample_local_keeps_bind():
    skeleton = Skeleton(
        bone_count=2, nodes=(_node("Root", 0, -1), _node("Head01", 1, 0)), digest=0
    )
    animation = Animation(name="A", length=1.0, channels=(), digest=0)
    result = sample_local(animation, skeleton, 0.5)
    assert result[1][1] == (0.0, 0.0, 0.0, 1.0)
