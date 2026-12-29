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
_ANIM_ADDITIVE = 0xFAB
_ANIM_EVENT_TIME = 4016
_ANIM_EVENT_ID = 4017
_ANIM_EVENT_TARGET = 4018
_ANIM_EVENT_STRING = 4019
_ANIM_EVENT_LIST = 4020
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
    additive: bool = False


@dataclass(frozen=True)
class AnimEvent:
    """One ``.evt`` animation event: time in seconds, id, target and string."""

    time: float
    event_id: int
    target: int = 1
    value: str = ""


@dataclass(frozen=True)
class AnimationEvents:
    """Decoded ``.evt`` animation-event list (GFF4 field 4020)."""

    events: tuple[AnimEvent, ...]
    digest: int = 0


def attack_impact_time(events: AnimationEvents) -> float:
    """Time of the first attack-impact event (id 1), or -1 when absent."""
    for event in events.events:
        if event.event_id == 1:
            return event.time
    return -1.0


def _rebuild(index: int, ratios: list[float]) -> tuple[float, float, float, float]:
    """Insert the rebuilt (positive) component at ``index`` and renormalise."""
    remainder_sq = 1.0
    for ratio in ratios:
        remainder_sq -= ratio * ratio
    dropped = math.sqrt(remainder_sq) if remainder_sq > 0.0 else 0.0
    components = list(ratios)
    components.insert(index, dropped)
    length_sq = 0.0
    for component in components:
        length_sq += component * component
    length = math.sqrt(length_sq)
    if abs(length - 1.0) > 1e-6 and length > 0.0:
        components = [component / length for component in components]
    return (components[0], components[1], components[2], components[3])


def decode_quat32(value: int) -> tuple[float, float, float, float]:
    """Unpack a 32-bit compressed quaternion into ``(x, y, z, w)``.

    Three 10-bit offset-binary fields, high to low (bits 22/12/2), holding the
    three kept components scaled by ``sqrt(2)``; the two-bit index (low bits)
    names the dropped component, rebuilt positive. Mirrors ThedasIO.
    """

    groups = [(value >> 22) & 0x3FF, (value >> 12) & 0x3FF, (value >> 2) & 0x3FF]
    scale = _SQRT2 * 511.0
    ratios = [(group - 512) / scale for group in groups]
    return _rebuild(value & 0x3, ratios)


def decode_quat64(word: int) -> tuple[float, float, float, float]:
    """Unpack a 64-bit compressed quaternion (humanoid rigs).

    Fields of 21/21/20 bits, high to low (bits 43/22/2); same offset-binary
    scaling and low-two-bit index as the 32-bit form. Mirrors ThedasIO.
    """

    bits = (21, 21, 20)
    fields = [(word >> 43) & 0x1FFFFF, (word >> 22) & 0x1FFFFF, (word >> 2) & 0xFFFFF]
    ratios = []
    for code, width in zip(fields, bits):
        centre = 1 << (width - 1)
        ratios.append((code - centre) / (_SQRT2 * (centre - 1)))
    return _rebuild(word & 0x3, ratios)


def decode_quat48(first: int, second: int, third: int) -> tuple[float, float, float, float]:
    """Unpack the 48-bit variant: three 16-bit parts, dropped place in low bits."""

    step = 2.0 / (_SQRT2 * 65535.0)
    ratios = [
        ((first & 0xFFFE) - 32767.5) * step,
        ((second & 0xFFFE) - 32767.5) * step,
        (third - 32767.5) * step,
    ]
    place = ((first & 1) << 1) | (second & 1)
    return _rebuild(place, ratios)


def _frames(node: Struct) -> list[Struct]:
    track = node.get(_CH_TRACK)
    if track is None or not isinstance(track.value, Struct):
        raise AnimationError("channel track is missing")
    list_struct = track.value.fields[0].value
    frames = list_struct.get(_CH_TRACK).value
    if not isinstance(frames, list):
        raise AnimationError("channel frame list is malformed")
    return frames


def _frame_int(frame: Struct, label: int) -> int:
    field = frame.get(label)
    if field is None:
        raise AnimationError(f"frame missing field {label:#x}")
    return int(field.value)  # type: ignore[arg-type]


def _frame_float(frame: Struct, label: int) -> float:
    field = frame.get(label)
    if field is None:
        raise AnimationError(f"frame missing field {label:#x}")
    return float(field.value)  # type: ignore[arg-type]


def _read_channel(node: Struct, length: float) -> AnimationChannel:
    name_field = node.get(_CH_NAME)
    kind_field = node.get(_CH_KIND)
    if name_field is None or not isinstance(name_field.value, str):
        raise AnimationError("channel has no name")
    name = name_field.value.rstrip("\x00")
    kind_value = int(kind_field.value)
    if kind_value == 2:
        kind = ROTATION
        rotation_bits = 32
    elif kind_value == 3:
        kind = ROTATION
        rotation_bits = 48
    elif kind_value == 4:
        kind = ROTATION
        rotation_bits = 64
    elif kind_value == 6:
        kind = TRANSLATION
        rotation_bits = 0
    else:
        raise UnsupportedAnimation(f"{name}: unknown channel kind {kind_value}")
    keyframes: list[Keyframe] = []
    for frame in _frames(node):
        raw_time = _frame_int(frame, _FRAME_TIME)
        time = raw_time / 65535.0 * length
        if kind == ROTATION:
            if rotation_bits == 64:
                value = decode_quat64(_frame_int(frame, _FRAME_VALUE))
            elif rotation_bits == 48:
                value = decode_quat48(
                    _frame_int(frame, _FRAME_VALUE),
                    _frame_int(frame, _FRAME_VALUE + 1),
                    _frame_int(frame, _FRAME_VALUE + 2),
                )
            else:
                value = decode_quat32(_frame_int(frame, _FRAME_VALUE))
        else:
            value = (
                _frame_float(frame, _FRAME_VALUE),
                _frame_float(frame, _FRAME_VALUE + 1),
                _frame_float(frame, _FRAME_VALUE + 2),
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


def read_evt_bytes(data: bytes, *, max_elements: int = 1_000_000) -> AnimationEvents:
    """Read a GFF4 ``.evt`` animation-event list (field 4020)."""
    document = read_gff4_bytes(data, max_elements=max_elements)
    top = document.top_level
    list_field = top.get(_ANIM_EVENT_LIST)
    if list_field is None or not isinstance(list_field.value, list):
        raise AnimationError("not a readable .evt document")
    events: list[AnimEvent] = []
    for entry in list_field.value:
        if not hasattr(entry, "fields"):
            continue
        time_field = entry.get(_ANIM_EVENT_TIME)
        id_field = entry.get(_ANIM_EVENT_ID)
        target_field = entry.get(_ANIM_EVENT_TARGET)
        value_field = entry.get(_ANIM_EVENT_STRING)
        time_value = float(getattr(time_field, "value", 0.0) or 0.0) if time_field is not None else 0.0
        event_id = int(getattr(id_field, "value", 0) or 0) if id_field is not None else 0
        target = int(getattr(target_field, "value", 0) or 0) if target_field is not None else 0
        value = getattr(value_field, "value", "") if value_field is not None else ""
        if not isinstance(value, str):
            value = ""
        events.append(AnimEvent(time=time_value, event_id=event_id, target=target,
                                value=value.rstrip("\x00")))
    result = AnimationEvents(events=tuple(events))
    digest = 0xCBF29CE484222325
    digest = _fnv1a64_update(digest, struct.pack("<I", len(result.events)))
    for event in result.events:
        digest = _fnv1a64_update(digest, struct.pack("<d", event.time))
        digest = _fnv1a64_update(digest, struct.pack("<I", event.event_id & 0xFFFFFFFF))
        digest = _fnv1a64_update(digest, struct.pack("<I", event.target & 0xFFFFFFFF))
        digest = _digest_text(digest, event.value)
    return AnimationEvents(events=result.events, digest=digest)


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
    additive_field = top.get(_ANIM_ADDITIVE)
    additive = bool(additive_field.value) if additive_field is not None else False
    animation = Animation(name=name, length=length, channels=channels, digest=0,
                          additive=additive)
    return Animation(name=name, length=length, channels=channels,
                     digest=_compute_digest(animation), additive=additive)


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
    """Per-node ``(translation, rotation)`` at ``t``; unanimated nodes keep bind.

    Rotations replace the bind rotation, while translation channels are offsets
    added to the bind translation. The humanoid root bone sits about a metre above
    the feet in the bind pose; treating the root translation channel as absolute
    drops the whole body through the floor.
    """
    rotation_channels = {
        channel_node_name(channel.name).casefold(): channel
        for channel in animation.channels
        if channel.kind == ROTATION
    }
    translation_channels = {
        channel_node_name(channel.name).casefold(): channel
        for channel in animation.channels
        if channel.kind != ROTATION
    }
    result: list[tuple[tuple, tuple]] = []
    for node in skeleton.nodes:
        name = node.name.casefold()
        translation = node.translation
        rotation = node.rotation
        translation_channel = translation_channels.get(name)
        if translation_channel is not None:
            value = sample_channel(translation_channel, t)
            translation = (
                node.translation[0] + value[0],
                node.translation[1] + value[1],
                node.translation[2] + value[2],
            )
        rotation_channel = rotation_channels.get(name)
        if rotation_channel is not None:
            value = sample_channel(rotation_channel, t)
            rotation = (value[0], value[1], value[2], value[3])
        result.append((translation, rotation))
    return result
