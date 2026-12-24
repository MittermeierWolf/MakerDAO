"""Reader for Dragon Age ``.cut`` cutscene stages (GFF V4.0, type ``CUT`` V1.0).

A ``.cut`` top level describes one cutscene *stage*: the area it plays in
(``0xbc2``), the ``.stg`` stage template (``0x1399``), the ``.cub`` blend tree
(``0x138f``), the runtime/FPS, camera-LOD curves and the actors.

Each actor carries its origin and final transforms and a list of *actions*
(``0x1456`` slots).  An action is a typed track: ``0x14b4`` is the action type
(phase 44 maps the ids: 4 animation, 11 active camera, 13 camera FOV, 17 move
spline, 18 rotate, 19 frame-buffer effect, 20 shake, 23 speak line, 24/25 jump
to camera/place, 28 head tracking, 31 sound, 32 visibility, 38 snap to
walkmesh, ...), ``0x14b5``/``0x14b6`` its start/stop time, ``0x14b7`` its
curves and ``0x14b8`` its category/priority.

Curves (``CURV``) hold a base value (``0x14e6``), ``VERT`` keys
(``5370`` time / ``5371`` value) and ``TRAN`` segments (``5380`` kind, ``5381``
control 1, ``5382`` control 2).  Evaluation lives in ``curve.py``.

Observed layout (verified across the corpus; field names from the public GFF4
label table, see docs/reverse-engineering/phase-44-cutscene-playback.md):

* Top: ``0xbc2`` area, ``0x1388`` duration, ``0x1389`` end script, ``0x138f``
  ``.cub``, ``0x1393`` camera-LOD curves, ``0x1396/0x1397`` LOD origin,
  ``0x1398`` FPS, ``0x1399`` ``.stg`` stage, ``0x139a`` play-until-VO,
  ``0x139b`` area-required, ``0x139c`` shadow radius, ``0x13ba`` henchman tag,
  ``0x13ec`` resources, ``0x1450`` actors.
* Actor: ``0x2`` tag, ``0x1451`` id, ``0x1452`` template resname,
  ``0x1458`` creature, ``0x1459`` camera target, ``0x145b`` pose,
  ``0x145c`` pose speed, ``0x145d`` pose humanoid, ``0x145e`` origin pos,
  ``0x145f`` origin ori, ``0x1460`` mapping tag, ``0x1463`` previous pose,
  ``0x1464`` mapping required, ``0x1465`` final pos, ``0x1466`` final ori,
  ``0x1468`` LOD, ``0x146a`` model scale, ``0x1456`` action slots.
* Action: see module docstring + per-type fields in ``CutTrack``.
"""

from __future__ import annotations

import struct as _struct
from dataclasses import dataclass
from pathlib import Path
from typing import cast

from .gff4 import FieldValue, Struct, read_gff4_bytes

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

_L_AREA = 0xBC2
_L_DURATION = 0x1388
_L_END_SCRIPT = 0x1389
_L_CUB = 0x138F
_L_ANIMATIC = 0x1390
_L_CURVES = 0x1393
_L_LOD_POS = 0x1396
_L_LOD_ORI = 0x1397
_L_FPS = 0x1398
_L_STAGE = 0x1399
_L_PLAY_UNTIL_VO = 0x139A
_L_AREA_REQUIRED = 0x139B
_L_SHADOW_RADIUS = 0x139C
_L_HENCHMAN_TAG = 0x13BA
_L_RESOURCES = 0x13EC
_L_ACTORS = 0x1450

_A_TAG = 0x2
_A_INDEX = 0x1451
_A_TEMPLATE = 0x1452
_A_TRACKS = 0x1456
_A_CREATURE = 0x1458
_A_CAMERA_TARGET = 0x1459
_A_POSE = 0x145B
_A_POSE_SPEED = 0x145C
_A_POSE_HUMANOID = 0x145D
_A_ORIGIN_POS = 0x145E
_A_ORIGIN_ORI = 0x145F
_A_MAPPING_TAG = 0x1460
_A_TRANSITION_DELAY = 0x1462
_A_PREVIOUS_POSE = 0x1463
_A_MAPPING_REQUIRED = 0x1464
_A_FINAL_POS = 0x1465
_A_FINAL_ORI = 0x1466
_A_LOD = 0x1468
_A_MODEL_SCALE = 0x146A

_T_TYPE = 0x14B4
_T_START = 0x14B5
_T_END = 0x14B6
_T_CURVES = 0x14B7
_T_PRIORITY = 0x14B8
_T_NAME = 0x1591
_T_PARAMS = 0x1592

_P_NAME = 0x1593
_P_VALUE = 0x1594
_P_CURVE = 0x1595
_P_VECTOR = 0x1596

_T_TARGET = 0x1
_T_LOCSTRING = 0x16
_T_CLIP = 0x1518
_T_BLENDTREE = 0x1519
_T_SPEED = 0x151A
_T_OFFSET = 0x151B
_T_PLAY_GAD = 0x151D
_T_LINK_TO_MOVEMENT = 0x151F
_T_BLEND_GAD = 0x1522
_T_EXTEND_GAD = 0x1523
_T_APPLY_FUTURE_GADS = 0x1525
_T_SHAKE_TYPE = 0x15E0
_T_SHAKE_SEED = 0x15E3
_T_SHAKE_FREQUENCY = 0x15E4
_T_SHAKE_NOISE_TYPE = 0x15E5
_T_SHAKE_CORRELATED = 0x15E6
_T_SHAKE_ROUGHNESS = 0x15E7
_T_SHAKE_RAMP_IN = 0x15E8
_T_SHAKE_RAMP_OUT = 0x15E9
_T_GAD_POSITION = 0x1520
_T_GAD_ROTATION = 0x1521
_T_LOOK_AT = 0x15CC
_T_CAMERA_DEFAULT = 0x15C2
_T_CAMERA_HENCHMAN = 0x15C3
_T_ACTIVE_CAMERA = 0x15EA
_T_LIPSYNC_SET = 0x15BA
_T_VO_BANK = 0x15BB
_T_FA_HEAD_MOVE = 0x15BC
_T_NO_VO_INGAME = 0x15BD
_T_HEADTRACK_TARGET = 0x15F4
_T_HEADTRACK_SPEED = 0x15F5
_T_HEADTRACK_REALIGN_START = 0x15FC
_T_HEADTRACK_REALIGN_CONT = 0x15FD
_T_LINK_ACTOR_TARGET = 0x15FE
_T_LINK_ACTOR_NODE = 0x15FF
_T_SOUND = 0x1626
_T_VISIBLE = 0x1630
_T_PLAY_MOVIE = 0x166C
_T_DRAW_WEAPON_MAIN = 0x1662
_T_DRAW_WEAPON_OFF = 0x1663
_T_GORE = 0x1676

_C_VALUE = 0x14E6
_C_POINTS = 0x14E7
_C_TANGENTS = 0x14E8

_V_A = 5370
_V_B = 5371
_T_KIND = 5380
_T_IN = 5381
_T_OUT = 5382


@dataclass(frozen=True)
class CurvePoint:
    a: float
    b: float


@dataclass(frozen=True)
class CurveTangent:
    kind: int
    in_a: float
    in_b: float
    out_a: float
    out_b: float


@dataclass(frozen=True)
class CurveKey:
    value: float
    points: tuple[CurvePoint, ...]
    tangents: tuple[CurveTangent, ...]


@dataclass(frozen=True)
class NamedParam:
    name: str
    value: float
    curve_index: int
    vector_index: int


@dataclass(frozen=True)
class CutTrack:
    type_id: int
    start: float
    end: float
    name: str
    curves: tuple[CurveKey, ...]
    priority: int = 0
    params: tuple[NamedParam, ...] = ()
    # ActionPlayAnimation (type 4)
    clip: str = ""
    blendtree: str = ""
    speed: float = 0.0
    offset: float = 0.0
    play_gad: int = 0
    link_to_movement: float = 0.0
    blend_gad: int = 0
    extend_gad: int = 0
    apply_future_gads: int = 0
    # ActionPlayAnimation GAD root-motion keys: flat floats
    # positions (time,x,y,z) * N, rotations (time,x,y,z,w) * N
    gad_positions: tuple[float, ...] = ()
    gad_rotations: tuple[float, ...] = ()
    # ActionShake (20)
    shake_type: int = 0
    noise_seed: int = 0
    noise_frequency: float = 0.0
    noise_type: int = 0
    noise_correlated: int = 0
    noise_roughness: float = 0.0
    ramp_in: float = 0.0
    ramp_out: float = 0.0
    # ActionJumpToCamera / ActionJumpToPlace (types 24, 25)
    target: str = ""
    look_at: str = ""
    camera_default: int = 0
    camera_henchman: int = 0
    # ActionMakeActiveCamera (type 11)
    active_camera: int = -1
    # ActionSpeakLine / ActionAnimateFace
    strref: int = 0
    lipsync_set: str = ""
    vo_bank: str = ""
    fa_head_move: int = 0
    no_vo_in_game: int = 0
    # ActionSound / ActionPlayMovie / ActionChangeVisibility / ActionHeadtracking /
    # Link / DrawWeapon
    sound: str = ""
    movie: str = ""
    visible: int = 0
    headtrack_target: int = -1
    headtrack_speed: float = 1.0
    headtrack_realign_start: int = 0
    headtrack_realign_cont: int = 0
    link_actor_target: int = -1
    link_actor_node: int = -1
    draw_weapon_main: int = 0
    draw_weapon_off: int = 0
    gore: float = 0.0

    @property
    def key_count(self) -> int:
        return len(self.curves)


@dataclass(frozen=True)
class CutActor:
    tag: str
    template: str
    index: int
    tracks: tuple[CutTrack, ...]
    mapping_tag: str = ""
    origin_pos: tuple[float, float, float] = (0.0, 0.0, 0.0)
    origin_ori: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0)
    final_pos: tuple[float, float, float] = (0.0, 0.0, 0.0)
    final_ori: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0)
    pose: int = -1
    pose_speed: float = 0.0
    pose_humanoid: int = 0
    previous_pose: int = -1
    transition_delay: float = 0.0
    mapping_required: int = 0
    creature: str = ""
    model_scale: float = 1.0


@dataclass(frozen=True)
class CutScene:
    end_script: str
    cub: str
    duration: float
    fps: int
    curves: tuple[CurveKey, ...]
    actors: tuple[CutActor, ...]
    area: str = ""
    stage: str = ""
    animatic: str = ""
    lod_origin_pos: tuple[float, float, float] = (0.0, 0.0, 0.0)
    lod_origin_ori: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0)
    play_until_vo: int = 0
    area_required: int = 255
    shadow_radius: float = 0.0
    henchman_tag: str = ""
    resources: tuple[str, ...] = ()


def _elements(field: FieldValue | None) -> list[object]:
    if field is None:
        return []
    value = field.value
    if isinstance(value, Struct):
        return [item.value for item in value.fields]
    if isinstance(value, (tuple, list)):
        return list(value)
    return []


def _text(field: FieldValue | None) -> str:
    if field is None or not isinstance(field.value, str):
        return ""
    return field.value.rstrip("\x00")


def _int(field: FieldValue | None, default: int = 0) -> int:
    if field is None:
        return default
    if not isinstance(field.value, (int, bool)):
        return default
    value = int(field.value) & 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


def _float(field: FieldValue | None, default: float = 0.0) -> float:
    if field is None:
        return default
    value = field.value
    return float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) else default


def _vec(field: FieldValue | None, size: int, default: tuple[float, ...]) -> tuple[float, ...]:
    if field is None or not isinstance(field.value, (tuple, list)):
        return default
    values = [float(item) for item in field.value if isinstance(item, (int, float))]
    if len(values) != size:
        return default
    return tuple(values)


def _vec3(field: FieldValue | None, default: tuple[float, float, float]) -> tuple[float, float, float]:
    return cast(tuple[float, float, float], _vec(field, 3, default))


def _vec4(field: FieldValue | None, default: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    return cast(tuple[float, float, float, float], _vec(field, 4, default))


def _strings(field: FieldValue | None) -> tuple[str, ...]:
    if field is None or not isinstance(field.value, (tuple, list)):
        return ()
    return tuple(item.rstrip("\x00") for item in field.value if isinstance(item, str))


def _strref(field: FieldValue | None) -> int:
    if field is None:
        return 0
    value = field.value
    if isinstance(value, dict):
        ref = value.get("strref")
        return int(ref) if isinstance(ref, int) else 0
    return 0


def _point(struct_value: object) -> CurvePoint:
    if not isinstance(struct_value, Struct):
        return CurvePoint(0.0, 0.0)
    return CurvePoint(_float(struct_value.get(_V_A)), _float(struct_value.get(_V_B)))


def _tangent(struct_value: object) -> CurveTangent:
    if not isinstance(struct_value, Struct):
        return CurveTangent(0, 0.0, 0.0, 0.0, 0.0)
    in_field = struct_value.get(_T_IN)
    out_field = struct_value.get(_T_OUT)
    in_point = _point(in_field.value if in_field is not None else None)
    out_point = _point(out_field.value if out_field is not None else None)
    return CurveTangent(
        kind=_int(struct_value.get(_T_KIND)),
        in_a=in_point.a,
        in_b=in_point.b,
        out_a=out_point.a,
        out_b=out_point.b,
    )


def _read_curve(struct_value: object) -> CurveKey | None:
    if not isinstance(struct_value, Struct):
        return None
    points = tuple(
        _point(item) for item in _elements(struct_value.get(_C_POINTS)) if isinstance(item, Struct)
    )
    tangents = tuple(
        _tangent(item) for item in _elements(struct_value.get(_C_TANGENTS)) if isinstance(item, Struct)
    )
    return CurveKey(value=_float(struct_value.get(_C_VALUE)), points=points, tangents=tangents)


def _read_curves(field: FieldValue | None) -> tuple[CurveKey, ...]:
    return tuple(
        curve for curve in (_read_curve(item) for item in _elements(field)) if curve is not None
    )


def _read_param(item: object) -> NamedParam | None:
    if not isinstance(item, Struct):
        return None
    return NamedParam(
        name=_text(item.get(_P_NAME)),
        value=_float(item.get(_P_VALUE)),
        curve_index=_int(item.get(_P_CURVE), -1),
        vector_index=_int(item.get(_P_VECTOR), -1),
    )


def _floats(field: FieldValue | None) -> tuple[float, ...]:
    if field is None or not isinstance(field.value, (list, tuple)):
        return ()
    return tuple(float(value) for value in field.value)


def _read_track(track: object) -> CutTrack | None:
    if not isinstance(track, Struct):
        return None
    return CutTrack(
        type_id=_int(track.get(_T_TYPE)),
        start=_float(track.get(_T_START)),
        end=_float(track.get(_T_END)),
        name=_text(track.get(_T_NAME)),
        curves=_read_curves(track.get(_T_CURVES)),
        priority=_int(track.get(_T_PRIORITY)),
        params=tuple(
            param for param in (_read_param(item) for item in _elements(track.get(_T_PARAMS))) if param
        ),
        clip=_text(track.get(_T_CLIP)),
        blendtree=_text(track.get(_T_BLENDTREE)),
        speed=_float(track.get(_T_SPEED)),
        offset=_float(track.get(_T_OFFSET)),
        play_gad=_int(track.get(_T_PLAY_GAD)),
        link_to_movement=_float(track.get(_T_LINK_TO_MOVEMENT)),
        blend_gad=_int(track.get(_T_BLEND_GAD)),
        extend_gad=_int(track.get(_T_EXTEND_GAD)),
        apply_future_gads=_int(track.get(_T_APPLY_FUTURE_GADS)),
        gad_positions=_floats(track.get(_T_GAD_POSITION)),
        gad_rotations=_floats(track.get(_T_GAD_ROTATION)),
        shake_type=_int(track.get(_T_SHAKE_TYPE)),
        noise_seed=_int(track.get(_T_SHAKE_SEED)),
        noise_frequency=_float(track.get(_T_SHAKE_FREQUENCY)),
        noise_type=_int(track.get(_T_SHAKE_NOISE_TYPE)),
        noise_correlated=_int(track.get(_T_SHAKE_CORRELATED)),
        noise_roughness=_float(track.get(_T_SHAKE_ROUGHNESS)),
        ramp_in=_float(track.get(_T_SHAKE_RAMP_IN)),
        ramp_out=_float(track.get(_T_SHAKE_RAMP_OUT)),
        target=_text(track.get(_T_TARGET)),
        look_at=_text(track.get(_T_LOOK_AT)),
        camera_default=_int(track.get(_T_CAMERA_DEFAULT)),
        camera_henchman=_int(track.get(_T_CAMERA_HENCHMAN)),
        active_camera=_int(track.get(_T_ACTIVE_CAMERA), -1),
        strref=_strref(track.get(_T_LOCSTRING)),
        lipsync_set=_text(track.get(_T_LIPSYNC_SET)),
        vo_bank=_text(track.get(_T_VO_BANK)),
        fa_head_move=_int(track.get(_T_FA_HEAD_MOVE)),
        no_vo_in_game=_int(track.get(_T_NO_VO_INGAME)),
        sound=_text(track.get(_T_SOUND)),
        movie=_text(track.get(_T_PLAY_MOVIE)),
        visible=_int(track.get(_T_VISIBLE)),
        headtrack_target=_int(track.get(_T_HEADTRACK_TARGET), -1),
        headtrack_speed=_float(track.get(_T_HEADTRACK_SPEED), 1.0),
        headtrack_realign_start=_int(track.get(_T_HEADTRACK_REALIGN_START)),
        headtrack_realign_cont=_int(track.get(_T_HEADTRACK_REALIGN_CONT)),
        link_actor_target=_int(track.get(_T_LINK_ACTOR_TARGET), -1),
        link_actor_node=_int(track.get(_T_LINK_ACTOR_NODE), -1),
        draw_weapon_main=_int(track.get(_T_DRAW_WEAPON_MAIN)),
        draw_weapon_off=_int(track.get(_T_DRAW_WEAPON_OFF)),
        gore=_float(track.get(_T_GORE)),
    )


def _read_actor(actor: object) -> CutActor | None:
    if not isinstance(actor, Struct):
        return None
    tracks: list[CutTrack] = []
    tracks_field = actor.get(_A_TRACKS)
    if tracks_field is not None and isinstance(tracks_field.value, Struct):
        for slot in tracks_field.value.fields:
            parsed = _read_track(slot.value)
            if parsed is not None:
                tracks.append(parsed)
    return CutActor(
        tag=_text(actor.get(_A_TAG)),
        template=_text(actor.get(_A_TEMPLATE)),
        index=_int(actor.get(_A_INDEX)),
        tracks=tuple(tracks),
        mapping_tag=_text(actor.get(_A_MAPPING_TAG)),
        origin_pos=_vec3(actor.get(_A_ORIGIN_POS), (0.0, 0.0, 0.0)),
        origin_ori=_vec4(actor.get(_A_ORIGIN_ORI), (0.0, 0.0, 0.0, 1.0)),
        final_pos=_vec3(actor.get(_A_FINAL_POS), (0.0, 0.0, 0.0)),
        final_ori=_vec4(actor.get(_A_FINAL_ORI), (0.0, 0.0, 0.0, 1.0)),
        pose=_int(actor.get(_A_POSE), -1),
        pose_speed=_float(actor.get(_A_POSE_SPEED)),
        pose_humanoid=_int(actor.get(_A_POSE_HUMANOID)),
        previous_pose=_int(actor.get(_A_PREVIOUS_POSE), -1),
        transition_delay=_float(actor.get(_A_TRANSITION_DELAY)),
        mapping_required=_int(actor.get(_A_MAPPING_REQUIRED)),
        creature=_text(actor.get(_A_CREATURE)),
        model_scale=_float(actor.get(_A_MODEL_SCALE), 1.0),
    )


def read_cut_structure(top: Struct) -> CutScene:
    """Build a :class:`CutScene` from an already-parsed ``CUT `` struct.

    Embedded dialogue line cuts store the ``CUT `` struct inside the ``.dlg``
    (field 12211 wrapper → field 0 inner struct) rather than as a standalone
    GFF4 file, so the structure parser is shared with :func:`read_cut_bytes`.
    """
    actors = [
        parsed
        for parsed in (_read_actor(item) for item in _elements(top.get(_L_ACTORS)))
        if parsed is not None
    ]
    return CutScene(
        end_script=_text(top.get(_L_END_SCRIPT)),
        cub=_text(top.get(_L_CUB)),
        duration=_float(top.get(_L_DURATION)),
        fps=_int(top.get(_L_FPS)),
        curves=_read_curves(top.get(_L_CURVES)),
        actors=tuple(actors),
        area=_text(top.get(_L_AREA)),
        stage=_text(top.get(_L_STAGE)),
        animatic=_text(top.get(_L_ANIMATIC)),
        lod_origin_pos=_vec3(top.get(_L_LOD_POS), (0.0, 0.0, 0.0)),
        lod_origin_ori=_vec4(top.get(_L_LOD_ORI), (0.0, 0.0, 0.0, 1.0)),
        play_until_vo=_int(top.get(_L_PLAY_UNTIL_VO)),
        area_required=_int(top.get(_L_AREA_REQUIRED), 255),
        shadow_radius=_float(top.get(_L_SHADOW_RADIUS)),
        henchman_tag=_text(top.get(_L_HENCHMAN_TAG)),
        resources=_strings(top.get(_L_RESOURCES)),
    )


def read_cut_bytes(data: bytes) -> CutScene:
    document = read_gff4_bytes(data)
    return read_cut_structure(document.top_level)


def read_cut_file(path: str | Path) -> CutScene:
    return read_cut_bytes(Path(path).read_bytes())


def canonical_bytes(scene: CutScene) -> bytes:
    """Little-endian binary form shared with the C++ reader (digest contract)."""

    buf = bytearray()

    def put_int(value: int) -> None:
        buf.extend(_struct.pack("<I", value & 0xFFFFFFFF))

    def put_float(value: float) -> None:
        buf.extend(_struct.pack("<d", value))

    def put_str(text: str) -> None:
        encoded = text.encode("utf-8")
        put_int(len(encoded))
        buf.extend(encoded)

    def put_vec(values: tuple[float, ...]) -> None:
        put_int(len(values))
        for item in values:
            put_float(item)

    def put_curve(curve: CurveKey) -> None:
        put_float(curve.value)
        put_int(len(curve.points))
        for point in curve.points:
            put_float(point.a)
            put_float(point.b)
        put_int(len(curve.tangents))
        for tangent in curve.tangents:
            put_int(tangent.kind)
            put_float(tangent.in_a)
            put_float(tangent.in_b)
            put_float(tangent.out_a)
            put_float(tangent.out_b)

    put_str(scene.end_script)
    put_str(scene.cub)
    put_float(scene.duration)
    put_int(scene.fps)
    put_str(scene.area)
    put_str(scene.stage)
    put_str(scene.animatic)
    put_vec(scene.lod_origin_pos)
    put_vec(scene.lod_origin_ori)
    put_int(scene.play_until_vo)
    put_int(scene.area_required)
    put_float(scene.shadow_radius)
    put_str(scene.henchman_tag)
    put_int(len(scene.resources))
    for resource in scene.resources:
        put_str(resource)
    put_int(len(scene.curves))
    for curve in scene.curves:
        put_curve(curve)
    put_int(len(scene.actors))
    for actor in scene.actors:
        put_str(actor.tag)
        put_str(actor.template)
        put_int(actor.index)
        put_str(actor.mapping_tag)
        put_vec(actor.origin_pos)
        put_vec(actor.origin_ori)
        put_vec(actor.final_pos)
        put_vec(actor.final_ori)
        put_str(actor.creature)
        put_int(actor.pose)
        put_float(actor.pose_speed)
        put_int(actor.pose_humanoid)
        put_int(actor.previous_pose)
        put_float(actor.transition_delay)
        put_int(actor.mapping_required)
        put_float(actor.model_scale)
        put_int(len(actor.tracks))
        for track in actor.tracks:
            put_int(track.type_id)
            put_float(track.start)
            put_float(track.end)
            put_int(track.priority)
            put_str(track.name)
            put_str(track.clip)
            put_str(track.blendtree)
            put_float(track.speed)
            put_float(track.offset)
            put_int(track.play_gad)
            put_float(track.link_to_movement)
            put_int(track.blend_gad)
            put_int(track.extend_gad)
            put_int(track.apply_future_gads)
            put_int(len(track.gad_positions))
            for value in track.gad_positions:
                put_float(value)
            put_int(len(track.gad_rotations))
            for value in track.gad_rotations:
                put_float(value)
            put_int(track.shake_type)
            put_int(track.noise_seed)
            put_float(track.noise_frequency)
            put_int(track.noise_type)
            put_int(track.noise_correlated)
            put_float(track.noise_roughness)
            put_float(track.ramp_in)
            put_float(track.ramp_out)
            put_str(track.target)
            put_str(track.look_at)
            put_int(track.camera_default)
            put_int(track.camera_henchman)
            put_int(track.active_camera)
            put_int(track.strref)
            put_str(track.lipsync_set)
            put_str(track.vo_bank)
            put_str(track.sound)
            put_str(track.movie)
            put_int(track.visible)
            put_int(track.headtrack_target)
            put_float(track.headtrack_speed)
            put_int(track.headtrack_realign_start)
            put_int(track.headtrack_realign_cont)
            put_int(track.link_actor_target)
            put_int(track.link_actor_node)
            put_int(track.draw_weapon_main)
            put_int(track.draw_weapon_off)
            put_float(track.gore)
            put_int(len(track.params))
            for param in track.params:
                put_str(param.name)
                put_float(param.value)
                put_int(param.curve_index)
                put_int(param.vector_index)
            put_int(len(track.curves))
            for curve in track.curves:
                put_curve(curve)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest(scene: CutScene) -> int:
    return fnv1a64(canonical_bytes(scene))
