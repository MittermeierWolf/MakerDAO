"""Read room layouts (``RML``) from an environment container.

The main environment RIM stores one ``.rml`` per room chunk. An ``RML`` is GFF
V4.0 type ``RML V4.0`` and lists the models, fog and scatter prototypes of a
room. This module reads that metadata from the container payload in memory. It
does not decode scatter instances or tree placements, and it never writes to
the installation.
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, read_gff4_selected_bytes
from .resource_container import ResourcePayloadError, list_entries, read_entry

# ROOM template fields.
ROOM_POSITION = 4
ROOM_ORIENTATION = 5
#: EnvRoomDynShadowDirection (xyz).
ROOM_DYN_SHADOW_DIRECTION = 3054
#: EnvRoomDynShadowEnabled (byte).
ROOM_DYN_SHADOW_ENABLED = 3055
#: DynamicShadowVectorGame (xyzw; w == 1 selects player->focus direction).
ROOM_DYN_SHADOW_VECTOR = 3107
ROOM_MODEL_LIST = 3050
ROOM_FOG_COLOR = 3165
ROOM_FOG_MAX_DISTANCE = 3166
ROOM_FOG_MAX_INTENSITY = 3167
ROOM_FOG_ENABLED = 3168
ROOM_FOG_MIN_DISTANCE = 3169
ROOM_SCATTER_PROTOTYPE = 3373
ROOM_SCATTER_MSI_DATA = 3374

# MDL template fields.
MODEL_POSITION = 4
MODEL_ORIENTATION = 5
MODEL_SCALE = 3059
MODEL_ID = 3061
MODEL_NAME = 3062
MODEL_FILE = 3063
MODEL_FLAG = 3109
MODEL_INSTANCE_ID = 3320
MODEL_BOUNDS_CENTER = 3321
MODEL_BOUNDS_RADIUS = 3322
MODEL_DEFAULT_ANIMATION = 3504
MODEL_BLEND_TREE = 3505
MODEL_LIGHTMAP_ATLAS_LIST = 3326
LIGHTMAP_SUFFIX = 3235
LIGHTMAP_ATLAS = 3323
LIGHTMAP_RECT = 3324

ROOM_METADATA_LABELS = {
    ROOM_POSITION,
    ROOM_ORIENTATION,
    ROOM_DYN_SHADOW_DIRECTION,
    ROOM_DYN_SHADOW_ENABLED,
    ROOM_DYN_SHADOW_VECTOR,
    ROOM_MODEL_LIST,
    ROOM_FOG_COLOR,
    ROOM_FOG_MAX_DISTANCE,
    ROOM_FOG_MAX_INTENSITY,
    ROOM_FOG_ENABLED,
    ROOM_FOG_MIN_DISTANCE,
    ROOM_SCATTER_PROTOTYPE,
    ROOM_SCATTER_MSI_DATA,
}

Vector = tuple[float, float, float]
Quaternion = tuple[float, float, float, float]


class RoomLayoutError(ValueError):
    """Raised when a container entry is not a supported room layout."""


@dataclass(frozen=True)
class LightmapAtlas:
    suffix: str
    atlas: str
    rectangle: tuple[float, float, float, float]


@dataclass(frozen=True)
class RoomModel:
    model_id: int | None
    name: str
    file: str
    scale: float | None
    position: Vector | None
    orientation: Quaternion | None
    bounds_center: Vector | None
    bounds_radius: float | None
    instance_id: str
    default_animation: str
    blend_tree: str
    #: Per-model flag (``3109``): observed values are ``0`` and ``2``, the latter
    #: used by FX, snow props and wall hangings. Semantics not proven.
    flag: int | None = None
    lightmaps: tuple[LightmapAtlas, ...] = ()


@dataclass(frozen=True)
class FogInfo:
    enabled: bool | None
    color: Vector | None
    min_distance: float | None
    max_distance: float | None
    max_intensity: float | None


@dataclass(frozen=True)
class RoomLayout:
    container: Path
    entry: str
    position: Vector | None
    orientation: Quaternion | None
    models: tuple[RoomModel, ...]
    fog: FogInfo
    scatter_prototype: str
    scatter_msi_data: str
    dyn_shadow_enabled: bool | None = None
    dyn_shadow_direction: Vector | None = None
    dyn_shadow_dynamic_vector: Quaternion | None = None


def _text(value: object) -> str:
    if not isinstance(value, str):
        return ""
    return value.rstrip("\x00")


def _value(struct: Struct, label: int, default: object = None) -> object:
    field = struct.get(label)
    if field is None or field.value is None:
        return default
    return field.value


def _floats(struct: Struct, label: int, count: int) -> tuple[float, ...] | None:
    value = _value(struct, label)
    if not isinstance(value, list) or len(value) < count:
        return None
    return tuple(float(item) for item in value[:count])


def _vector(struct: Struct, label: int) -> Vector | None:
    value = _floats(struct, label, 3)
    return None if value is None else (value[0], value[1], value[2])


def _quaternion(struct: Struct, label: int) -> Quaternion | None:
    value = _floats(struct, label, 4)
    return None if value is None else (value[0], value[1], value[2], value[3])


def _integer(struct: Struct, label: int) -> int | None:
    value = _value(struct, label)
    return int(value) if isinstance(value, (int, float)) else None


def _float(struct: Struct, label: int) -> float | None:
    value = _value(struct, label)
    return float(value) if isinstance(value, (int, float)) else None


def _read_lightmaps(struct: Struct) -> tuple[LightmapAtlas, ...]:
    value = _value(struct, MODEL_LIGHTMAP_ATLAS_LIST)
    if not isinstance(value, list):
        return ()
    result: list[LightmapAtlas] = []
    for item in value:
        if not isinstance(item, Struct):
            continue
        suffix = _text(_value(item, LIGHTMAP_SUFFIX, ""))
        atlas = _text(_value(item, LIGHTMAP_ATLAS, ""))
        rect = _floats(item, LIGHTMAP_RECT, 4)
        if suffix or atlas:
            result.append(
                LightmapAtlas(
                    suffix=suffix,
                    atlas=atlas,
                    rectangle=(0.0, 0.0, 1.0, 1.0) if rect is None else (rect[0], rect[1], rect[2], rect[3]),
                )
            )
    return tuple(result)


def _read_model(struct: Struct) -> RoomModel:
    return RoomModel(
        model_id=_integer(struct, MODEL_ID),
        name=_text(_value(struct, MODEL_NAME, "")),
        file=_text(_value(struct, MODEL_FILE, "")),
        scale=_float(struct, MODEL_SCALE),
        position=_vector(struct, MODEL_POSITION),
        orientation=_quaternion(struct, MODEL_ORIENTATION),
        bounds_center=_vector(struct, MODEL_BOUNDS_CENTER),
        bounds_radius=_float(struct, MODEL_BOUNDS_RADIUS),
        instance_id=_text(_value(struct, MODEL_INSTANCE_ID, "")),
        default_animation=_text(_value(struct, MODEL_DEFAULT_ANIMATION, "")),
        blend_tree=_text(_value(struct, MODEL_BLEND_TREE, "")),
        flag=_integer(struct, MODEL_FLAG),
        lightmaps=_read_lightmaps(struct),
    )


def _read_fog(struct: Struct) -> FogInfo:
    enabled_value = _integer(struct, ROOM_FOG_ENABLED)
    return FogInfo(
        enabled=None if enabled_value is None else bool(enabled_value),
        color=_vector(struct, ROOM_FOG_COLOR),
        min_distance=_float(struct, ROOM_FOG_MIN_DISTANCE),
        max_distance=_float(struct, ROOM_FOG_MAX_DISTANCE),
        max_intensity=_float(struct, ROOM_FOG_MAX_INTENSITY),
    )


def list_room_layouts(container: str | Path) -> tuple[str, ...]:
    """List the ``.rml`` entries of an environment container."""

    return tuple(entry.name for entry in list_entries(container, ".rml"))


def read_room_layout(container: str | Path, entry: str) -> RoomLayout:
    """Read one room layout from a container without extracting it."""

    container_path = Path(container)
    try:
        data = read_entry(container_path, entry)
    except ResourcePayloadError as error:
        raise RoomLayoutError(str(error)) from error
    try:
        document = read_gff4_selected_bytes(data, include=ROOM_METADATA_LABELS)
    except GFF4Error as error:
        raise RoomLayoutError(f"not a readable RML payload: {error}") from error
    if document.header.file_type != "RML ":
        raise RoomLayoutError(f"not an RML payload: {document.header.file_type!r}")

    top = document.top_level
    models_value = _value(top, ROOM_MODEL_LIST, [])
    models = (
        tuple(_read_model(item) for item in models_value if isinstance(item, Struct))
        if isinstance(models_value, list)
        else ()
    )
    dyn_enabled_value = _integer(top, ROOM_DYN_SHADOW_ENABLED)
    return RoomLayout(
        container=container_path,
        entry=entry,
        position=_vector(top, ROOM_POSITION),
        orientation=_quaternion(top, ROOM_ORIENTATION),
        dyn_shadow_enabled=None if dyn_enabled_value is None else bool(dyn_enabled_value),
        dyn_shadow_direction=_vector(top, ROOM_DYN_SHADOW_DIRECTION),
        dyn_shadow_dynamic_vector=_quaternion(top, ROOM_DYN_SHADOW_VECTOR),
        models=models,
        fog=_read_fog(top),
        scatter_prototype=_text(_value(top, ROOM_SCATTER_PROTOTYPE, "")),
        scatter_msi_data=_text(_value(top, ROOM_SCATTER_MSI_DATA, "")),
    )


def summary(layout: RoomLayout) -> dict[str, object]:
    return {
        "container": str(layout.container),
        "entry": layout.entry,
        "models": len(layout.models),
        "model_files": [model.file for model in layout.models if model.file],
        "fog_enabled": layout.fog.enabled,
        "scatter_prototype": layout.scatter_prototype,
    }


def to_dict(layout: RoomLayout, include_models: bool = True) -> dict[str, object]:
    def vector(value: Vector | Quaternion | None) -> list[float] | None:
        return list(value) if value is not None else None

    payload: dict[str, object] = {
        "container": str(layout.container),
        "entry": layout.entry,
        "position": vector(layout.position),
        "orientation": vector(layout.orientation),
        "dyn_shadow_enabled": layout.dyn_shadow_enabled,
        "dyn_shadow_direction": vector(layout.dyn_shadow_direction),
        "dyn_shadow_dynamic_vector": vector(layout.dyn_shadow_dynamic_vector),
        "model_count": len(layout.models),
        "fog": {
            "enabled": layout.fog.enabled,
            "color": vector(layout.fog.color),
            "min_distance": layout.fog.min_distance,
            "max_distance": layout.fog.max_distance,
            "max_intensity": layout.fog.max_intensity,
        },
        "scatter_prototype": layout.scatter_prototype,
        "scatter_msi_data": layout.scatter_msi_data,
    }
    if include_models:
        payload["models"] = [
            {
                "model_id": model.model_id,
                "name": model.name,
                "file": model.file,
                "scale": model.scale,
                "position": vector(model.position),
                "orientation": vector(model.orientation),
                "bounds_center": vector(model.bounds_center),
                "bounds_radius": model.bounds_radius,
                "instance_id": model.instance_id,
                "default_animation": model.default_animation,
                "blend_tree": model.blend_tree,
            }
            for model in layout.models
        ]
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read room layouts from an environment RIM")
    parser.add_argument("container", type=Path)
    parser.add_argument("--list", action="store_true", help="list .rml entries")
    parser.add_argument("--entry", help="read one .rml entry")
    parser.add_argument("--summary", action="store_true", help="print compact counts")
    parser.add_argument("--no-models", action="store_true", help="omit model details")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    if args.list or not args.entry:
        payload: object = list(list_room_layouts(args.container))
    else:
        layout = read_room_layout(args.container, args.entry)
        payload = summary(layout) if args.summary else to_dict(layout, not args.no_models)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
