"""Read area layout metadata from ``ARL`` files.

Each environment directory in ``packages/core/env`` contains one ``<env>.arl``
file of GFF V4.0 type ``ARL V4.0``. It describes the environment area itself
(name, layout, lighting) and its rooms, plus a navigation export that can hold
hundreds of thousands of grid cells.

This module reads only the metadata and the small room list. The navigation
grid lists are deliberately skipped so that a layout can be inspected without
decoding the full area. Nothing is extracted or written to the installation.

Field identifiers come from the public xoreos GFF4 field table; observations
about the shipped files are recorded in ``docs/reverse-engineering/``.
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, read_gff4_selected

# AREA template fields.
AREA_ID = 3011
AREA_NAME = 3012
AREA_ROOM_LIST = 3016
AREA_PATHFIND_EXPORT = 3020
AREA_CENTER = 3024
AREA_SKYDOME_MODEL = 3025
AREA_FRAME_BUF_EFFECT_LIST = 3026
AREA_GLOBAL_WIND = 3027
AREA_LOCAL_WIND_LIST = 3028
AREA_CHUNK_IS_CHUNK = 3122
AREA_CHUNK_ROWS = 3123
AREA_CHUNK_COLUMNS = 3124
AREA_CHUNK_WIDTH = 3125
AREA_CHUNK_HEIGHT = 3126
AREA_LAYOUT_NAME = 3127
AREA_START_POINT_NAME = 3128
AREA_CUTOFF_HEIGHT = 3129
AREA_CUTOFF_ENABLED = 3134
AREA_MINIMAP_LOWER_LEFT = 3138
AREA_MINIMAP_UPPER_RIGHT = 3139
AREA_SUNLIGHT_CAN_BE_OCCLUDED = 3148
AREA_SUNLIGHT_COLOR_CHAR = 3149
AREA_SUNLIGHT_DIRECTION = 3150
AREA_SUNLIGHT_COLOR = 3152
AREA_TREE_CONTROLLER_LIST = 3355
AREA_TREE_COLOR_LEVEL_TINT = 3377
AREA_LIGHT_SUBSET_LIST = 3800
AREA_LIGHT_SUBSET_TOTAL = 3802
AREA_ATMOSPHERE = 22500
AREA_CLOUDS = 22600

# ROOM template fields.
ROOM_ID = 3031
ROOM_FILE = 3033
ROOM_LOWER_LEFT = 3140
ROOM_UPPER_RIGHT = 3141

# ARPA template fields: the pathfind export wraps the actual NAVI struct.
ARPA_AREA_GRID = 3110

# NAVI template fields.
NAVI_COLUMNS = 3086
NAVI_ROWS = 3087
NAVI_CELL_SIZE = 3088
NAVI_CLEARANCE = 3089
NAVI_BASE_POSITION = 3090
NAVI_NORMAL = 3091
NAVI_GRID_DATA = 3092
NAVI_GRID_HEIGHT = 3093
NAVI_ABSTRACT_SECTOR_SIZE = 3094
NAVI_ABSTRACT_SECTORS = 3095
NAVI_ABSTRACT_MEMORY = 3096
NAVI_ROOM_ID = 3114
NAVI_LINK = 3117
NAVI_LINK_ID = 3118
NAVI_LINK_ROOM_ID = 3120
NAVI_STATIC_PHYSICS = 3744

# SPHY template fields.
SPHY_DATA = 3745

# Lists that grow with the navigation grid. They are skipped when the area
# metadata is read; the scalar grid description remains available.
NAVI_BULK_LABELS = frozenset(
    {
        NAVI_GRID_DATA,
        NAVI_GRID_HEIGHT,
        NAVI_ABSTRACT_SECTORS,
        NAVI_ABSTRACT_MEMORY,
        NAVI_ROOM_ID,
        NAVI_LINK,
        NAVI_LINK_ID,
        SPHY_DATA,
    }
)

AREA_METADATA_LABELS = {
    AREA_ID,
    AREA_NAME,
    AREA_ROOM_LIST,
    AREA_PATHFIND_EXPORT,
    AREA_CENTER,
    AREA_SKYDOME_MODEL,
    AREA_GLOBAL_WIND,
    AREA_CHUNK_IS_CHUNK,
    AREA_CHUNK_ROWS,
    AREA_CHUNK_COLUMNS,
    AREA_CHUNK_WIDTH,
    AREA_CHUNK_HEIGHT,
    AREA_LAYOUT_NAME,
    AREA_START_POINT_NAME,
    AREA_CUTOFF_HEIGHT,
    AREA_CUTOFF_ENABLED,
    AREA_MINIMAP_LOWER_LEFT,
    AREA_MINIMAP_UPPER_RIGHT,
    AREA_SUNLIGHT_CAN_BE_OCCLUDED,
    AREA_SUNLIGHT_COLOR_CHAR,
    AREA_SUNLIGHT_DIRECTION,
    AREA_SUNLIGHT_COLOR,
    AREA_TREE_COLOR_LEVEL_TINT,
    AREA_LIGHT_SUBSET_TOTAL,
}

Vector = tuple[float, float, float]


class AreaLayoutError(ValueError):
    """Raised when a file is not a supported area layout."""


@dataclass(frozen=True)
class RoomInfo:
    room_id: int | None
    file: str
    lower_left: Vector | None
    upper_right: Vector | None


@dataclass(frozen=True)
class NavigationInfo:
    columns: int | None
    rows: int | None
    cell_size: float | None
    clearance: float | None
    base_position: Vector | None
    normal: Vector | None
    abstract_sector_size: int | None
    link_room_id: float | None
    has_static_physics: bool
    bulk_lists_skipped: bool


@dataclass(frozen=True)
class ChunkInfo:
    is_chunk: bool
    rows: int | None
    columns: int | None
    width: float | None
    height: float | None


@dataclass(frozen=True)
class AreaLayout:
    path: Path
    area_id: int | None
    area_name: str
    layout_name: str
    start_point_name: str
    skydome_model: str
    global_wind: str
    center: Vector | None
    minimap_lower_left: Vector | None
    minimap_upper_right: Vector | None
    cutoff_height: int | None
    cutoff_enabled: bool | None
    rooms: tuple[RoomInfo, ...]
    navigation: NavigationInfo | None
    chunk: ChunkInfo | None
    light_subset_entries: int | None


def _text(value: object) -> str:
    if not isinstance(value, str):
        return ""
    return value.rstrip("\x00")


def _value(struct: Struct, label: int, default: object = None) -> object:
    field = struct.get(label)
    if field is None or field.value is None:
        return default
    return field.value


def _vector(struct: Struct, label: int) -> Vector | None:
    value = _value(struct, label)
    if not isinstance(value, list) or len(value) < 3:
        return None
    return (float(value[0]), float(value[1]), float(value[2]))


def _integer(struct: Struct, label: int) -> int | None:
    value = _value(struct, label)
    return int(value) if isinstance(value, (int, float)) else None


def _float(struct: Struct, label: int) -> float | None:
    value = _value(struct, label)
    return float(value) if isinstance(value, (int, float)) else None


def _read_room(struct: Struct) -> RoomInfo:
    return RoomInfo(
        room_id=_integer(struct, ROOM_ID),
        file=_text(_value(struct, ROOM_FILE, "")),
        lower_left=_vector(struct, ROOM_LOWER_LEFT),
        upper_right=_vector(struct, ROOM_UPPER_RIGHT),
    )


def _read_navigation(wrapper: Struct) -> NavigationInfo | None:
    grid = _value(wrapper, ARPA_AREA_GRID)
    if not isinstance(grid, Struct):
        return None
    return NavigationInfo(
        columns=_integer(grid, NAVI_COLUMNS),
        rows=_integer(grid, NAVI_ROWS),
        cell_size=_float(grid, NAVI_CELL_SIZE),
        clearance=_float(grid, NAVI_CLEARANCE),
        base_position=_vector(grid, NAVI_BASE_POSITION),
        normal=_vector(grid, NAVI_NORMAL),
        abstract_sector_size=_integer(grid, NAVI_ABSTRACT_SECTOR_SIZE),
        link_room_id=_float(grid, NAVI_LINK_ROOM_ID),
        has_static_physics=isinstance(_value(grid, NAVI_STATIC_PHYSICS), Struct),
        bulk_lists_skipped=True,
    )


def read_area_layout(path: str | Path) -> AreaLayout:
    """Read one ``ARL`` file's metadata without decoding navigation grids."""

    file_path = Path(path)
    try:
        document = read_gff4_selected(
            file_path,
            include=AREA_METADATA_LABELS,
            skip=NAVI_BULK_LABELS,
        )
    except GFF4Error as error:
        raise AreaLayoutError(f"not a readable GFF V4 area layout: {error}") from error
    if document.header.file_type != "ARL ":
        raise AreaLayoutError(f"not an ARL file: {document.header.file_type!r}")

    top = document.top_level
    rooms_value = _value(top, AREA_ROOM_LIST, [])
    rooms = tuple(
        _read_room(item) for item in rooms_value if isinstance(item, Struct)
    ) if isinstance(rooms_value, list) else ()

    navigation_value = _value(top, AREA_PATHFIND_EXPORT)
    navigation = (
        _read_navigation(navigation_value)
        if isinstance(navigation_value, Struct)
        else None
    )
    chunk = None
    if _integer(top, AREA_CHUNK_IS_CHUNK) is not None:
        chunk = ChunkInfo(
            is_chunk=bool(_integer(top, AREA_CHUNK_IS_CHUNK)),
            rows=_integer(top, AREA_CHUNK_ROWS),
            columns=_integer(top, AREA_CHUNK_COLUMNS),
            width=_float(top, AREA_CHUNK_WIDTH),
            height=_float(top, AREA_CHUNK_HEIGHT),
        )

    cutoff_enabled_value = _integer(top, AREA_CUTOFF_ENABLED)

    return AreaLayout(
        path=file_path,
        area_id=_integer(top, AREA_ID),
        area_name=_text(_value(top, AREA_NAME, "")),
        layout_name=_text(_value(top, AREA_LAYOUT_NAME, "")),
        start_point_name=_text(_value(top, AREA_START_POINT_NAME, "")),
        skydome_model=_text(_value(top, AREA_SKYDOME_MODEL, "")),
        global_wind=_text(_value(top, AREA_GLOBAL_WIND, "")),
        center=_vector(top, AREA_CENTER),
        minimap_lower_left=_vector(top, AREA_MINIMAP_LOWER_LEFT),
        minimap_upper_right=_vector(top, AREA_MINIMAP_UPPER_RIGHT),
        cutoff_height=_integer(top, AREA_CUTOFF_HEIGHT),
        cutoff_enabled=None if cutoff_enabled_value is None else bool(cutoff_enabled_value),
        rooms=rooms,
        navigation=navigation,
        chunk=chunk,
        light_subset_entries=_integer(top, AREA_LIGHT_SUBSET_TOTAL),
    )


def to_dict(layout: AreaLayout, include_rooms: bool = True) -> dict[str, object]:
    def vector(value: Vector | None) -> list[float] | None:
        return list(value) if value is not None else None

    navigation = None
    if layout.navigation is not None:
        navigation = {
            "columns": layout.navigation.columns,
            "rows": layout.navigation.rows,
            "cell_size": layout.navigation.cell_size,
            "clearance": layout.navigation.clearance,
            "base_position": vector(layout.navigation.base_position),
            "normal": vector(layout.navigation.normal),
            "abstract_sector_size": layout.navigation.abstract_sector_size,
            "link_room_id": layout.navigation.link_room_id,
            "has_static_physics": layout.navigation.has_static_physics,
            "bulk_lists_skipped": layout.navigation.bulk_lists_skipped,
        }

    payload: dict[str, object] = {
        "path": str(layout.path),
        "area_id": layout.area_id,
        "area_name": layout.area_name,
        "layout_name": layout.layout_name,
        "start_point_name": layout.start_point_name,
        "skydome_model": layout.skydome_model,
        "global_wind": layout.global_wind,
        "center": vector(layout.center),
        "minimap_lower_left": vector(layout.minimap_lower_left),
        "minimap_upper_right": vector(layout.minimap_upper_right),
        "cutoff_height": layout.cutoff_height,
        "cutoff_enabled": layout.cutoff_enabled,
        "light_subset_entries": layout.light_subset_entries,
        "room_count": len(layout.rooms),
        "navigation": navigation,
        "chunk": None
        if layout.chunk is None
        else {
            "is_chunk": layout.chunk.is_chunk,
            "rows": layout.chunk.rows,
            "columns": layout.chunk.columns,
            "width": layout.chunk.width,
            "height": layout.chunk.height,
        },
    }
    if include_rooms:
        payload["rooms"] = [
            {
                "room_id": room.room_id,
                "file": room.file,
                "lower_left": vector(room.lower_left),
                "upper_right": vector(room.upper_right),
            }
            for room in layout.rooms
        ]
    return payload


def summary(layout: AreaLayout) -> dict[str, object]:
    return {
        "path": str(layout.path),
        "area_id": layout.area_id,
        "area_name": layout.area_name,
        "layout_name": layout.layout_name,
        "start_point_name": layout.start_point_name,
        "skydome_model": layout.skydome_model,
        "global_wind": layout.global_wind,
        "room_count": len(layout.rooms),
        "room_files": [room.file for room in layout.rooms],
        "navigation_columns": None if layout.navigation is None else layout.navigation.columns,
        "navigation_rows": None if layout.navigation is None else layout.navigation.rows,
        "navigation_cell_size": None if layout.navigation is None else layout.navigation.cell_size,
        "chunk": None
        if layout.chunk is None
        else {
            "is_chunk": layout.chunk.is_chunk,
            "rows": layout.chunk.rows,
            "columns": layout.chunk.columns,
        },
        "light_subset_entries": layout.light_subset_entries,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read Dragon Age area layout metadata")
    parser.add_argument("path", type=Path)
    parser.add_argument("--summary", action="store_true", help="print compact counts")
    parser.add_argument("--no-rooms", action="store_true", help="omit the room list")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)

    layout = read_area_layout(args.path)
    payload = summary(layout) if args.summary else to_dict(layout, not args.no_rooms)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
