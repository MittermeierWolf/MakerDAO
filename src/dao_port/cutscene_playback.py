"""Sample a cutscene stage at a given time (camera, actors, active clips).

This is the playback oracle for the ``.cut`` action tracks (phase 44):

* actor transforms -- origin (``0x145e``/``0x145f``) plus ``ActionMoveSpline``
  (type 17, local offset rotated by the origin orientation) and
  ``ActionRotate`` (type 18, yaw/pitch/roll in degrees composed with the origin
  orientation).  ``ActionJumpToPlace`` (type 25) overrides the placement with a
  named ``.stg`` placement while active.
* stage transform -- the area's ``StageList`` object matching the cut's
  ``.stg`` resref gives the stage's world position/orientation; local stage
  coordinates map to world with ``pos + Rotate(ori, local)``.
* active camera -- ``ActionMakeActiveCamera`` (type 11, ``0x15ea`` actor id) on
  any actor switches the camera; the latest event at or before ``t`` wins.
  ``ActionCameraFOV`` (type 13, curve 0) gives the FOV in degrees.
* animations -- ``ActionPlayAnimation`` (type 4) names a ``.cub`` node
  (``0x1518``), with speed (``0x151a``), clip start offset (``0x151b``) and a
  0..100 weight curve (curve 0); active while ``start <= t <= stop``.  Clip
  time is ``speed * clamp(t - start, 0, stop - start - 0.001) + offset``.

The sampling model follows the engine's action semantics as recorded in
docs/reverse-engineering/phase-44-cutscene-playback.md.  Evaluated floats are
quantized to 1e-5 in the digest so the Python oracle and the C++ port compare
equal despite libm rounding.
"""

from __future__ import annotations

import math
import struct as _struct
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

from .curve import slope_at, value_at
from .cutscene import CutActor, CutScene, CutTrack, read_cut_bytes
from .stage import Stage, StageCamera, read_stage_bytes

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

# Action type ids (``CutsceneActionType``, phase 44).
ACTION_ANIMATION = 4
ACTION_ACTIVE_CAMERA = 11
ACTION_CAMERA_FOV = 13
ACTION_MOVE_SPLINE = 17
ACTION_ROTATE = 18
ACTION_ORIENTATION_FOLLOWS_CURVE = 39
ACTION_JUMP_TO_CAMERA = 24
ACTION_JUMP_TO_PLACE = 25
ACTION_SNAP_TO_WALKMESH = 38
ACTION_FRAME_BUFFER_EFFECT = 19
ACTION_CHANGE_VISIBILITY = 32
ACTION_SPEAK_LINE = 23
ACTION_HEADTRACKING = 28

_TIME_EPSILON = 0.0001


@dataclass(frozen=True)
class ClipSample:
    track_index: int
    clip: str
    clip_time: float
    weight: float


@dataclass(frozen=True)
class HeadtrackSample:
    target_actor_id: int = -1
    turn_speed: float = 1.0
    realign_start: bool = False
    realign_cont: bool = False


@dataclass(frozen=True)
class ActorSample:
    index: int
    tag: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    clips: tuple[ClipSample, ...]
    pose_clip: str = ""
    pose_speed: float = 0.0
    previous_pose: int = -1
    transition_delay: float = 0.0
    visible: bool = True
    speak_strref: int = 0
    speak_lipsync_set: str = ""
    speak_vo_bank: str = ""
    headtrack: HeadtrackSample | None = None


@dataclass(frozen=True)
class PlaybackSample:
    time: float
    camera_index: int
    camera_position: tuple[float, float, float]
    camera_orientation: tuple[float, float, float, float]
    camera_fov: float
    actors: tuple[ActorSample, ...]
    fade_active: bool = False
    fade_colour: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    # Conversation::cameraTurnOffset to hand off after this cut: the
    # conversationTurnOffset input scaled by (1 - t/3) while t <= 3, plus
    # active camera-shake type-1 deltas added by ActionShake::Update.
    conversation_camera_turn_offset: tuple[float, float, float] = (0.0, 0.0, 0.0)
    digest: int = 0


def quat_mul(
    a: tuple[float, float, float, float], b: tuple[float, float, float, float]
) -> tuple[float, float, float, float]:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def quat_rotate(
    q: tuple[float, float, float, float], v: tuple[float, float, float]
) -> tuple[float, float, float]:
    x, y, z, w = q
    vx, vy, vz = v
    # v' = v + 2 * cross(q.xyz, cross(q.xyz, v) + w * v)
    cx = y * vz - z * vy
    cy = z * vx - x * vz
    cz = x * vy - y * vx
    cx += w * vx
    cy += w * vy
    cz += w * vz
    return (
        vx + 2.0 * (y * cz - z * cy),
        vy + 2.0 * (z * cx - x * cz),
        vz + 2.0 * (x * cy - y * cx),
    )


def axis_angle(axis: tuple[float, float, float], degrees: float) -> tuple[float, float, float, float]:
    half = math.radians(degrees) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def yaw_pitch_roll(
    yaw: float, pitch: float, roll: float
) -> tuple[float, float, float, float]:
    """Engine convention (observed): Rz(yaw) * Rx(pitch) * Ry(roll), in degrees."""

    qz = axis_angle((0.0, 0.0, 1.0), yaw)
    qx = axis_angle((1.0, 0.0, 0.0), pitch)
    qy = axis_angle((0.0, 1.0, 0.0), roll)
    return quat_mul(quat_mul(qz, qx), qy)


def add3(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub3(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def quat_conjugate(
    q: tuple[float, float, float, float],
) -> tuple[float, float, float, float]:
    return (-q[0], -q[1], -q[2], q[3])


def _snap_to_walkmesh(
    ground_height: Callable[[float, float, float], float | None] | None,
    position: tuple[float, float, float],
) -> tuple[float, float, float]:
    """``Actor::SnapToWalkmesh``: trace 2 m then 100 km down, keep the hit z."""

    if ground_height is None:
        return position
    height = ground_height(position[0], position[1], position[2] + 2.0)
    if height is None:
        height = ground_height(position[0], position[1], position[2] + 100000.0)
    if height is None:
        return position
    return (position[0], position[1], float(height))


def _quat_slerp(
    a: tuple[float, float, float, float], b: tuple[float, float, float, float], t: float
) -> tuple[float, float, float, float]:
    dot = sum(a[i] * b[i] for i in range(4))
    if dot < 0.0:
        b = tuple(-component for component in b)
        dot = -dot
    if dot > 0.9995:
        blended = tuple((1.0 - t) * a[i] + t * b[i] for i in range(4))
        norm = math.sqrt(sum(component * component for component in blended))
        return tuple(component / norm for component in blended) if norm > 1e-12 else (0.0, 0.0, 0.0, 1.0)
    dot = max(-1.0, min(1.0, dot))
    theta = math.acos(dot)
    sin_theta = math.sin(theta)
    weight_a = math.sin((1.0 - t) * theta) / sin_theta
    weight_b = math.sin(t * theta) / sin_theta
    return tuple(weight_a * a[i] + weight_b * b[i] for i in range(4))


def _sample_vector_keys(flat: tuple[float, ...], t: float) -> tuple[float, float, float]:
    count = len(flat) // 4
    if count <= 0:
        return (0.0, 0.0, 0.0)

    def value_of(index: int) -> tuple[float, float, float]:
        base = index * 4
        return (flat[base + 1], flat[base + 2], flat[base + 3])

    if t < flat[0] or count == 1:
        return value_of(0)
    for index in range(1, count):
        current_time = flat[index * 4]
        if current_time > t:
            prev_time = flat[(index - 1) * 4]
            span = current_time - prev_time
            alpha = 0.0 if span <= 0.0 else (t - prev_time) / span
            first = value_of(index - 1)
            second = value_of(index)
            return tuple(first[i] + (second[i] - first[i]) * alpha for i in range(3))
    return value_of(count - 1)


def _sample_rotation_keys(flat: tuple[float, ...], t: float) -> tuple[float, float, float, float]:
    count = len(flat) // 5
    if count <= 0:
        return (0.0, 0.0, 0.0, 1.0)

    def value_of(index: int) -> tuple[float, float, float, float]:
        base = index * 5
        return (flat[base + 1], flat[base + 2], flat[base + 3], flat[base + 4])

    if t < flat[0] or count == 1:
        return value_of(0)
    for index in range(1, count):
        current_time = flat[index * 5]
        if current_time > t:
            prev_time = flat[(index - 1) * 5]
            span = current_time - prev_time
            alpha = 0.0 if span <= 0.0 else (t - prev_time) / span
            return _quat_slerp(value_of(index - 1), value_of(index), alpha)
    return value_of(count - 1)


def active_at(track: CutTrack, t: float) -> bool:
    return track.start <= t + _TIME_EPSILON and track.end >= t - _TIME_EPSILON


def _curve(track: CutTrack, index: int, t: float) -> float:
    if index >= len(track.curves):
        return 0.0
    return value_at(track.curves[index], t)


def _curve_or(track: CutTrack, index: int, t: float, default: float) -> float:
    if index >= len(track.curves):
        return default
    return value_at(track.curves[index], t)


def stage_world_placement(
    manager, area_name: str, stage_name: str
) -> tuple[tuple[float, float, float], tuple[float, float, float, float], str]:
    """Find the ARE stage object matching ``stage_name``; identity if absent."""

    identity = ((0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), "")
    if not area_name:
        return identity
    name = area_name if area_name.lower().endswith(".are") else area_name + ".are"
    resolution = manager.resolve(name)
    if resolution.winner is None:
        return identity
    try:
        from .area_objects import read_area_objects

        objects = read_area_objects(manager.read_resolution(resolution))
    except Exception:  # noqa: BLE001 - absent/invalid area leaves identity
        return identity
    wanted = stage_name.lower()
    if wanted.endswith(".stg"):
        wanted = wanted[:-4]
    if not wanted:
        return identity
    for item in objects.objects:
        if item.kind != "stage":
            continue
        template = (item.template_resref or "").lower()
        tag = (item.tag or "").lower()
        if template == wanted or tag == wanted:
            return (item.position, item.orientation, stage_name or template)
    return identity


def load_stage(manager, stage_name: str) -> Stage | None:
    if not stage_name:
        return None
    name = stage_name if stage_name.lower().endswith(".stg") else stage_name + ".stg"
    resolution = manager.resolve(name)
    if resolution.winner is None:
        return None
    return read_stage_bytes(manager.read_resolution(resolution))


def _stage_camera_rig(scene: CutScene, stage: Stage | None, track: CutTrack) -> StageCamera | None:
    """Resolve an ``ActionJumpToCamera`` rig tag (``InitStageCamera``).

    The track name is normally a ``CAMR`` tag.  With ``camera_default``
    (``0x15c2``) it names a ``PLAC`` place and the rig is that place's
    ``default_camera``; with ``camera_henchman`` (``0x15c3``) the rig is the
    default camera of the first ``ActionJumpToPlace`` place of the henchman
    actor (``henchman_tag``).  Unknown names resolve to no rig.
    """

    if stage is None:
        return None
    if track.camera_henchman:
        name = ""
        wanted = scene.henchman_tag.lower()
        if wanted:
            for other in scene.actors:
                tag = other.tag.lower()
                suffix = tag.split(":", 1)[1] if ":" in tag else tag
                if tag == wanted or suffix == wanted:
                    for other_track in other.tracks:
                        if other_track.type_id == ACTION_JUMP_TO_PLACE:
                            place = stage.place(other_track.target)
                            name = place.default_camera if place is not None else ""
                            break
                    break
        return stage.camera(name) if name else None
    if track.camera_default:
        place = stage.place(track.target)
        name = place.default_camera if place is not None else ""
        return stage.camera(name) if name else None
    return stage.camera(track.target)


def _axis_angle_radians(
    axis: tuple[float, float, float], radians: float
) -> tuple[float, float, float, float]:
    half = radians * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def _stage_place_position(
    stage: Stage | None, tag: str
) -> tuple[float, float, float]:
    place = stage.place(tag) if stage is not None else None
    return place.position if place is not None else (0.0, 0.0, 0.0)


def _find_actor_jumped_to_place(
    scene: CutScene, tag: str, time: float
) -> CutActor | None:
    """``CutscenePlayer::FindActorJumpedToPlaceAt``: latest JumpToPlace actor."""

    best = 0.0
    result: CutActor | None = None
    for actor in scene.actors:
        for track in actor.tracks:
            if (
                track.type_id == ACTION_JUMP_TO_PLACE
                and track.target == tag
                and time >= track.start
                and track.end >= best
            ):
                best = track.end
                result = actor
    return result


def _ground_delta(
    stage: Stage | None,
    stage_position: tuple[float, float, float],
    stage_orientation: tuple[float, float, float, float],
    tag: str,
    ground_height: Callable[[float, float, float], float | None] | None,
) -> float:
    """``Action::GetGroundDelta``: how far the place pose sits above ground."""

    if ground_height is None:
        return 0.0
    local = _stage_place_position(stage, tag)
    world = add3(stage_position, quat_rotate(stage_orientation, local))
    snapped = _snap_to_walkmesh(ground_height, world)
    return snapped[2] - world[2]


def _apply_camera_look_at(
    scene: CutScene,
    stage: Stage | None,
    stage_position: tuple[float, float, float],
    stage_orientation: tuple[float, float, float, float],
    track: CutTrack,
    rig: StageCamera,
    world_pos: tuple[float, float, float],
    world_ori: tuple[float, float, float, float],
    ground_height: Callable[[float, float, float], float | None] | None,
    actor_height: Callable[[CutActor], float] | None,
) -> tuple[
    tuple[float, float, float], tuple[float, float, float, float], bool
]:
    """Engine ``ApplyLookAtPitch`` (type 2) / ``ApplyLookAtHeight`` (1/3)."""

    height_of = actor_height if actor_height is not None else (lambda _actor: 1.75)
    look_type = rig.looking_at_type
    start = track.start
    if look_type == 2:
        target = _find_actor_jumped_to_place(scene, rig.looking_at_primary, start)
        source = _find_actor_jumped_to_place(scene, rig.looking_from, start)
        if target is None or source is None:
            return world_pos, world_ori, False
        target_ground = _ground_delta(
            stage, stage_position, stage_orientation, rig.looking_at_primary, ground_height
        )
        source_ground = _ground_delta(
            stage, stage_position, stage_orientation, rig.looking_from, ground_height
        )
        target_place = _stage_place_position(stage, rig.looking_at_primary)
        source_place = _stage_place_position(stage, rig.looking_from)
        target_world = add3(stage_position, quat_rotate(stage_orientation, target_place))
        source_world = add3(stage_position, quat_rotate(stage_orientation, source_place))
        dz = world_pos[2] - source_world[2]
        to_target = sub3(target_world, world_pos)
        ratio = height_of(source) / 1.75
        product = dz * ratio
        dz = (product - dz) + source_ground
        y_axis = quat_rotate(world_ori, (0.0, 1.0, 0.0))
        denominator = y_axis[0] * y_axis[0] + y_axis[1] * y_axis[1] + y_axis[2] * y_axis[2]
        if denominator != 0.0:
            factor = (
                to_target[0] * y_axis[0]
                + to_target[1] * y_axis[1]
                + to_target[2] * y_axis[2]
            ) / denominator
            projected = (y_axis[0] * factor, y_axis[1] * factor, y_axis[2] * factor)
        else:
            projected = (0.0, 0.0, 0.0)
        target_offset = height_of(target) - 1.75 + target_ground
        delta = target_offset - dz
        distance = math.hypot(projected[0], projected[1])
        if distance > 0.0:
            angle = math.atan(delta / distance)
        elif delta > 0.0:
            angle = math.pi * 0.5
        elif delta < 0.0:
            angle = -math.pi * 0.5
        else:
            angle = 0.0
        x_axis = quat_rotate(world_ori, (1.0, 0.0, 0.0))
        pitch = _axis_angle_radians(x_axis, angle)
        world_ori = quat_mul(pitch, world_ori)
        world_pos = (world_pos[0], world_pos[1], world_pos[2] + dz)
        return world_pos, world_ori, True
    if look_type in (1, 3):
        total = 0.0
        count = 0
        primary = rig.looking_at_primary
        primary_actor = _find_actor_jumped_to_place(scene, primary, start)
        if primary_actor is not None:
            total = _ground_delta(
                stage, stage_position, stage_orientation, primary, ground_height
            ) + total
            if look_type == 1:
                total = height_of(primary_actor) - 1.75 + total
            count = 1
        for secondary in rig.looking_at_secondary.split():
            found = _find_actor_jumped_to_place(scene, secondary, start)
            if found is not None:
                total = _ground_delta(
                    stage, stage_position, stage_orientation, secondary, ground_height
                ) + total
                if look_type == 1:
                    total = height_of(found) - 1.75 + total
                count += 1
        if count == 0:
            return world_pos, world_ori, False
        return (
            (world_pos[0], world_pos[1], world_pos[2] + total / count),
            world_ori,
            True,
        )
    return world_pos, world_ori, False


def _look_at_orientation(
    position: tuple[float, float, float], target: tuple[float, float, float]
) -> tuple[float, float, float, float]:
    """Z-axis yaw facing ``target`` from ``position`` (engine ``ToAngle``)."""

    dx = target[0] - position[0]
    dy = target[1] - position[1]
    angle = math.atan2(-dx, dy) * (180.0 / 3.14159) * 0.017453279346227646
    half = angle * 0.5
    return (0.0, 0.0, math.sin(half), math.cos(half))


def _actor_placement(
    scene: CutScene, actor: CutActor, stage: Stage | None, t: float
) -> tuple[
    tuple[float, float, float],
    tuple[float, float, float, float],
    CutTrack | None,
]:
    placement_track: CutTrack | None = None
    for track in actor.tracks:
        if (
            track.type_id in (ACTION_JUMP_TO_PLACE, ACTION_JUMP_TO_CAMERA)
            and active_at(track, t)
        ):
            placement_track = track
    pos = actor.origin_pos
    ori = actor.origin_ori
    if placement_track is not None:
        if placement_track.type_id == ACTION_JUMP_TO_PLACE:
            place = stage.place(placement_track.target) if stage is not None else None
            if place is not None:
                pos = place.position
                ori = place.orientation
                if placement_track.look_at and stage is not None:
                    look = stage.place(placement_track.look_at)
                    if look is not None:
                        ori = _look_at_orientation(pos, look.position)
            else:
                pos = (0.0, 0.0, 0.0)
                ori = (0.0, 0.0, 0.0, 1.0)
        else:
            rig = _stage_camera_rig(scene, stage, placement_track)
            if rig is not None:
                pos = rig.position
                ori = rig.orientation
            else:
                pos = (0.0, 0.0, 0.0)
                ori = (0.0, 0.0, 0.0, 1.0)
    else:
        for track in actor.tracks:
            if track.type_id == ACTION_MOVE_SPLINE and active_at(track, t):
                offset = (
                    _curve_or(track, 0, t, 0.0),
                    _curve_or(track, 1, t, 0.0),
                    _curve_or(track, 2, t, 0.0),
                )
                pos = add3(actor.origin_pos, quat_rotate(actor.origin_ori, offset))
        for track in actor.tracks:
            if track.type_id == ACTION_ROTATE and active_at(track, t):
                yaw = _curve_or(track, 0, t, 0.0)
                pitch = _curve_or(track, 1, t, 0.0)
                roll = _curve_or(track, 2, t, 0.0)
                ori = quat_mul(actor.origin_ori, yaw_pitch_roll(yaw, pitch, roll))
    # ActionMoveSpline also records travelSlope = SlopeAt(curve 0..2) and
    # ActionOrientationFollowsCurve (category 13) turns the stage-local
    # orientation to ToAngle(travelSlope).
    travel_slope = (0.0, 0.0, 0.0)
    for track in actor.tracks:
        if track.type_id != ACTION_MOVE_SPLINE or track.start > t + 0.0001:
            continue
        if not active_at(track, t) and track.end >= t:
            continue
        sample_time = min(max(t, track.start), track.end)
        travel_slope = (
            slope_at(track.curves[0], sample_time) if len(track.curves) > 0 else 0.0,
            slope_at(track.curves[1], sample_time) if len(track.curves) > 1 else 0.0,
            slope_at(track.curves[2], sample_time) if len(track.curves) > 2 else 0.0,
        )
    for track in actor.tracks:
        if track.type_id == ACTION_ORIENTATION_FOLLOWS_CURVE and active_at(track, t):
            angle = math.atan2(-travel_slope[0], travel_slope[1]) * (180.0 / 3.14159)
            ori = yaw_pitch_roll(angle, 0.0, 0.0)
    return pos, ori, placement_track


def _apply_gad(
    actor: CutActor,
    t: float,
    pos: tuple[float, float, float],
    ori: tuple[float, float, float, float],
) -> tuple[tuple[float, float, float], tuple[float, float, float, float]]:
    """ActionPlayAnimation GAD root motion (category 20, after placement)."""

    def has_gad(track: CutTrack) -> bool:
        return (
            track.type_id == ACTION_ANIMATION
            and track.play_gad != 0
            and len(track.gad_positions) >= 4
            and len(track.gad_rotations) >= 5
        )

    extended: list[tuple[float, tuple[float, float, float], tuple[float, float, float, float], bool]] = []

    def extended_orientation() -> tuple[float, float, float, float]:
        result = (0.0, 0.0, 0.0, 1.0)
        for weight, _offset, rotation, flag in extended:
            if flag and weight < 0.0:
                result = quat_mul(rotation, result)
        return result

    def add_extended(track: CutTrack) -> None:
        position = (
            track.gad_positions[-3],
            track.gad_positions[-2],
            track.gad_positions[-1],
        )
        rotation = (
            track.gad_rotations[-4],
            track.gad_rotations[-3],
            track.gad_rotations[-2],
            track.gad_rotations[-1],
        )
        position = quat_rotate(extended_orientation(), position)
        weight = -1.0
        if track.blend_gad != 0:
            weight = max(0.0, min(1.0, _curve_or(track, 0, t, 100.0) / 100.0))
        extended.append((weight, position, rotation, track.apply_future_gads != 0))

    ended = [
        (track.end, index, track)
        for index, track in enumerate(actor.tracks)
        if has_gad(track) and t > track.end + _TIME_EPSILON and track.extend_gad != 0
    ]
    ended.sort(key=lambda item: (item[0], item[1]))
    for _end, _index, track in ended:
        add_extended(track)

    blend_records: list[tuple[float, tuple[float, float, float], tuple[float, float, float, float]]] = []
    for track in actor.tracks:
        if not has_gad(track) or not active_at(track, t):
            continue
        duration = track.end - track.start
        local = t - track.start
        if track.extend_gad != 0 and local > duration - 1e-5:
            add_extended(track)
            continue
        offset = _sample_vector_keys(track.gad_positions, local)
        rotation = _sample_rotation_keys(track.gad_rotations, local)
        offset = quat_rotate(extended_orientation(), offset)
        if track.blend_gad != 0:
            weight = max(0.0, min(1.0, _curve_or(track, 0, t, 100.0) / 100.0))
            blend_records.append((weight, offset, rotation))
        else:
            pos = add3(pos, offset)
            ori = quat_mul(ori, rotation)
    for _weight, offset, rotation, _flag in extended:
        pos = add3(pos, offset)
        ori = quat_mul(rotation, ori)
    total_weight = sum(weight for weight, _offset, _rotation in blend_records)
    if total_weight > 1e-6:
        for weight, offset, rotation in blend_records:
            share = weight / total_weight
            pos = add3(pos, (offset[0] * share, offset[1] * share, offset[2] * share))
            q = _quat_slerp((0.0, 0.0, 0.0, 1.0), rotation, share)
            ori = quat_mul(q, ori)
    return pos, ori


class _MsvcRand:
    """MSVC CRT rand(): state = state * 214013 + 2531011; (state >> 16) & 0x7fff."""

    def __init__(self, seed: int = 1) -> None:
        self.state = seed & 0xFFFFFFFF
        self.calls = 0

    def srand(self, seed: int) -> None:
        self.state = seed & 0xFFFFFFFF

    def rand(self) -> int:
        self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
        self.calls += 1
        return (self.state >> 16) & 0x7FFF

    def fill(self, count: int) -> list[float]:
        return [self.rand() / (32767 * 0.5) - 1.0 for _ in range(count)]


def _shake_cosine(a: float, b: float, x: float) -> float:
    radians = x * 3.14159265
    f = (1.0 - math.cos(radians)) * 0.5
    return f * b + a * (1.0 - f)


def _shake_gaussian_smooth(count: int, width: int, noise: list[float]) -> list[float]:
    out = [0.0] * count
    window_radius = width * 0.01
    sample_count = width * 2
    for i in range(count):
        window_end = i + width * 2
        total = 0.0
        j = i
        k = width
        while j < window_end:
            offset = k * 0.01
            normalized = offset / window_radius
            weight = math.exp(-(normalized * normalized))
            total += weight * noise[j]
            k -= 1
            j += 1
        out[i] = total / sample_count
    return out


def _shake_make_octave_noise(
    seed: int,
    frequency: float,
    correlated: bool,
    persistence: float,
    octaves: int,
    duration: float,
    count: int,
) -> list[float]:
    rng = _MsvcRand(seed)
    seeds = [rng.rand() for _ in range(octaves + 1)]
    table = [0.0] * count
    for k in range(octaves + 1):
        rng = _MsvcRand(seeds[k])
        freq = frequency * (2.0 ** k)
        amp = persistence ** k
        step = 1.0 / freq
        n = int(duration / step) + 2
        out = rng.fill(n)
        if correlated:
            copy = list(out)
            for j in range(1, n - 1):
                out[j] = copy[j - 1] * 0.25 + copy[j] * 0.5 + copy[j + 1] * 0.25
            out[0] = copy[0] * 0.75 + copy[1] * 0.25
            out[n - 1] = copy[n - 2] * 0.25 + copy[n - 1] * 0.75
        for j in range(count):
            t = j * 0.01
            idx = int(t / step)
            if idx + 1 >= n:
                idx = max(0, n - 2)
            table[j] += amp * _shake_cosine(out[idx], out[idx + 1], (t - idx * step) / step)
    return table


def _shake_make_noise(track: CutTrack) -> list[float]:
    duration = track.end - track.start
    n = 1 - int(duration / -0.01)
    noise_type = track.noise_type
    correlated = track.noise_correlated != 0
    out: list[float]
    if noise_type == 1:
        out = _shake_make_octave_noise(track.noise_seed, track.noise_frequency, correlated, 0.0,
                                       0, duration, n)
    elif noise_type == 2:
        samples_per_cycle = 1.0 / (track.noise_frequency * 0.01)
        octaves = int(math.log(samples_per_cycle) / math.log(2.0)) + 1
        octaves = min(100, max(3, octaves))
        out = _shake_make_octave_noise(track.noise_seed, track.noise_frequency, correlated,
                                       track.noise_roughness, octaves, duration, n)
    else:
        rng = _MsvcRand(track.noise_seed)
        if not correlated:
            out = rng.fill(n)
        else:
            width = int(1.0 / (track.noise_frequency * 0.01))
            if width <= 1:
                width = 1
            noise = rng.fill(n + width * 2)
            out = _shake_gaussian_smooth(n, width, noise)
    if track.ramp_in > 0.001:
        for i in range(n):
            time = i * 0.01
            if time < track.ramp_in:
                out[i] *= time / track.ramp_in
            else:
                break
    if track.ramp_out > 0.001:
        for i in range(n - 1, -1, -1):
            time = i * 0.01
            if time > duration - track.ramp_out:
                out[i] *= (duration - time) / track.ramp_out
            else:
                break
    return out


_SHAKE_TABLE_CACHE: dict[int, tuple[CutTrack, list[tuple[float, ...]]]] = {}


def _shake_tables(track: CutTrack) -> list[tuple[float, ...]]:
    cached = _SHAKE_TABLE_CACHE.get(id(track))
    if cached is not None and cached[0] is track:
        return cached[1]
    base = _shake_make_noise(track)
    tables: list[tuple[float, ...]] = []
    for index, curve in enumerate(track.curves):
        tables.append(tuple(value * value_at(curve, j * 0.01) for j, value in enumerate(base)))
    if len(_SHAKE_TABLE_CACHE) >= 64:
        _SHAKE_TABLE_CACHE.pop(next(iter(_SHAKE_TABLE_CACHE)))
    _SHAKE_TABLE_CACHE[id(track)] = (track, tables)
    return tables


def _shake_delta(track: CutTrack, t: float) -> tuple[float, float, float] | None:
    if track.type_id != 20 or track.shake_type not in (1, 2):
        return None
    if not active_at(track, t):
        return None
    tables = _shake_tables(track)
    if len(tables) < 3:
        return None
    index = int((t - track.start) / 0.01)
    count = len(tables[0])
    if count == 0:
        return None
    index = max(0, min(count - 1, index))
    return (tables[0][index], tables[1][index], tables[2][index])


def _apply_shake(
    actor: CutActor,
    t: float,
    pos: tuple[float, float, float],
    ori: tuple[float, float, float, float],
    stage_orientation: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0),
) -> tuple[tuple[float, float, float], tuple[float, float, float, float]]:
    for track in actor.tracks:
        if track.type_id != 20 or track.shake_type not in (1, 2):
            continue
        delta = _shake_delta(track, t)
        if delta is None:
            continue
        if track.shake_type == 1:
            ori = quat_mul(ori, yaw_pitch_roll(delta[0], delta[1], delta[2]))
        else:
            pos = add3(pos, quat_rotate(stage_orientation, delta))
    return pos, ori


def _clip_is_additive_name(clip: str) -> bool:
    """Cheap .ani-additive classifier for the shipped cut clips.

    Face (``cs_male.f_*`` / ``mh.f_*``) and eye/look (``mh_o.*``) clips are
    flagged additive in their .ani header; ActionPlayAnimation treats
    override/additive actions specially (they never prune older clip records).
    Cut playback sampling is resource-free, so classify by the naming family;
    the viewer still uses the real .ani header flag when layering.
    """
    lowered = clip.lower()
    return ".f_" in lowered or lowered.startswith("mh_o.")


def _animation_tracks(actor: CutActor) -> list[CutTrack]:
    return [
        track
        for track in actor.tracks
        if track.type_id == ACTION_ANIMATION and track.clip
    ]


def _clip_record_removed(track: CutTrack, t: float,
                         animation_tracks: list[CutTrack]) -> bool:
    """ActionPlayAnimation::RemoveAnimationsNotCovering for a finished record.

    A non-additive animation action that is active later calls
    ``RemoveAnimationsNotCovering(start + tLocal)`` every frame and drops clip
    records that do not cover the current cut time.  A zero/finite track record
    therefore persists after its Stop only until a later non-additive action
    starts running (for the Human Noble intro this holds the fader base at
    frame 0 until 45.067 s and keeps the opened door open from 29.267 s to
    32.267 s before ``prp_door_dbl.opentoclose`` runs).
    """
    for other in animation_tracks:
        if other is track:
            continue
        if _clip_is_additive_name(other.clip):
            continue
        if other.start <= t + _TIME_EPSILON and other.end > track.end:
            return True
    return False


def _actor_clips(actor: CutActor, t: float) -> tuple[ClipSample, ...]:
    clips: list[ClipSample] = []
    animation_tracks = _animation_tracks(actor)
    for track_index, track in enumerate(actor.tracks):
        if track.type_id != ACTION_ANIMATION or not track.clip:
            continue
        # ActionPlayAnimation::Update only runs while start <= t <= stop, but
        # its clip record stays in the actor's animation tree afterwards:
        # - a zero-duration (Start == Stop) base track is seeded at tLocal=0
        #   and holds the clip at offset (frame 0) until a later non-additive
        #   action removes it;
        # - a finite track holds its last clamped sample (Stop - 0.001) until a
        #   later non-additive action removes it.
        # This is the engine behaviour extracted from Cutscene.cpp
        # Actor::Advance (start<=t<=stop) and ActionPlayAnimation::Update.
        zero_duration = track.end == track.start
        if t + _TIME_EPSILON < track.start:
            continue
        if zero_duration:
            if t > track.start + _TIME_EPSILON and _clip_record_removed(
                track, t, animation_tracks
            ):
                continue
            local = 0.0
            weight_time = track.start
        elif track.start <= t + _TIME_EPSILON and track.end >= t - _TIME_EPSILON:
            local = t - track.start
            duration = track.end - track.start
            last = duration - 0.001
            if last < local:
                local = last
            if local < 0.0:
                local = 0.0
            weight_time = t
        else:
            if _clip_record_removed(track, t, animation_tracks):
                continue
            local = track.end - track.start - 0.001
            if local < 0.0:
                local = 0.0
            weight_time = track.end
        clip_time = track.speed * local + track.offset
        weight = _curve_or(track, 0, weight_time, 100.0) / 100.0
        weight = max(0.0, min(1.0, weight))
        if weight <= 0.0:
            continue
        clips.append(
            ClipSample(
                track_index=track_index,
                clip=track.clip,
                clip_time=clip_time,
                weight=weight,
            )
        )
    return tuple(clips)


def sample(
    scene: CutScene,
    t: float,
    stage: Stage | None = None,
    stage_position: tuple[float, float, float] = (0.0, 0.0, 0.0),
    stage_orientation: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0),
    ground_height: Callable[[float, float, float], float | None] | None = None,
    actor_height: Callable[[CutActor], float] | None = None,
    conversation_turn_offset: tuple[float, float, float] = (0.0, 0.0, 0.0),
) -> PlaybackSample:
    camera_id: int | None = None
    for actor in scene.actors:
        for track in actor.tracks:
            if (
                track.type_id == ACTION_ACTIVE_CAMERA
                and track.active_camera >= 0
                and track.start <= t + _TIME_EPSILON
            ):
                camera_id = track.active_camera
    actor_samples: list[ActorSample] = []
    camera_actor: CutActor | None = None
    camera_position = (0.0, 0.0, 0.0)
    camera_orientation = (0.0, 0.0, 0.0, 1.0)
    camera_fov = 45.0
    conversation_out = (0.0, 0.0, 0.0)
    for actor in scene.actors:
        visible = True
        best_visible_time = -math.inf
        for track in actor.tracks:
            if (
                track.type_id == ACTION_CHANGE_VISIBILITY
                and track.start <= t + _TIME_EPSILON
                and track.start >= best_visible_time
            ):
                best_visible_time = track.start
                visible = track.visible != 0
        speak_strref = 0
        speak_lipsync = ""
        speak_vo = ""
        for track in actor.tracks:
            if track.type_id == ACTION_SPEAK_LINE and active_at(track, t):
                speak_strref = track.strref
                speak_lipsync = track.lipsync_set
                speak_vo = track.vo_bank
        headtrack: HeadtrackSample | None = None
        for track in actor.tracks:
            if track.type_id == ACTION_HEADTRACKING and active_at(track, t):
                headtrack = HeadtrackSample(
                    target_actor_id=track.headtrack_target,
                    turn_speed=track.headtrack_speed,
                    realign_start=track.headtrack_realign_start != 0,
                    realign_cont=track.headtrack_realign_cont != 0,
                )
        local_pos, local_ori, placement_track = _actor_placement(scene, actor, stage, t)
        world_pos = add3(stage_position, quat_rotate(stage_orientation, local_pos))
        world_ori = quat_mul(stage_orientation, local_ori)
        if (
            placement_track is not None
            and placement_track.type_id == ACTION_JUMP_TO_PLACE
            and ground_height is not None
        ):
            snapped = _snap_to_walkmesh(ground_height, world_pos)
            if snapped != world_pos:
                local_pos = quat_rotate(
                    quat_conjugate(stage_orientation), sub3(snapped, stage_position)
                )
                world_pos = snapped
        if placement_track is not None and placement_track.type_id == ACTION_JUMP_TO_CAMERA:
            rig = _stage_camera_rig(scene, stage, placement_track)
            if rig is not None:
                amended_pos, amended_ori, modified = _apply_camera_look_at(
                    scene,
                    stage,
                    stage_position,
                    stage_orientation,
                    placement_track,
                    rig,
                    world_pos,
                    world_ori,
                    ground_height,
                    actor_height,
                )
                if modified:
                    world_pos = amended_pos
                    world_ori = amended_ori
                    local_pos = quat_rotate(
                        quat_conjugate(stage_orientation), sub3(world_pos, stage_position)
                    )
                    local_ori = quat_mul(quat_conjugate(stage_orientation), world_ori)
        local_pos, local_ori = _apply_gad(actor, t, local_pos, local_ori)
        world_pos = add3(stage_position, quat_rotate(stage_orientation, local_pos))
        world_ori = quat_mul(stage_orientation, local_ori)
        snap_active = any(
            track.type_id == ACTION_SNAP_TO_WALKMESH and active_at(track, t)
            for track in actor.tracks
        )
        if snap_active and ground_height is not None:
            world_pos = _snap_to_walkmesh(ground_height, world_pos)
        # Category 50 boundary (Actor::UpdateBetweenCategories): the active
        # camera actor hands the previous conversation turn offset back into
        # the conversation while t <= 3 s: first the scaled offset is applied
        # to the camera orientation, then active shake type-1 deltas are
        # added to the conversation offset (ActionShake::Update).
        if camera_id is not None and actor.index == camera_id:
            conversation_out = (0.0, 0.0, 0.0)
            if t <= 3.0:
                scale = 1.0 - t / 3.0
                offset = (
                    conversation_turn_offset[0] * scale,
                    conversation_turn_offset[1] * scale,
                    conversation_turn_offset[2] * scale,
                )
                conversation_out = offset
                if offset != (0.0, 0.0, 0.0):
                    world_ori = quat_mul(
                        world_ori, yaw_pitch_roll(offset[0], offset[1], offset[2])
                    )
            for track in actor.tracks:
                if track.type_id == 20 and track.shake_type == 1:
                    delta = _shake_delta(track, t)
                    if delta is not None:
                        conversation_out = add3(conversation_out, delta)
        world_pos, world_ori = _apply_shake(
            actor, t, world_pos, world_ori, stage_orientation
        )
        actor_samples.append(
            ActorSample(
                index=actor.index,
                tag=actor.tag,
                position=world_pos,
                orientation=world_ori,
                clips=_actor_clips(actor, t),
                pose_clip=f"pose_{actor.pose}" if actor.pose != -1 else "",
                pose_speed=actor.pose_speed if actor.pose != -1 else 0.0,
                previous_pose=actor.previous_pose if actor.pose != -1 else -1,
                transition_delay=actor.transition_delay if actor.pose != -1 else 0.0,
                visible=visible,
                speak_strref=speak_strref,
                speak_lipsync_set=speak_lipsync,
                speak_vo_bank=speak_vo,
                headtrack=headtrack,
            )
        )
        if camera_id is not None and actor.index == camera_id and camera_actor is None:
            camera_actor = actor
            camera_position = world_pos
            camera_orientation = world_ori
            camera_fov = 45.0
            for track in actor.tracks:
                if track.type_id == ACTION_CAMERA_FOV and active_at(track, t):
                    camera_fov = _curve_or(track, 0, t, 45.0)
            for track in actor.tracks:
                if track.type_id == ACTION_JUMP_TO_CAMERA and active_at(track, t):
                    rig = _stage_camera_rig(scene, stage, track)
                    camera_fov = rig.fov if rig is not None else 60.0
    # Screen frame-buffer effects: enabled for the master actor or the active
    # camera actor (ActionFrameBufferEffect::Update).  ``da_colorfade`` fades a
    # colour over the scene: StartColour/EndColour (RGBA) are lerped by
    # clamp(tLocal / TimeToFade), where tLocal is time since the track start.
    fade_active = False
    fade_colour = (0.0, 0.0, 0.0, 0.0)
    for actor in scene.actors:
        eligible = actor.tag.lower() == "master" or (
            camera_id is not None and actor.index == camera_id
        )
        if not eligible:
            continue
        for track in actor.tracks:
            if (
                track.type_id != ACTION_FRAME_BUFFER_EFFECT
                or track.name.lower() != "da_colorfade"
                or not active_at(track, t)
            ):
                continue
            start = [0.0, 0.0, 0.0, 0.0]
            end = [0.0, 0.0, 0.0, 0.0]
            time_to_fade = 0.0
            for param in track.params:
                value = param.value
                if 0 <= param.curve_index < len(track.curves):
                    value = value_at(track.curves[param.curve_index], t)
                if param.name == "StartColour" and 0 <= param.vector_index < 4:
                    start[param.vector_index] = value
                elif param.name == "EndColour" and 0 <= param.vector_index < 4:
                    end[param.vector_index] = value
                elif param.name == "TimeToFade":
                    time_to_fade = value
            local = t - track.start
            fraction = (
                1.0
                if time_to_fade <= 1e-6
                else max(0.0, min(1.0, local / time_to_fade))
            )
            fade_active = True
            fade_colour = (
                start[0] + (end[0] - start[0]) * fraction,
                start[1] + (end[1] - start[1]) * fraction,
                start[2] + (end[2] - start[2]) * fraction,
                start[3] + (end[3] - start[3]) * fraction,
            )
    result = PlaybackSample(
        time=t,
        camera_index=camera_id if camera_id is not None else -1,
        camera_position=camera_position,
        camera_orientation=camera_orientation,
        camera_fov=camera_fov,
        actors=tuple(actor_samples),
        fade_active=fade_active,
        fade_colour=fade_colour,
        conversation_camera_turn_offset=conversation_out,
    )
    return PlaybackSample(
        time=result.time,
        camera_index=result.camera_index,
        camera_position=result.camera_position,
        camera_orientation=result.camera_orientation,
        camera_fov=result.camera_fov,
        actors=result.actors,
        fade_active=result.fade_active,
        fade_colour=result.fade_colour,
        conversation_camera_turn_offset=result.conversation_camera_turn_offset,
        digest=digest_sample(result),
    )


def _quantize(value: float) -> int:
    scaled = value * 100000.0
    if scaled >= 0.0:
        return int(math.floor(scaled + 0.5))
    return -int(math.floor(-scaled + 0.5))


def canonical_bytes(sample_value: PlaybackSample) -> bytes:
    buf = bytearray()

    def put_int(value: int) -> None:
        buf.extend(_struct.pack("<i", value))

    def put_quant(value: float) -> None:
        buf.extend(_struct.pack("<q", _quantize(value)))

    def put_str(text: str) -> None:
        encoded = text.encode("utf-8")
        put_int(len(encoded))
        buf.extend(encoded)

    put_int(sample_value.camera_index)
    for value in sample_value.camera_position:
        put_quant(value)
    for value in sample_value.camera_orientation:
        put_quant(value)
    put_quant(sample_value.camera_fov)
    for value in sample_value.conversation_camera_turn_offset:
        put_quant(value)
    put_int(1 if sample_value.fade_active else 0)
    for value in sample_value.fade_colour:
        put_quant(value)
    put_int(len(sample_value.actors))
    for actor in sample_value.actors:
        put_int(actor.index)
        put_str(actor.tag)
        for value in actor.position:
            put_quant(value)
        for value in actor.orientation:
            put_quant(value)
        put_int(len(actor.clips))
        for clip in actor.clips:
            put_int(clip.track_index)
            put_str(clip.clip)
            put_quant(clip.clip_time)
            put_quant(clip.weight)
        put_str(actor.pose_clip)
        put_quant(actor.pose_speed)
        put_int(actor.previous_pose)
        put_quant(actor.transition_delay)
        put_int(1 if actor.visible else 0)
        put_int(actor.speak_strref)
        put_str(actor.speak_lipsync_set)
        put_str(actor.speak_vo_bank)
        if actor.headtrack is None:
            put_int(0)
        else:
            put_int(1)
            put_int(actor.headtrack.target_actor_id)
            put_quant(actor.headtrack.turn_speed)
            put_int(1 if actor.headtrack.realign_start else 0)
            put_int(1 if actor.headtrack.realign_cont else 0)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest_sample(sample_value: PlaybackSample) -> int:
    return fnv1a64(canonical_bytes(sample_value))


def sample_cut(
    root: str | Path, cut_name: str, t: float
) -> tuple[CutScene, PlaybackSample]:
    from .resource_manager import ResourceManager

    manager = ResourceManager(root, use_cache=True)
    resolution = manager.resolve(cut_name)
    if resolution.winner is None:
        raise FileNotFoundError(cut_name)
    scene = read_cut_bytes(manager.read_resolution(resolution))
    stage = load_stage(manager, scene.stage)
    stage_pos, stage_ori, _ = stage_world_placement(manager, scene.area, scene.stage)
    return scene, sample(scene, t, stage, stage_pos, stage_ori)


def main() -> int:
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("cut")
    parser.add_argument("--time", type=float, default=0.0)
    args = parser.parse_args()
    cut_name = args.cut if args.cut.lower().endswith(".cut") else args.cut + ".cut"
    scene, sampled = sample_cut(args.root, cut_name, args.time)
    print(f"{cut_name} area={scene.area} stage={scene.stage} t={args.time}")
    print(
        f"camera id={sampled.camera_index} pos={tuple(round(v, 4) for v in sampled.camera_position)} "
        f"fov={sampled.camera_fov:.3f}"
    )
    for actor in sampled.actors:
        clips = ", ".join(
            f"{clip.clip}@{clip.clip_time:.3f}x{clip.weight:.2f}" for clip in actor.clips
        )
        print(
            f"  {actor.tag:24} id={actor.index:2} pos={tuple(round(v, 3) for v in actor.position)} "
            f"clips=[{clips}]"
        )
    print(f"digest={sampled.digest:016x}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
