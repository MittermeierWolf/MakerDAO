"""Reader for Dragon Age cutscene stages (GFF V4.0, type ``STG`` V1.0).

A ``.stg`` template holds the named placements (``PLAC``) and reusable camera
rigs (``CAMR``) of one cutscene stage, in stage-local coordinates.  The
cutscene's ``StageResRef`` (``.cut`` field ``0x1399``) names this template; the
area that owns the matching ``StageList`` object supplies the stage's world
placement (position + orientation).

Observed layout (label names from the public GFF4 label table):

* Top: ``11000`` (``0x2af8``) placement list, ``11001`` (``0x2af9``) camera list.
* Placement: ``1`` tag, ``4`` position (vec3), ``5`` orientation (quat),
  ``11004`` default camera name.
* Camera: ``1`` tag, ``4`` position, ``5`` orientation, ``11002`` list of place
  names in the shot, ``11003`` FOV (degrees), ``11006`` looking-from place,
  ``11007`` looking-at primary place, ``11008`` looking-at secondary places
  (space separated), ``11009`` looking-at type (uint8).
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

_L_PLACES = 11000
_L_CAMERAS = 11001

_F_TAG = 1
_F_POSITION = 4
_F_ORIENTATION = 5
_F_PLACES_IN_SHOT = 11002
_F_FOV = 11003
_F_DEFAULT_CAMERA = 11004
_F_LOOKING_FROM = 11006
_F_LOOKING_AT_PRIMARY = 11007
_F_LOOKING_AT_SECONDARY = 11008
_F_LOOKING_AT_TYPE = 11009


@dataclass(frozen=True)
class StagePlace:
    tag: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    default_camera: str = ""


@dataclass(frozen=True)
class StageCamera:
    tag: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    places_in_shot: tuple[str, ...] = ()
    fov: float = 0.0
    looking_from: str = ""
    looking_at_primary: str = ""
    looking_at_secondary: str = ""
    looking_at_type: int = 0


@dataclass(frozen=True)
class Stage:
    places: tuple[StagePlace, ...]
    cameras: tuple[StageCamera, ...]

    def place(self, tag: str) -> StagePlace | None:
        lowered = tag.lower()
        for place in self.places:
            if place.tag.lower() == lowered:
                return place
        return None

    def camera(self, tag: str) -> StageCamera | None:
        lowered = tag.lower()
        for camera in self.cameras:
            if camera.tag.lower() == lowered:
                return camera
        return None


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
    return field.value.rstrip("\x00") if field is not None and isinstance(field.value, str) else ""


def _int(field: FieldValue | None, default: int = 0) -> int:
    if field is None:
        return default
    return int(field.value) if isinstance(field.value, (int, bool)) else default


def _float(field: FieldValue | None, default: float = 0.0) -> float:
    if field is None:
        return default
    value = field.value
    return float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) else default


def _vec3(field: FieldValue | None, default: tuple[float, float, float]) -> tuple[float, float, float]:
    if field is None or not isinstance(field.value, (tuple, list)):
        return default
    values = [float(item) for item in field.value if isinstance(item, (int, float))]
    if len(values) != 3:
        return default
    return cast(tuple[float, float, float], tuple(values))


def _vec4(field: FieldValue | None, default: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    if field is None or not isinstance(field.value, (tuple, list)):
        return default
    values = [float(item) for item in field.value if isinstance(item, (int, float))]
    if len(values) != 4:
        return default
    return cast(tuple[float, float, float, float], tuple(values))


def _strings(field: FieldValue | None) -> tuple[str, ...]:
    if field is None or not isinstance(field.value, (tuple, list)):
        return ()
    return tuple(item.rstrip("\x00") for item in field.value if isinstance(item, str))


def read_stage_bytes(data: bytes) -> Stage:
    document = read_gff4_bytes(data)
    top = document.top_level
    places: list[StagePlace] = []
    for item in _elements(top.get(_L_PLACES)):
        if not isinstance(item, Struct):
            continue
        places.append(
            StagePlace(
                tag=_text(item.get(_F_TAG)),
                position=_vec3(item.get(_F_POSITION), (0.0, 0.0, 0.0)),
                orientation=_vec4(item.get(_F_ORIENTATION), (0.0, 0.0, 0.0, 1.0)),
                default_camera=_text(item.get(_F_DEFAULT_CAMERA)),
            )
        )
    cameras: list[StageCamera] = []
    for item in _elements(top.get(_L_CAMERAS)):
        if not isinstance(item, Struct):
            continue
        cameras.append(
            StageCamera(
                tag=_text(item.get(_F_TAG)),
                position=_vec3(item.get(_F_POSITION), (0.0, 0.0, 0.0)),
                orientation=_vec4(item.get(_F_ORIENTATION), (0.0, 0.0, 0.0, 1.0)),
                places_in_shot=_strings(item.get(_F_PLACES_IN_SHOT)),
                fov=_float(item.get(_F_FOV)),
                looking_from=_text(item.get(_F_LOOKING_FROM)),
                looking_at_primary=_text(item.get(_F_LOOKING_AT_PRIMARY)),
                looking_at_secondary=_text(item.get(_F_LOOKING_AT_SECONDARY)),
                looking_at_type=_int(item.get(_F_LOOKING_AT_TYPE)),
            )
        )
    return Stage(places=tuple(places), cameras=tuple(cameras))


def read_stage_file(path: str | Path) -> Stage:
    return read_stage_bytes(Path(path).read_bytes())


def canonical_bytes(stage: Stage) -> bytes:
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

    def put_vec(values: tuple[float, ...]) -> None:
        put_int(len(values))
        for value in values:
            put_float(value)

    put_int(len(stage.places))
    for place in stage.places:
        put_str(place.tag)
        put_vec(place.position)
        put_vec(place.orientation)
        put_str(place.default_camera)
    put_int(len(stage.cameras))
    for camera in stage.cameras:
        put_str(camera.tag)
        put_vec(camera.position)
        put_vec(camera.orientation)
        put_int(len(camera.places_in_shot))
        for name in camera.places_in_shot:
            put_str(name)
        put_float(camera.fov)
        put_str(camera.looking_from)
        put_str(camera.looking_at_primary)
        put_str(camera.looking_at_secondary)
        put_int(camera.looking_at_type)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest(stage: Stage) -> int:
    return fnv1a64(canonical_bytes(stage))
