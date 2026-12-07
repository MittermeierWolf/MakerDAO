"""Reader for Dragon Age ``.cut`` cutscene stages (GFF V4.0, type ``CUT`` V1.0).

A ``.cut`` top level is the same *stage* struct the engine inlines per dialogue
line: a ``.cub`` blend-tree reference, a duration, a camera-curve list and an
actor list.  Each actor carries a tag, a template resname, and a set of tracks;
each track is an animated property whose ``0x14b7`` entries are spline chunks:
a ``0x14e6`` scalar plus ``VERT`` control points (``5370``/``5371``) and ``TRAN``
tangents (``5380`` kind, ``5381`` in / ``5382`` out ``VERT``).  The floats are
exposed raw; the exact time/value meaning of a ``VERT`` pair is inferred
(control point of a 2D spline), not proven.

Observed layout (verified across 120 files):

* ``0x1389`` tag, ``0x138f`` ``.cub``, ``0x1388`` duration (s),
  ``0x1398`` raw flag, ``0x1393`` camera curves, ``0x1450`` actors.
* Actor: ``0x2`` tag, ``0x1451`` index, ``0x1452`` template, ``0x1456`` tracks.
* Track: ``0x14b4`` type, ``0x14b5`` start, ``0x14b6`` end, ``0x14b7`` curves,
  ``0x1591`` name.
"""

from __future__ import annotations

import struct as _struct
from dataclasses import dataclass
from pathlib import Path

from .gff4 import FieldValue, Struct, read_gff4_bytes

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

_L_TAG = 0x1389
_L_CUB = 0x138F
_L_DURATION = 0x1388
_L_FLAG = 0x1398
_L_CURVES = 0x1393
_L_ACTORS = 0x1450

_A_TAG = 0x2
_A_INDEX = 0x1451
_A_TEMPLATE = 0x1452
_A_TRACKS = 0x1456

_T_TYPE = 0x14B4
_T_START = 0x14B5
_T_END = 0x14B6
_T_CURVES = 0x14B7
_T_NAME = 0x1591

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
class CutTrack:
    type_id: int
    start: float
    end: float
    name: str
    curves: tuple[CurveKey, ...]

    @property
    def key_count(self) -> int:
        return len(self.curves)


@dataclass(frozen=True)
class CutActor:
    tag: str
    template: str
    index: int
    tracks: tuple[CutTrack, ...]


@dataclass(frozen=True)
class CutScene:
    tag: str
    cub: str
    duration: float
    flag: int
    curves: tuple[CurveKey, ...]
    actors: tuple[CutActor, ...]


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
    return int(field.value) if isinstance(field.value, int) else default


def _float(field: FieldValue | None, default: float = 0.0) -> float:
    if field is None:
        return default
    value = field.value
    return float(value) if isinstance(value, (int, float)) else default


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


def _read_track(track: object) -> CutTrack | None:
    if not isinstance(track, Struct):
        return None
    return CutTrack(
        type_id=_int(track.get(_T_TYPE)),
        start=_float(track.get(_T_START)),
        end=_float(track.get(_T_END)),
        name=_text(track.get(_T_NAME)),
        curves=_read_curves(track.get(_T_CURVES)),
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
    )


def read_cut_bytes(data: bytes) -> CutScene:
    document = read_gff4_bytes(data)
    top = document.top_level
    actors = [
        parsed
        for parsed in (_read_actor(item) for item in _elements(top.get(_L_ACTORS)))
        if parsed is not None
    ]
    return CutScene(
        tag=_text(top.get(_L_TAG)),
        cub=_text(top.get(_L_CUB)),
        duration=_float(top.get(_L_DURATION)),
        flag=_int(top.get(_L_FLAG)),
        curves=_read_curves(top.get(_L_CURVES)),
        actors=tuple(actors),
    )


def read_cut_file(path: str | Path) -> CutScene:
    return read_cut_bytes(Path(path).read_bytes())


def canonical_bytes(scene: CutScene) -> bytes:
    """Little-endian binary form shared with the C++ reader (digest contract)."""

    buf = bytearray()

    def put_int(value: int) -> None:
        buf.extend(_struct.pack("<i", value))

    def put_float(value: float) -> None:
        buf.extend(_struct.pack("<d", value))

    def put_str(text: str) -> None:
        encoded = text.encode("utf-8")
        put_int(len(encoded))
        buf.extend(encoded)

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

    put_str(scene.tag)
    put_str(scene.cub)
    put_float(scene.duration)
    put_int(scene.flag)
    put_int(len(scene.curves))
    for curve in scene.curves:
        put_curve(curve)
    put_int(len(scene.actors))
    for actor in scene.actors:
        put_str(actor.tag)
        put_str(actor.template)
        put_int(actor.index)
        put_int(len(actor.tracks))
        for track in actor.tracks:
            put_int(track.type_id)
            put_float(track.start)
            put_float(track.end)
            put_str(track.name)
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
