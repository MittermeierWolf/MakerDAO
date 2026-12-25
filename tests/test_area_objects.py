import json
from pathlib import Path

import pytest
from gff3_builder import BYTE, FLOAT, INT, LIST, LOCSTRING, RESREF, STRING, build_gff3

from dao_port.area_objects import (
    AreaObjectsError,
    main,
    read_area_objects,
    to_dict,
)


def _object(type_id: int, template: str, tag: str, x: float, y: float, z: float, **extra: object) -> dict:
    fields: list[tuple[str, int, object]] = [
        ("TemplateResRef", RESREF, template),
        ("Tag", STRING, tag),
        ("XPosition", FLOAT, x),
        ("YPosition", FLOAT, y),
        ("ZPosition", FLOAT, z),
        ("XOrientation", FLOAT, 0.0),
        ("YOrientation", FLOAT, 0.0),
        ("ZOrientation", FLOAT, 0.1),
        ("WOrientation", FLOAT, 0.99),
    ]
    for name, value in extra.items():
        if isinstance(value, bool):
            fields.append((name, INT, int(value)))
        elif isinstance(value, int):
            fields.append((name, INT, value))
        elif isinstance(value, float):
            fields.append((name, FLOAT, value))
        elif isinstance(value, str):
            fields.append((name, STRING, value))
        else:
            raise TypeError(name)
    return {"type_id": type_id, "fields": fields}


def _are_payload() -> bytes:
    trigger = _object(1, "arl100tr_tomas_bridge", "arl100tr_tomas_bridge", 300.5, 400.3, 43.1, Active=1)
    trigger["fields"].append(
        (
            "Geometry",
            LIST,
            [
                {
                    "type_id": 3,
                    "fields": [
                        ("XPoint", FLOAT, 1.0),
                        ("YPoint", FLOAT, 2.0),
                        ("ZPoint", FLOAT, 3.0),
                    ],
                }
            ],
        )
    )
    waypoint = {
        "type_id": 2,
        "fields": [
            ("Tag", STRING, "arl100wp_start"),
            ("XPosition", FLOAT, 279.0),
            ("YPosition", FLOAT, 398.4),
            ("ZPosition", FLOAT, 39.7),
            ("XOrientation", FLOAT, 0.0),
            ("YOrientation", FLOAT, 0.0),
            ("ZOrientation", FLOAT, -0.93),
            ("WOrientation", FLOAT, 0.36),
            ("Group", INT, 2),
        ],
    }
    sound = {
        "type_id": 6,
        "fields": [
            ("Tag", STRING, "amb_waterwheel_lp"),
            ("Sound", STRING, "global_amb_glo/exterior_ambience/3d_placeables/waterwheel_em"),
            ("XPosition", FLOAT, 298.3),
            ("YPosition", FLOAT, 321.1),
            ("ZPosition", FLOAT, 4.0),
            ("XOrientation", FLOAT, 0.0),
            ("YOrientation", FLOAT, 0.0),
            ("ZOrientation", FLOAT, 1.0),
            ("WOrientation", FLOAT, 0.0),
            ("Active", INT, 1),
        ],
    }
    variable = {
        "type_id": 0,
        "fields": [
            ("Name", STRING, "AREA_COUNTER_1"),
            ("Type", BYTE, 1),
            ("Value", INT, 0),
        ],
    }
    root = {
        "type_id": 0,
        "fields": [
            ("Tag", STRING, "test_area"),
            ("Layout", STRING, "lak100d"),
            ("Name", LOCSTRING, {"string_ref": 16042}),
            ("MusicPreset", STRING, "music\\ARL_Eamon_village_day"),
            ("ReverbPreset", STRING, ""),
            ("NoTeleport", BYTE, 1),
            ("North", INT, 0),
            ("CreatureList", LIST, [_object(4, "arl150cr_lloyd", "arl150cr_lloyd", 255.8, 289.5, 1.9, Active=0)]),
            (
                "PlaceableList",
                LIST,
                [_object(9, "arl100ip_door_kaitlyn", "arl100ip_door_kaitlyn", 270.0, 272.2, 2.2, Active=1, RoomID1=262147)],
            ),
            ("TriggerList", LIST, [trigger]),
            ("WaypointList", LIST, [waypoint]),
            ("SoundList", LIST, [sound]),
            ("StageList", LIST, []),
            ("VarTable", LIST, [variable]),
        ],
    }
    return build_gff3("ARE", "V3.2", root)


def test_area_metadata_is_read() -> None:
    area = read_area_objects(_are_payload())

    assert area.tag == "test_area"
    assert area.layout == "lak100d"
    assert area.music_preset == "music\\ARL_Eamon_village_day"
    assert area.reverb_preset == ""
    assert area.no_teleport is True
    assert area.north == 0


def test_every_object_list_is_counted_and_placed() -> None:
    area = read_area_objects(_are_payload())

    assert area.counts == {
        "creature": 1,
        "placeable": 1,
        "trigger": 1,
        "waypoint": 1,
        "sound": 1,
        "stage": 0,
    }
    assert len(area.objects) == 5
    assert len(area.of_kind("creature")) == 1
    assert len(area.of_kind("stage")) == 0


def test_object_position_and_orientation_are_decoded() -> None:
    area = read_area_objects(_are_payload())
    creature = area.of_kind("creature")[0]

    assert creature.template_resref == "arl150cr_lloyd"
    assert creature.tag == "arl150cr_lloyd"
    assert creature.position == pytest.approx((255.8, 289.5, 1.9), abs=1e-3)
    assert creature.orientation == pytest.approx((0.0, 0.0, 0.1, 0.99))
    assert creature.active is False


def test_kind_specific_fields_are_kept() -> None:
    area = read_area_objects(_are_payload())

    placeable = area.of_kind("placeable")[0]
    waypoint = area.of_kind("waypoint")[0]
    sound = area.of_kind("sound")[0]
    trigger = area.of_kind("trigger")[0]

    assert trigger.geometry == ((1.0, 2.0, 3.0),)

    assert placeable.room_id == 262147
    assert placeable.active is True
    assert waypoint.group == 2
    assert waypoint.template_resref is None
    assert sound.sound == "global_amb_glo/exterior_ambience/3d_placeables/waterwheel_em"
    assert sound.active is True


def test_variables_are_read() -> None:
    area = read_area_objects(_are_payload())

    assert len(area.variables) == 1
    variable = area.variables[0]
    assert variable.name == "AREA_COUNTER_1"
    assert variable.type == 1
    assert variable.value == 0


def test_payload_without_object_lists_is_empty() -> None:
    payload = build_gff3(
        "ARE",
        "V3.2",
        {"type_id": 0, "fields": [("Tag", STRING, "empty")]},
    )

    area = read_area_objects(payload)

    assert area.tag == "empty"
    assert area.objects == ()
    assert all(count == 0 for count in area.counts.values())


def test_non_are_payload_is_rejected() -> None:
    payload = build_gff3("UTP", "V3.2", {"type_id": 0, "fields": []})

    with pytest.raises(AreaObjectsError, match="not an ARE"):
        read_area_objects(payload)


def test_to_dict_can_include_objects() -> None:
    area = read_area_objects(_are_payload())

    summary = to_dict(area)
    detailed = to_dict(area, include_objects=True)

    assert "objects" not in summary
    assert summary["counts"]["creature"] == 1
    assert len(detailed["objects"]) == 5
    assert detailed["objects"][0]["kind"] == "creature"


def test_cli_reads_a_file(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    path = tmp_path / "test_area.are"
    path.write_bytes(_are_payload())

    assert main([str(path), "--objects"]) == 0

    payload = json.loads(capsys.readouterr().out)
    assert payload["tag"] == "test_area"
    assert payload["object_count"] == 5
    assert len(payload["objects"]) == 5
