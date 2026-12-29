"""Tests for the ``.ani`` animation oracle."""

from __future__ import annotations

import math

from dao_port.animation import (
    AnimEvent,
    Animation,
    AnimationChannel,
    AnimationEvents,
    Keyframe,
    attack_impact_time,
    decode_quat32,
    decode_quat64,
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


def test_attack_impact_time_uses_first_id1_event():
    events = AnimationEvents(
        events=(
            AnimEvent(time=0.13, event_id=20, target=1, value="sound"),
            AnimEvent(time=0.40, event_id=1, target=1, value=""),
            AnimEvent(time=0.55, event_id=1, target=1, value=""),
        )
    )
    assert abs(attack_impact_time(events) - 0.40) < 1e-9
    assert attack_impact_time(AnimationEvents(events=())) == -1.0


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


def test_decode_field_order_high_to_low():
    # Regression for the scrambled-field bug: the three 10-bit fields are read
    # high (bit 22) to low (bit 2) with scale (v-512)/(sqrt2*511), and the low
    # two bits name the dropped (rebuilt, positive) component.
    # 0xD9364241 is the c_chicken.wkf ``root_rotation`` key at t=0.
    quaternion = decode_quat32(0xD9364241)
    expected = (0.492622, 0.505306, 0.492622, -0.509228)
    for got, want in zip(quaternion, expected):
        assert abs(got - want) < 1e-5
    assert abs(sum(c * c for c in quaternion) - 1.0) < 1e-6


def test_decode_quat64_identity():
    # 21/21/20-bit fields, index 3 (w rebuilt): the identity pattern used by the
    # first key of a humanoid clip must decode to (0, 0, 0, 1).
    quaternion = decode_quat64(0x80000400001FFFFF)
    assert abs(quaternion[0]) < 1e-5
    assert abs(quaternion[1]) < 1e-5
    assert abs(quaternion[2]) < 1e-5
    assert abs(quaternion[3] - 1.0) < 1e-5
    assert abs(sum(c * c for c in quaternion) - 1.0) < 1e-6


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


def test_sample_local_adds_translation_offset_to_bind():
    root = SkeletonNode(
        name="Root",
        bone_index=0,
        parent_index=-1,
        translation=(0.0, 0.007, 1.027),
        rotation=(0.0, 0.0, 0.0, 1.0),
    )
    skeleton = Skeleton(bone_count=1, nodes=(root,), digest=0)
    animation = Animation(
        name="A",
        length=2.0,
        channels=(
            _channel("root_translation", False,
                     [_frame(0.0, (0.0, -0.007, -0.013)), _frame(2.0, (0.0, -0.007, -0.092))]),
            _channel("root_rotation", True,
                     [_frame(0.0, (0.0, 0.0, 0.0, 1.0)), _frame(2.0, (0.0, 0.0, 1.0, 0.0))]),
        ),
        digest=0,
    )
    translation, rotation = sample_local(animation, skeleton, 0.0)[0]
    assert translation == (0.0, 0.0, 1.014)
    assert rotation == (0.0, 0.0, 0.0, 1.0)
    # Both channels on one node apply; the rotation channel is not shadowed.
    _, rotation_at_end = sample_local(animation, skeleton, 2.0)[0]
    assert rotation_at_end == (0.0, 0.0, 1.0, 0.0)
