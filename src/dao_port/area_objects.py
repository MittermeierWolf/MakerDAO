"""Read the gameplay objects of one area from its ``ARE`` file.

An ``ARE`` is GFF V3.2 (``ARE V3.2``) and lives in the layout RIM of the
module, not in the environment RIM. It lists the creatures, placeables,
triggers, waypoints, sounds and stages that belong to one area, plus a small
set of area-wide settings (layout name, music, teleport flag).

Several areas can share one environment (``lak100d`` serves four areas), so
the objects here are what makes an area distinct from its environment. This
module reads the metadata only: it does not instantiate objects, resolve their
templates (``.utc``/``.utp``/...), or touch the installation.
"""

from __future__ import annotations

import argparse
import json
import logging
from dataclasses import dataclass, field
from pathlib import Path

from .gff3 import GFF3Error, Struct3, read_gff3_bytes
from .resource_container import ResourcePayloadError, read_entry_payload

logger = logging.getLogger(__name__)

OBJECT_LISTS = (
    "CreatureList",
    "PlaceableList",
    "TriggerList",
    "WaypointList",
    "SoundList",
    "StageList",
)

# Field names shared by most object lists.
POSITION_FIELDS = ("XPosition", "YPosition", "ZPosition")
ORIENTATION_FIELDS = ("XOrientation", "YOrientation", "ZOrientation", "WOrientation")

KIND_NAMES = {
    "CreatureList": "creature",
    "PlaceableList": "placeable",
    "TriggerList": "trigger",
    "WaypointList": "waypoint",
    "SoundList": "sound",
    "StageList": "stage",
}


class AreaObjectsError(ValueError):
    """Raised when an ``ARE`` payload cannot be interpreted."""


@dataclass(frozen=True)
class AreaObject:
    """One placed object, with the fields the runtime needs to spawn it."""

    kind: str
    template_resref: str | None
    tag: str | None
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    active: bool | None = None
    initial_state: int | None = None
    room_id: int | None = None
    sound: str | None = None
    group: int | None = None
    #: ARE SoundList presentation fields used by the ambient audio mixer.
    sound_volume_db: float = 0.0
    sound_pitch: float = 0.0
    sound_fade_in_ms: float | None = None
    sound_fade_out_ms: float | None = None
    sound_max_distance_mult: float | None = None
    sound_cone_inside: float = 360.0
    sound_cone_outside: float = 360.0
    sound_cone_volume_db: float = 0.0
    sound_priority: int | None = None
    sound_occludable: bool | None = None
    #: Trigger polygon vertices from ``Geometry``: offsets relative to
    #: ``position`` in local XY (Z is the vertex terrain height).
    geometry: tuple[tuple[float, float, float], ...] = ()


@dataclass(frozen=True)
class AreaVariable:
    name: str
    type: int
    value: object


@dataclass(frozen=True)
class AreaObjects:
    path: Path | None
    tag: str | None
    layout: str | None
    music_preset: str | None
    reverb_preset: str | None
    no_teleport: bool | None
    north: int | None
    objects: tuple[AreaObject, ...] = ()
    variables: tuple[AreaVariable, ...] = ()
    counts: dict[str, int] = field(default_factory=dict)

    def of_kind(self, kind: str) -> tuple[AreaObject, ...]:
        return tuple(item for item in self.objects if item.kind == kind)


def _string(struct: Struct3, name: str) -> str | None:
    value = struct.get(name)
    return value if isinstance(value, str) else None


def _number(struct: Struct3, name: str) -> float | int | None:
    value = struct.get(name)
    return value if isinstance(value, (int, float)) and not isinstance(value, bool) else None


def _position(struct: Struct3) -> tuple[float, float, float]:
    return tuple(float(_number(struct, name) or 0.0) for name in POSITION_FIELDS)  # type: ignore[return-value]


def _orientation(struct: Struct3) -> tuple[float, float, float, float]:
    return tuple(float(_number(struct, name) or 0.0) for name in ORIENTATION_FIELDS)  # type: ignore[return-value]


def _read_object(kind: str, struct: Struct3) -> AreaObject:
    active = _number(struct, "Active")
    initial_state = _number(struct, "InitialState")
    room_id = _number(struct, "RoomID1")
    group = _number(struct, "Group")
    sound = _string(struct, "Sound")
    priority = _number(struct, "Priority")
    occludable = _number(struct, "Occludable")
    return AreaObject(
        kind=kind,
        template_resref=_string(struct, "TemplateResRef"),
        tag=_string(struct, "Tag"),
        position=_position(struct),
        orientation=_orientation(struct),
        active=None if active is None else bool(active),
        initial_state=None if initial_state is None else int(initial_state),
        room_id=None if room_id is None else int(room_id),
        sound=sound,
        group=None if group is None else int(group),
        sound_volume_db=float(_number(struct, "Volume") or 0.0) if sound is not None else 0.0,
        sound_pitch=float(_number(struct, "Pitch") or 0.0) if sound is not None else 0.0,
        sound_fade_in_ms=_number(struct, "FadeIn") if sound is not None else None,
        sound_fade_out_ms=_number(struct, "FadeOut") if sound is not None else None,
        sound_max_distance_mult=(
            _number(struct, "MaxDistanceMult") if sound is not None else None
        ),
        sound_cone_inside=(
            float(_number(struct, "ConeInside") or 360.0) if sound is not None else 360.0
        ),
        sound_cone_outside=(
            float(_number(struct, "ConeOutside") or 360.0) if sound is not None else 360.0
        ),
        sound_cone_volume_db=(
            float(_number(struct, "ConeVolume") or 0.0) if sound is not None else 0.0
        ),
        sound_priority=None if priority is None or sound is None else int(priority),
        sound_occludable=None if occludable is None or sound is None else bool(occludable),
        geometry=_geometry(struct),
    )


def _geometry(struct: Struct3) -> tuple[tuple[float, float, float], ...]:
    points = struct.get("Geometry")
    if not isinstance(points, list):
        return ()
    result: list[tuple[float, float, float]] = []
    for point in points:
        result.append(
            (
                float(_number(point, "XPoint") or 0.0),
                float(_number(point, "YPoint") or 0.0),
                float(_number(point, "ZPoint") or 0.0),
            )
        )
    return tuple(result)


def _read_variables(root: Struct3) -> tuple[AreaVariable, ...]:
    table = root.get("VarTable")
    if not isinstance(table, list):
        return ()
    variables: list[AreaVariable] = []
    for entry in table:
        name = _string(entry, "Name")
        if name is None:
            continue
        variables.append(
            AreaVariable(
                name=name,
                type=int(_number(entry, "Type") or 0),
                value=entry.get("Value"),
            )
        )
    return tuple(variables)


def _read_list(root: Struct3, label: str) -> list[Struct3]:
    value = root.get(label)
    if value is None:
        return []
    if not isinstance(value, list):
        raise AreaObjectsError(f"{label} is not a list")
    return value


def read_area_objects(data: bytes, path: Path | None = None) -> AreaObjects:
    """Parse an ``ARE`` payload into area metadata and placed objects."""

    try:
        file = read_gff3_bytes(data, path)
    except GFF3Error as error:
        raise AreaObjectsError(f"cannot read ARE payload: {error}") from error
    if file.file_type != "ARE":
        raise AreaObjectsError(f"payload is not an ARE file: {file.file_type!r}")
    root = file.root

    objects: list[AreaObject] = []
    counts: dict[str, int] = {}
    for label in OBJECT_LISTS:
        kind = KIND_NAMES[label]
        entries = _read_list(root, label)
        counts[kind] = len(entries)
        for entry in entries:
            objects.append(_read_object(kind, entry))

    no_teleport = _number(root, "NoTeleport")
    north = _number(root, "North")
    logger.debug(
        "area %r: %d objects (%s), %d variables",
        _string(root, "Tag"),
        len(objects),
        ", ".join(f"{kind}={count}" for kind, count in counts.items()),
        len(_read_list(root, "VarTable")),
    )
    return AreaObjects(
        path=path,
        tag=_string(root, "Tag"),
        layout=_string(root, "Layout"),
        music_preset=_string(root, "MusicPreset"),
        reverb_preset=_string(root, "ReverbPreset"),
        no_teleport=None if no_teleport is None else bool(no_teleport),
        north=None if north is None else int(north),
        objects=tuple(objects),
        variables=_read_variables(root),
        counts=counts,
    )


def read_area_objects_file(path: str | Path) -> AreaObjects:
    file_path = Path(path)
    return read_area_objects(file_path.read_bytes(), file_path)


def read_area_objects_from_rim(container: str | Path, entry: str) -> AreaObjects:
    """Read one ``.are`` entry from a layout RIM without extracting it."""

    data = read_entry_payload(container, entry)
    return read_area_objects(data, Path(container))


def _object_to_dict(item: AreaObject) -> dict[str, object]:
    return {
        "kind": item.kind,
        "template_resref": item.template_resref,
        "tag": item.tag,
        "position": list(item.position),
        "orientation": list(item.orientation),
        "active": item.active,
        "initial_state": item.initial_state,
        "room_id": item.room_id,
        "sound": item.sound,
        "group": item.group,
        "geometry": [list(point) for point in item.geometry],
    }


def to_dict(area: AreaObjects, include_objects: bool = False) -> dict[str, object]:
    payload: dict[str, object] = {
        "path": None if area.path is None else str(area.path),
        "tag": area.tag,
        "layout": area.layout,
        "music_preset": area.music_preset,
        "reverb_preset": area.reverb_preset,
        "no_teleport": area.no_teleport,
        "north": area.north,
        "counts": dict(area.counts),
        "object_count": len(area.objects),
        "variables": [
            {"name": variable.name, "type": variable.type, "value": variable.value}
            for variable in area.variables
        ],
    }
    if include_objects:
        payload["objects"] = [_object_to_dict(item) for item in area.objects]
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read area objects from an ARE file")
    parser.add_argument("path", type=Path, help=".are file or ERF/RIM container")
    parser.add_argument("--entry", help="entry name when path is a container")
    parser.add_argument("--objects", action="store_true", help="include every object")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log reading details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    try:
        if args.entry:
            area = read_area_objects_from_rim(args.path, args.entry)
        else:
            area = read_area_objects_file(args.path)
    except (AreaObjectsError, ResourcePayloadError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(to_dict(area, args.objects), ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
