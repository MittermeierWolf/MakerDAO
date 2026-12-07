"""Reader for Dragon Age ``.cut`` cutscene stages (GFF V4.0, type ``CUT`` V1.0).

A ``.cut`` top level is the same *stage* struct the engine inlines per dialogue
line: a ``.cub`` blend-tree reference, a duration, and an actor list.  Each actor
carries a tag, a template resname, and a set of tracks (``0x1456`` fields) with a
type id, a start/end time and a keyframe count.  Camera ``CURV`` keys (``0x1393``)
are counted but not decoded yet; keyframe payloads and script events are out of
scope for this first slice.

Observed layout (see docs/reverse-engineering/phase-24-cutscene.md); labels are
verified across 120 files:

* ``0x1389`` ``str``  -- stage tag (e.g. ``gen00cs_cutscene_end``)
* ``0x138f`` ``str``  -- ``.cub`` blend tree reference (always present)
* ``0x1388`` ``float`` -- duration, seconds
* ``0x1398`` ``int``  -- unknown stage flag (30/100); exposed raw
* ``0x1393`` ``list`` -- camera curves (``CURV``)
* ``0x1450`` ``list`` -- actors

Actor struct: ``0x2`` tag, ``0x1451`` index, ``0x1452`` template resname,
``0x1456`` struct whose fields are tracks.

Track struct: ``0x14b4`` type id, ``0x14b5`` start, ``0x14b6`` end,
``0x14b7`` keyframe list, optional ``0x1591`` track name.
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
_T_KEYS = 0x14B7
_T_NAME = 0x1591


@dataclass(frozen=True)
class CutTrack:
    type_id: int
    start: float
    end: float
    keys: int
    name: str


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
    curve_count: int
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


def _read_track(track: object) -> CutTrack | None:
    if not isinstance(track, Struct):
        return None
    return CutTrack(
        type_id=_int(track.get(_T_TYPE)),
        start=_float(track.get(_T_START)),
        end=_float(track.get(_T_END)),
        keys=len(_elements(track.get(_T_KEYS))),
        name=_text(track.get(_T_NAME)),
    )


def _read_actor(actor: object) -> CutActor | None:
    if not isinstance(actor, Struct):
        return None
    tracks_field = actor.get(_A_TRACKS)
    tracks: list[CutTrack] = []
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
        curve_count=len(_elements(top.get(_L_CURVES))),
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

    put_str(scene.tag)
    put_str(scene.cub)
    put_float(scene.duration)
    put_int(scene.flag)
    put_int(scene.curve_count)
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
            put_int(track.keys)
            put_str(track.name)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest(scene: CutScene) -> int:
    return fnv1a64(canonical_bytes(scene))
