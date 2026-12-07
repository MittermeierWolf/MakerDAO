"""Read and sample Dragon Age ``.ani`` animation clips (GFF4 ``ANI V0.1``).

Each clip stores one channel per animated node: a ``rotation`` (a 32-bit packed
quaternion) or a ``translation`` (three ``float32``). Keyframe times are a
``uint16`` fraction of the clip ``Length`` (seconds). The packed quaternion keeps
the three components that are not the largest; the omitted one is rebuilt from
the unit-length constraint::

    f(k) = (k - 512) * (sqrt(0.5) / 512)    # 10-bit -> [-~0.7071, ~+0.7071]
    idx  = value & 3                        # which component was omitted

The three stored groups fill ``x, y, z, w`` in order, skipping ``idx``; that slot
is ``sqrt(1 - sum_sq)``. Channel names are ``<node>_rotation`` /
``<node>_translation`` and match a skeleton node case-insensitively.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass

from .gff4 import Struct, read_gff4_bytes
from .model import Skeleton

# GFF4 field labels used by ``ANI V0.1``.
_ANIM_CHANNELS = 0xFA5
_ANIM_NAME = 0xFA6
_ANIM_LENGTH = 0xFA9
_CH_NAME = 0xFA0
_CH_KIND = 0xFA1
_CH_TRACK = 0xFA4
_FRAME_TIME = 0xFC3
_FRAME_VALUE = 0xFC4

ROTATION = "rotation"
TRANSLATION = "translation"

_SQRT2 = math.sqrt(2.0)


class AnimationError(ValueError):
    """Raised when an ``.ani`` payload cannot be decoded."""


class UnsupportedAnimation(AnimationError):
    """Raised for clips this reader does not decode yet (64-bit quaternions)."""


@dataclass(frozen=True)
class Keyframe:
    time: float  # seconds
    raw_time: int  # uint16 fraction of the clip length
    value: tuple[float, ...]  # (x, y, z, w) quaternion or (x, y, z) vector


@dataclass(frozen=True)
class AnimationChannel:
    name: str
    kind: str  # ROTATION or TRANSLATION
    keyframes: tuple[Keyframe, ...]


@dataclass(frozen=True)
class Animation:
    name: str
    length: float
    channels: tuple[AnimationChannel, ...]
    digest: int


def decode_quat32(value: int) -> tuple[float, float, float, float]:
    """Unpack a 32-bit compressed quaternion into ``(x, y, z, w)``.

    Three 10-bit offset-binary fields, high to low (bits 22/12/2), holding the
    three kept components scaled by ``sqrt(2)``; the two-bit index (low bits)
    names the dropped component, rebuilt as the positive root of the remainder.
    Mirrors the game engine and ThedasIO's ``decode_quat32``.
    """

    groups = [(value >> 22) & 0x3FF, (value >> 12) & 0x3FF, (value >> 2) & 0x3FF]
    index = value & 0x3
    scale = _SQRT2 * 511.0
    components = [0.0, 0.0, 0.0, 0.0]
    stored = 0
    for slot in range(4):
        if slot == index:
            continue
        components[slot] = (groups[stored] - 512) / scale
        stored += 1
    remainder_sq = 0.0
    for component in components:
        remainder_sq += component * component
    remainder = 1.0 - remainder_sq
    components[index] = math.sqrt(remainder) if remainder > 0.0 else 0.0
    # Saturated fields can hand back a non-unit quaternion; renormalise.
    length_sq = 0.0
    for component in components:
        length_sq += component * component
    length = math.sqrt(length_sq)
    if abs(length - 1.0) > 1e-6 and length > 0.0:
        components = [component / length for component in components]
    return (components[0], components[1], components[2], components[3])


def _frames(node: Struct) -> list[Struct]:
    track = node.get(_CH_TRACK)
    if track is None or not isinstance(track.value, Struct):
        raise AnimationError("channel track is missing")
    list_struct = track.value.fields[0].value
    frames = list_struct.get(_CH_TRACK).value
    if not isinstance(frames, list):
        raise AnimationError("channel frame list is malformed")
    return frames


def _read_channel(node: Struct, length: float) -> AnimationChannel:
    name_field = node.get(_CH_NAME)
    kind_field = node.get(_CH_KIND)
    if name_field is None or not isinstance(name_field.value, str):
        raise AnimationError("channel has no name")
    name = name_field.value.rstrip("\x00")
    kind_value = int(kind_field.value)
    if kind_value == 2:
        kind = ROTATION
    elif kind_value == 6:
        kind = TRANSLATION
    else:
        # kind 4 is the 64-bit compressed quaternion used by humanoid rigs.
        raise UnsupportedAnimation(
            f"{name}: channel kind {kind_value} (64-bit quaternion) is not decoded yet"
        )
    keyframes: list[Keyframe] = []
    for frame in _frames(node):
        raw_time = int(frame.get(_FRAME_TIME).value)
        time = raw_time / 65535.0 * length
        if kind == ROTATION:
            value = decode_quat32(int(frame.get(_FRAME_VALUE).value))
        else:
            value = (
                float(frame.get(_FRAME_VALUE).value),
                float(frame.get(_FRAME_VALUE + 1).value),
                float(frame.get(_FRAME_VALUE + 2).value),
            )
        keyframes.append(Keyframe(time=time, raw_time=raw_time, value=value))
    return AnimationChannel(name=name, kind=kind, keyframes=tuple(keyframes))


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest = ((digest ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _digest_text(digest: int, text: str) -> int:
    encoded = text.encode("utf-8")
    digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
    return _fnv1a64_update(digest, encoded)


def _compute_digest(animation: Animation) -> int:
    digest = 0xCBF29CE484222325
    digest = _digest_text(digest, animation.name)
    digest = _fnv1a64_update(digest, struct.pack("<d", animation.length))
    digest = _fnv1a64_update(digest, struct.pack("<I", len(animation.channels)))
    for channel in animation.channels:
        digest = _digest_text(digest, channel.name)
        digest = _digest_text(digest, channel.kind)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(channel.keyframes)))
        for frame in channel.keyframes:
            digest = _fnv1a64_update(digest, struct.pack("<H", frame.raw_time))
            for component in frame.value:
                digest = _fnv1a64_update(digest, struct.pack("<d", component))
    return digest


def read_ani_bytes(data: bytes, *, max_elements: int = 1_000_000) -> Animation:
    document = read_gff4_bytes(data, max_elements=max_elements)
    top = document.top_level
    name_field = top.get(_ANIM_NAME)
    length_field = top.get(_ANIM_LENGTH)
    channels_field = top.get(_ANIM_CHANNELS)
    if length_field is None or channels_field is None:
        raise AnimationError("not a readable .ani document")
    length = float(length_field.value)
    name = name_field.value.rstrip("\x00") if isinstance(name_field.value, str) else ""
    channels = tuple(_read_channel(node, length) for node in channels_field.value)
    animation = Animation(name=name, length=length, channels=channels, digest=0)
    return Animation(name=name, length=length, channels=channels,
                     digest=_compute_digest(animation))


def _interpolate(first: Keyframe, second: Keyframe, alpha: float) -> tuple[float, ...]:
    a = first.value
    b = second.value
    if len(a) == 4:  # quaternion: normalised linear interpolation
        dot = 0.0
        for x, y in zip(a, b):
            dot += x * y
        if dot < 0.0:
            b = tuple(-y for y in b)
        blended = tuple(x + (y - x) * alpha for x, y in zip(a, b))
        norm_sq = 0.0
        for component in blended:
            norm_sq += component * component
        norm = math.sqrt(norm_sq)
        return tuple(component / norm for component in blended) if norm > 0.0 else a
    return tuple(x + (y - x) * alpha for x, y in zip(a, b))


def sample_channel(channel: AnimationChannel, t: float) -> tuple[float, ...]:
    """Sample a channel at ``t`` seconds (clamped; linear / nlerp)."""
    if not channel.keyframes:
        raise AnimationError("channel has no keyframes")
    if t <= channel.keyframes[0].time:
        return channel.keyframes[0].value
    if t >= channel.keyframes[-1].time:
        return channel.keyframes[-1].value
    for index in range(len(channel.keyframes) - 1):
        first = channel.keyframes[index]
        second = channel.keyframes[index + 1]
        if first.time <= t <= second.time:
            span = second.time - first.time
            alpha = 0.0 if span <= 0.0 else (t - first.time) / span
            return _interpolate(first, second, alpha)
    return channel.keyframes[-1].value


def channel_node_name(channel_name: str) -> str:
    for suffix in ("_rotation", "_translation"):
        if channel_name.endswith(suffix):
            return channel_name[: -len(suffix)]
    return channel_name


def sample_local(animation: Animation, skeleton: Skeleton, t: float) -> list[tuple[tuple, tuple]]:
    """Per-node ``(translation, rotation)`` at ``t``; unanimated nodes keep bind."""
    channels = {channel_node_name(channel.name).casefold(): channel for channel in animation.channels}
    result: list[tuple[tuple, tuple]] = []
    for node in skeleton.nodes:
        translation = node.translation
        rotation = node.rotation
        channel = channels.get(node.name.casefold())
        if channel is not None:
            value = sample_channel(channel, t)
            if channel.kind == ROTATION:
                rotation = (value[0], value[1], value[2], value[3])
            else:
                translation = (value[0], value[1], value[2])
        result.append((translation, rotation))
    return result
