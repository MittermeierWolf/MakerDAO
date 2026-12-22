"""FaceFX actor blueprints (``.fxa``) and animation sets (``.fxe``).

Dragon Age ships facial rigs as FaceFX 2008 archives (archive version 1710,
``BIOE`` tag).  ``src/dao_port/facefx.py`` decodes the two resources the engine
loads through ``FacialAnimationManager``:

* ``.fxa`` — an ``FxActor``: the master bone list (38 face bones for the
  human female rig), the compiled face graph (combiner / bone-pose / emotion
  nodes) and the phoneme map;
* ``.fxe`` — an ``FxAnimSet``: one named animation with 46 channels
  (``jawOpen``, ``pucker``, ``Eye Pitch`` …), cubic-Hermite keys stored in
  bulk float/count arrays, and per-bone weights.

The evaluator mirrors ``FxActorInstance::Tick`` / ``FxCompiledFaceGraph::Update``
/ ``FacialAnimationPlayer::ApplyPose`` closely enough to produce the same
per-bone face rotation and translation the engine feeds to ``SetFaceFXTransform``
(FaceFX z-up, centimetres -> engine Y-up, metres).

Nothing here knows about meshes: the caller binds the returned bone names to
the skeleton nodes of an assembled character (``FacialAnimationBlueprint``
strips the ``default_`` prefix from bone names).
"""

from __future__ import annotations

import argparse
import hashlib
import math
import struct
from dataclasses import dataclass
from pathlib import Path


class FaceFxError(ValueError):
    """Raised when a FaceFX archive cannot be parsed."""


# ---------------------------------------------------------------------------
# FaceFX value containers (FaceFX quaternions are w, x, y, z)


@dataclass(frozen=True)
class FxAnimCurve:
    name: str
    keys: tuple[tuple[float, float, float, float], ...]  # time, value, inSlope, outSlope
    interpolation_type: int = 0

    def evaluate_at(self, time: float) -> float:
        keys = self.keys
        if not keys:
            return 0.0
        if time <= keys[0][0]:
            return keys[0][1]
        if time >= keys[-1][0]:
            return keys[-1][1]
        if len(keys) == 1:
            return keys[0][1]
        for index in range(len(keys) - 1):
            a = keys[index]
            b = keys[index + 1]
            if a[0] <= time < b[0]:
                break
        else:
            a, b = keys[-2], keys[-1]
        if self.interpolation_type == 0:
            dt = b[0] - a[0]
            if dt == 0.0:
                return a[1]
            t = (time - a[0]) / dt
            m0 = a[3] * dt
            m1 = b[2] * dt
            return (
                t * (t * (t * ((a[1] * 2.0 - b[1] * 2.0) + m0 + m1)
                          + ((b[1] * 3.0 - a[1] * 3.0) - m0 * 2.0 - m1))
                   + m0)
                + a[1]
            )
        if self.interpolation_type == 1:
            dt = b[0] - a[0]
            if dt == 0.0:
                return a[1]
            t = (time - a[0]) / dt
            return t * (b[1] - a[1]) + a[1]
        return a[1]


@dataclass(frozen=True)
class FxAnim:
    name: str
    curves: tuple[FxAnimCurve, ...]
    start_time: float
    end_time: float
    fade_in_time: float
    fade_out_time: float
    values: tuple[tuple[str, float], ...]  # bone name -> master weight
    audio_asset_path: str = ""
    audio_asset_name: str = ""
    audio_asset_index: int = 0xFFFFFFFF

    def curve(self, name: str) -> FxAnimCurve | None:
        for curve in self.curves:
            if curve.name == name:
                return curve
        return None


@dataclass(frozen=True)
class FxAnimSet:
    name: str
    owning_actor: str
    group_name: str
    anims: tuple[FxAnim, ...]


@dataclass(frozen=True)
class FxQuat:
    w: float
    x: float
    y: float
    z: float

    def inverse(self) -> "FxQuat":
        return FxQuat(self.w, -self.x, -self.y, -self.z)

    def multiply(self, other: "FxQuat") -> "FxQuat":
        return FxQuat(
            self.w * other.w - self.x * other.x - self.y * other.y - self.z * other.z,
            self.w * other.x + self.x * other.w + self.y * other.z - self.z * other.y,
            self.w * other.y - self.x * other.z + self.y * other.w + self.z * other.x,
            self.w * other.z + self.x * other.y - self.y * other.x + self.z * other.w,
        )

    def normalized(self) -> "FxQuat":
        length = self.w * self.w + self.x * self.x + self.y * self.y + self.z * self.z
        if abs(length - 1.0) < 1.1920929e-7:
            return self
        length = math.sqrt(length)
        if length < 1.1920929e-7:
            return FxQuat(1.0, 0.0, 0.0, 0.0)
        inv = 1.0 / length
        return FxQuat(self.w * inv, self.x * inv, self.y * inv, self.z * inv)


@dataclass(frozen=True)
class FxBone:
    name: str
    position: tuple[float, float, float]
    rotation: FxQuat
    scale: tuple[float, float, float]


@dataclass(frozen=True)
class FxMasterBonePose:
    node_index: int
    bone: FxBone


@dataclass(frozen=True)
class FxMasterBoneEntry:
    bone: FxBone
    inverse_rotation: FxQuat
    index: int
    default_weight: float
    poses: tuple[FxMasterBonePose, ...]


@dataclass(frozen=True)
class FxGraphLink:
    node_index: int
    link_fn_type: int
    params: tuple[float, ...]


@dataclass(frozen=True)
class FxGraphProperty:
    name: str
    property_type: int
    integer_property: int
    real_property: float
    strings: tuple[str, ...]


@dataclass(frozen=True)
class FxGraphNode:
    node_type: int
    name: str
    minimum: float
    one_over_minimum: float
    maximum: float
    one_over_maximum: float
    operation: int
    links: tuple[FxGraphLink, ...]
    properties: tuple[FxGraphProperty, ...]


@dataclass(frozen=True)
class FxActorBlueprint:
    name: str
    bones: tuple[FxMasterBoneEntry, ...]
    graph: tuple[FxGraphNode, ...]
    phoneme_records: tuple[tuple[int, str, float], ...] = ()
    phoneme_names: tuple[str, ...] = ()

    def strip_bone_name(self, raw: str) -> str:
        return raw[8:] if raw.startswith("default_") else raw


# ---------------------------------------------------------------------------
# Archive reader


class _Reader:
    def __init__(self, data: bytes | bytearray | memoryview) -> None:
        self.data = memoryview(data)
        self.pos = 0
        self.version = 0
        self.class_versions: dict[str, int] = {}
        self.names: list[str] = []

    def need(self, count: int) -> None:
        if self.pos + count > len(self.data):
            raise FaceFxError(
                f"truncated FaceFX archive at {self.pos}: need {count}, have {len(self.data) - self.pos}"
            )

    def u8(self) -> int:
        self.need(1)
        value = self.data[self.pos]
        self.pos += 1
        return value

    def u16(self) -> int:
        self.need(2)
        value = struct.unpack_from("<H", self.data, self.pos)[0]
        self.pos += 2
        return value

    def u32(self) -> int:
        self.need(4)
        value = struct.unpack_from("<I", self.data, self.pos)[0]
        self.pos += 4
        return value

    def f32(self) -> float:
        self.need(4)
        value = struct.unpack_from("<f", self.data, self.pos)[0]
        self.pos += 4
        return value

    def string(self) -> str:
        length = self.u32()
        if length > len(self.data) - self.pos:
            raise FaceFxError(f"string length {length} runs past archive end at {self.pos}")
        raw = bytes(self.data[self.pos : self.pos + length])
        self.pos += length
        return raw.decode("latin1")

    def vec3(self) -> tuple[float, float, float]:
        return (self.f32(), self.f32(), self.f32())

    def quat(self) -> FxQuat:
        return FxQuat(self.f32(), self.f32(), self.f32(), self.f32())

    def fxname(self) -> str:
        index = self.u32()
        if index >= len(self.names):
            return ""
        return self.names[index]

    def read_bone(self) -> FxBone:
        return FxBone(self.fxname(), self.vec3(), self.quat(), self.vec3())

    def read_anim(self) -> FxAnim:
        name = self.fxname()
        anim_version = self.class_versions.get("FxAnim", 0)
        if anim_version < 4:
            self.u32()
        curve_count = self.u32()
        curves: list[FxAnimCurve] = []
        for _ in range(curve_count):
            curve_name = self.fxname()
            interpolation = self.u32()
            curves.append(FxAnimCurve(curve_name, (), interpolation))
        key_counts: list[int] = []
        if anim_version >= 6:
            total = self.u32()
            if total > 0:
                self.need(total * 16)
                floats = struct.unpack_from(f"<{total * 4}f", self.data, self.pos)
                self.pos += total * 16
                count = self.u32()
                if count != curve_count:
                    raise FaceFxError(
                        f"FxAnim {name!r}: {count} key counts for {curve_count} curves"
                    )
                self.need(count * 4)
                key_counts = list(struct.unpack_from(f"<{count}I", self.data, self.pos))
                self.pos += count * 4
                cursor = 0
                rebuilt: list[FxAnimCurve] = []
                for curve, count in zip(curves, key_counts):
                    keys = []
                    for _ in range(count):
                        keys.append(
                            (
                                floats[cursor],
                                floats[cursor + 1],
                                floats[cursor + 2],
                                floats[cursor + 3],
                            )
                        )
                        cursor += 4
                    rebuilt.append(
                        FxAnimCurve(curve.name, tuple(keys), curve.interpolation_type)
                    )
                curves = rebuilt
        if anim_version < 5:
            self.u16()
            self.u32()
        fade_in = self.f32()
        fade_out = self.f32()
        values: list[tuple[str, float]] = []
        if anim_version >= 2:
            value_count = self.u32()
            for _ in range(value_count):
                values.append((self.fxname(), self.f32()))
        audio_path = ""
        audio_name = ""
        audio_index = 0xFFFFFFFF
        if anim_version >= 1:
            audio_path = self.string()
            audio_name = self.string()
        if anim_version >= 3:
            audio_index = self.u32()
        return FxAnim(
            name,
            tuple(curves),
            min((k[0] for c in curves for k in c.keys), default=0.0),
            max((k[0] for c in curves for k in c.keys), default=1.0),
            fade_in,
            fade_out,
            tuple(values),
            audio_path,
            audio_name,
            audio_index,
        )


def _open_archive(reader: _Reader) -> None:
    if len(reader.data) < 4:
        raise FaceFxError("short FaceFX archive")
    tag = bytes(reader.data[:4])
    if tag not in (b"BIOE", b"FACE"):
        raise FaceFxError(f"not a FaceFX archive: {tag!r}")
    reader.pos = 4
    reader.version = reader.u32()
    if reader.version >= 1700:
        licensee_length = reader.u32()
        reader.need(licensee_length)
        reader.pos += licensee_length
        project_length = reader.u32()
        reader.need(project_length)
        reader.pos += project_length
        reader.u32()  # licensee version
    else:
        raise FaceFxError(f"unsupported FaceFX archive version {reader.version}")
    directory_version = reader.u16()
    if directory_version < 1:
        raise FaceFxError(f"unsupported FaceFX directory version {directory_version}")
    bucket_count = reader.u32()
    for _ in range(bucket_count):
        reader.u32()  # bucket index, redundant
        length = reader.u32()
        for _ in range(length):
            name = reader.string()
            reader.class_versions[name] = reader.u16()
    entry_count = reader.u32()
    reader.names = [reader.string() for _ in range(entry_count)]
    reader.u32()  # numObjects (unused on load)


def read_fxe_bytes(data: bytes | bytearray | memoryview) -> FxAnimSet:
    """Decode one ``.fxe`` animation set."""
    reader = _Reader(data)
    _open_archive(reader)
    name = reader.fxname()
    owning_actor = reader.fxname()
    group_name = reader.fxname()
    anim_count = reader.u32()
    anims = tuple(reader.read_anim() for _ in range(anim_count))
    return FxAnimSet(name, owning_actor, group_name, anims)


def read_fxa_bytes(data: bytes | bytearray | memoryview) -> FxActorBlueprint:
    """Decode one ``.fxa`` actor blueprint."""
    reader = _Reader(data)
    _open_archive(reader)
    name = reader.fxname()
    actor_version = reader.class_versions.get("FxActor", 0)
    bone_count = reader.u32()
    bones: list[FxMasterBoneEntry] = []
    for _ in range(bone_count):
        bone = reader.read_bone()
        inverse_rotation = reader.quat()
        index = reader.u32()
        default_weight = reader.f32()
        pose_count = reader.u32()
        poses = []
        for _ in range(pose_count):
            pose_index = reader.u32()
            poses.append(FxMasterBonePose(pose_index, reader.read_bone()))
        bones.append(
            FxMasterBoneEntry(bone, inverse_rotation, index, default_weight, tuple(poses))
        )
    if actor_version < 3:
        raise FaceFxError(f"FxActor version {actor_version} (face graph form) not supported")
    node_count = reader.u32()
    graph: list[FxGraphNode] = []
    for _ in range(node_count):
        node_type = reader.u32()
        node_name = reader.fxname()
        minimum = reader.f32()
        one_over_minimum = reader.f32()
        maximum = reader.f32()
        one_over_maximum = reader.f32()
        operation = reader.u32()
        link_count = reader.u32()
        links = []
        for _ in range(link_count):
            node_index = reader.u32()
            link_fn_type = reader.u32()
            param_count = reader.u32()
            params = tuple(reader.f32() for _ in range(param_count))
            links.append(FxGraphLink(node_index, link_fn_type, params))
        property_count = reader.u32()
        properties = []
        for _ in range(property_count):
            property_name = reader.fxname()
            property_type = reader.u32()
            integer_property = reader.u32()
            real_property = reader.f32()
            string_count = reader.u32()
            strings = tuple(reader.string() for _ in range(string_count))
            properties.append(
                FxGraphProperty(
                    property_name,
                    property_type,
                    integer_property,
                    real_property,
                    strings,
                )
            )
        graph.append(
            FxGraphNode(
                node_type,
                node_name,
                minimum,
                one_over_minimum,
                maximum,
                one_over_maximum,
                operation,
                tuple(links),
                tuple(properties),
            )
        )
    used = reader.u32()
    for _ in range(used):
        reader.u32()
        length = reader.u32()
        for _ in range(length):
            reader.string()
            reader.u32()
    # default anim group, animGroups (both empty in the shipped blueprints)
    reader.fxname()
    default_anims = reader.u32()
    for _ in range(default_anims):
        reader.read_anim()
    group_count = reader.u32()
    for _ in range(group_count):
        reader.fxname()
        anim_count = reader.u32()
        for _ in range(anim_count):
            reader.read_anim()
    records: list[tuple[int, str, float]] = []
    record_count = reader.u32()
    for _ in range(record_count):
        records.append((reader.u32(), reader.fxname(), reader.f32()))
    phoneme_count = reader.u32()
    phoneme_names = tuple(reader.fxname() for _ in range(phoneme_count))
    return FxActorBlueprint(
        name,
        tuple(bones),
        tuple(graph),
        tuple(records),
        phoneme_names,
    )


# ---------------------------------------------------------------------------
# Evaluation


def _apply_link_fn(link: FxGraphLink, x: float) -> float:
    params = link.params
    kind = link.link_fn_type
    if kind == 1:  # linear
        if len(params) == 2:
            return x * params[0] + params[1]
        if len(params) == 1:
            return params[0] * x
        return x
    if kind == 9:  # constant
        return params[0] if params else 0.0
    if kind == 5:  # negate
        return -x
    if kind == 6:  # inverse
        return 1.0 / x if x != 0.0 else 0.0
    if kind == 10:  # clamped linear
        if len(params) == 4:
            p = params
            if (p[3] > 0.0 and p[1] < x) or (p[3] <= 0.0 and x < p[1]):
                return (p[2] - p[1] * p[0]) + p[0] * x
            return p[2]
        if len(params) == 1:
            return x * params[0] if x > 0.0 else 0.0
        return x
    if kind == 7:  # one clamp
        return 1.0 if x <= 1.0 else 1.0 / x
    if kind == 8:  # constant
        return params[0] if params else 1.0
    if kind == 3:  # cubic
        return x * x * x * (params[0] if params else 1.0)
    if kind == 2:  # quadratic
        sign = -1.0 if x < 0.0 else 1.0
        return x * x * sign * (params[0] if params else 1.0)
    if kind == 4:  # sqrt
        if x == 0.0:
            return 0.0
        sign = -1.0 if x < 0.0 else 1.0
        root = math.sqrt(abs(x))
        return root * sign * (params[0] if params else 1.0)
    return 0.0


def evaluate_graph(
    blueprint: FxActorBlueprint, anim: FxAnim | None, time: float
) -> list[float]:
    """One pass of ``FxCompiledFaceGraph::Update`` with idle channels (mode 3)."""
    graph = blueprint.graph
    track_values = [0.0] * len(graph)
    if anim is not None:
        by_name = {node.name: index for index, node in enumerate(graph)}
        for curve in anim.curves:
            index = by_name.get(curve.name)
            if index is not None:
                track_values[index] = curve.evaluate_at(time)
    final = [0.0] * len(graph)
    for index, node in enumerate(graph):
        if node.node_type == 1:
            final[index] = 0.0
            if node.links:
                link = node.links[0]
                if 0 <= link.node_index < len(graph):
                    final[index] = _apply_link_fn(link, final[link.node_index])
            continue
        if node.node_type == 2:
            final[index] = time
            continue
        value = 0.0
        if node.links:
            value = 0.0 if node.operation == 0 else 1.0
        attenuation = 0.0
        for link in node.links:
            if not (0 <= link.node_index < len(graph)):
                continue
            source = graph[link.node_index]
            if link.link_fn_type != 9:
                x = _apply_link_fn(link, final[link.node_index])
                if node.operation == 0:
                    value = x + value
                elif node.operation == 1:
                    value = x * value
            else:
                a = source.one_over_maximum * final[link.node_index]
                b = -final[link.node_index] * source.one_over_minimum
                weight = a if a >= b else b
                factor = link.params[0] if link.params else 0.0
                total = factor * weight + attenuation
                attenuation = 1.0 if total >= 1.0 else total
        value = track_values[index] + value
        value = (1.0 - attenuation) * value
        if value > node.maximum:
            value = node.maximum
        if value < node.minimum:
            value = node.minimum
        final[index] = value
    return final


def _slerp(a: FxQuat, b: FxQuat, t: float) -> FxQuat:
    cos_omega = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w
    if cos_omega > 0.55:
        s = 1.0 - t
        return FxQuat(
            b.w * t + s * a.w,
            t * b.x + s * a.x,
            t * b.y + s * a.y,
            t * b.z + s * a.z,
        )
    omega = math.acos(min(1.0, max(-1.0, cos_omega)))
    inv_sin = 1.0 / math.sin(omega) if math.sin(omega) != 0.0 else 0.0
    s0 = math.sin((1.0 - t) * omega) * inv_sin
    s1 = math.sin(t * omega) * inv_sin
    return FxQuat(
        s1 * b.w + s0 * a.w,
        s1 * b.x + s0 * a.x,
        s1 * b.y + s0 * a.y,
        s1 * b.z + s0 * a.z,
    )


def _closest(a: FxQuat, b: FxQuat) -> FxQuat:
    dx = a.x - b.x
    dy = a.y - b.y
    dz = a.z - b.z
    dw = a.w - b.w
    sx = a.x + b.x
    sy = a.y + b.y
    sz = a.z + b.z
    sw = a.w + b.w
    if dx * dx + dy * dy + dz * dz + dw * dw > sx * sx + sy * sy + sz * sz + sw * sw:
        return FxQuat(-a.w, -a.x, -a.y, -a.z)
    return a


def _evaluate_bone(
    blueprint: FxActorBlueprint, bone_index: int, final: list[float]
) -> tuple[FxQuat, tuple[float, float, float], tuple[float, float, float]]:
    entry = blueprint.bones[bone_index]
    position = list(entry.bone.position)
    scale = list(entry.bone.scale)
    rotation = entry.bone.rotation
    ref_rot = rotation
    for pose in entry.poses:
        if not (0 <= pose.node_index < len(final)):
            continue
        weight = final[pose.node_index]
        if abs(weight) < 1.1920929e-7:
            continue
        for axis in range(3):
            position[axis] += pose.bone.position[axis] * weight
            scale[axis] += pose.bone.scale[axis] * weight
        ref_rot = _closest(ref_rot, pose.bone.rotation)
        rotation = rotation.multiply(
            entry.inverse_rotation.multiply(
                _slerp(ref_rot, pose.bone.rotation, weight)
            )
        )
    return rotation.normalized(), (position[0], position[1], position[2]), (
        scale[0],
        scale[1],
        scale[2],
    )


@dataclass(frozen=True)
class FaceBonePose:
    name: str  # model skeleton node name (``default_`` stripped)
    rotation: tuple[float, float, float, float]  # engine x, y, z, w
    translation: tuple[float, float, float]  # engine Y-up metres
    scale: tuple[float, float, float]


def evaluate_bone_poses(
    blueprint: FxActorBlueprint, anim: FxAnim | None, time: float
) -> dict[str, FaceBonePose]:
    """Evaluate the FaceFX rig and return engine-space reference-relative poses."""
    final = evaluate_graph(blueprint, anim, time)
    poses: dict[str, FaceBonePose] = {}
    for bone_index, entry in enumerate(blueprint.bones):
        rotation, position, scale = _evaluate_bone(blueprint, bone_index, final)
        relative_rotation = rotation.multiply(entry.bone.rotation.inverse())
        reference = entry.bone
        poses[blueprint.strip_bone_name(entry.bone.name)] = FaceBonePose(
            blueprint.strip_bone_name(entry.bone.name),
            (
                relative_rotation.x,
                relative_rotation.z,
                relative_rotation.y,
                -relative_rotation.w,
            ),
            (
                (position[0] - reference.position[0]) / 100.0,
                (position[2] - reference.position[2]) / 100.0,
                (position[1] - reference.position[1]) / 100.0,
            ),
            (scale[0], scale[1], scale[2]),
        )
    return poses


# ---------------------------------------------------------------------------
# Canonical digest (shared with the C++ port)


def _put_str(target: bytearray, text: str) -> None:
    raw = text.encode("utf-8")
    target += struct.pack("<I", len(raw))
    target += raw


def _put_f32(target: bytearray, value: float) -> None:
    target += struct.pack("<f", value)


def _put_i32(target: bytearray, value: int) -> None:
    target += struct.pack("<i", value)


def canonical_fxe_bytes(anim_set: FxAnimSet) -> bytes:
    out = bytearray()
    _put_str(out, anim_set.name)
    _put_str(out, anim_set.owning_actor)
    _put_str(out, anim_set.group_name)
    _put_i32(out, len(anim_set.anims))
    for anim in anim_set.anims:
        _put_str(out, anim.name)
        _put_i32(out, len(anim.curves))
        for curve in anim.curves:
            _put_str(out, curve.name)
            _put_i32(out, curve.interpolation_type)
            _put_i32(out, len(curve.keys))
            for key in curve.keys:
                for value in key:
                    _put_f32(out, value)
        _put_i32(out, len(anim.values))
        for name, value in anim.values:
            _put_str(out, name)
            _put_f32(out, value)
    return bytes(out)


def canonical_fxa_bytes(blueprint: FxActorBlueprint) -> bytes:
    out = bytearray()
    _put_str(out, blueprint.name)
    _put_i32(out, len(blueprint.bones))
    for entry in blueprint.bones:
        _put_str(out, entry.bone.name)
        for value in entry.bone.position + (entry.bone.rotation.w, entry.bone.rotation.x,
                                            entry.bone.rotation.y, entry.bone.rotation.z) + entry.bone.scale:
            _put_f32(out, value)
        _put_i32(out, len(entry.poses))
        for pose in entry.poses:
            _put_i32(out, pose.node_index)
            _put_str(out, pose.bone.name)
            for value in pose.bone.position:
                _put_f32(out, value)
        _put_i32(out, entry.index)
        _put_f32(out, entry.default_weight)
    _put_i32(out, len(blueprint.graph))
    for node in blueprint.graph:
        _put_i32(out, node.node_type)
        _put_str(out, node.name)
        for value in (node.minimum, node.one_over_minimum, node.maximum, node.one_over_maximum):
            _put_f32(out, value)
        _put_i32(out, node.operation)
        _put_i32(out, len(node.links))
        for link in node.links:
            _put_i32(out, link.node_index)
            _put_i32(out, link.link_fn_type)
            _put_i32(out, len(link.params))
            for value in link.params:
                _put_f32(out, value)
        _put_i32(out, len(node.properties))
        for prop in node.properties:
            _put_str(out, prop.name)
            _put_i32(out, prop.property_type)
            _put_i32(out, prop.integer_property)
            _put_f32(out, prop.real_property)
            _put_i32(out, len(prop.strings))
            for text in prop.strings:
                _put_str(out, text)
    _put_i32(out, len(blueprint.phoneme_records))
    for phoneme, name, weight in blueprint.phoneme_records:
        _put_i32(out, phoneme)
        _put_str(out, name)
        _put_f32(out, weight)
    _put_i32(out, len(blueprint.phoneme_names))
    for name in blueprint.phoneme_names:
        _put_str(out, name)
    return bytes(out)


def canonical_pose_bytes(poses: dict[str, FaceBonePose]) -> bytes:
    out = bytearray()
    for name in sorted(poses):
        pose = poses[name]
        _put_str(out, name)
        for value in pose.rotation + pose.translation:
            _put_f32(out, value)
    return bytes(out)


def fnv1a64(data: bytes) -> int:
    digest = 1469598103934665603
    for byte in data:
        digest ^= byte
        digest = (digest * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return digest


def digest_bytes(data: bytes) -> str:
    return f"{fnv1a64(data):016x}"


# ---------------------------------------------------------------------------
# CLI


def main(argv: list[str] | None = None) -> int:
    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (read-only)")
    parser.add_argument("--fxa", default="humanfemale.fxa")
    parser.add_argument("--fxe", default="113410_m.fxe")
    parser.add_argument("--time", type=float, default=0.0)
    args = parser.parse_args(argv)
    manager = ResourceManager(args.root, use_cache=True, index_loose=True)
    fxa = read_fxa_bytes(manager.read_resolution(manager.resolve(args.fxa)))
    fxe = read_fxe_bytes(manager.read_resolution(manager.resolve(args.fxe)))
    print(
        "fxa",
        fxa.name,
        digest_bytes(canonical_fxa_bytes(fxa)),
        "bones",
        len(fxa.bones),
        "graph",
        len(fxa.graph),
    )
    print(
        "fxe",
        fxe.name,
        digest_bytes(canonical_fxe_bytes(fxe)),
        "agroup",
        fxe.group_name,
        "owner",
        fxe.owning_actor,
    )
    for anim in fxe.anims:
        print(
            "anim",
            anim.name,
            "curves",
            len(anim.curves),
            "start",
            f"{anim.start_time:.6f}",
            "end",
            f"{anim.end_time:.6f}",
        )
    if fxe.anims:
        poses = evaluate_bone_poses(fxa, fxe.anims[0], args.time)
        print("pose", f"{args.time:.6f}", digest_bytes(canonical_pose_bytes(poses)))
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
