from pathlib import Path

import pytest

from dao_port.gff4 import FieldValue, Struct
from dao_port.room_layout import (
    RoomLayout,
    RoomLayoutError,
    RoomModel,
    _read_fog,
    _read_model,
    read_room_layout,
    summary,
    to_dict,
)


def _rim(path: Path, entries: dict[str, bytes]) -> None:
    names = list(entries)
    table_size = 0x20 + 72 * len(names)
    header = "ERF V2.0".encode("utf-16le")
    header += len(names).to_bytes(4, "little") + (0x20).to_bytes(4, "little") + bytes(8)
    table = b""
    payload = b""
    for name in names:
        data = entries[name]
        table += name.encode("utf-16le").ljust(64, b"\x00")
        table += (table_size + len(payload)).to_bytes(4, "little")
        table += len(data).to_bytes(4, "little")
        payload += data
    path.write_bytes(header + table + payload)


def _field(label: int, value: object, type_name: str = "test") -> FieldValue:
    return FieldValue(
        label=label,
        label_tag=None,
        type=0,
        type_name=type_name,
        is_list=False,
        value=value,
    )


def _struct(*fields: FieldValue) -> Struct:
    return Struct(template_index=0, label=0, label_tag=None, fields=tuple(fields))


def test_model_fields_are_mapped() -> None:
    model = _struct(
        _field(3061, 13),
        _field(3062, "prp_stage\x00"),
        _field(3063, "prp_stage_0\x00"),
        _field(3059, 1.5),
        _field(4, [1.0, 2.0, 3.0]),
        _field(5, [0.0, 0.0, 0.0, 1.0]),
        _field(3321, [4.0, 5.0, 6.0]),
        _field(3322, 2.5),
        _field(3320, "instance\x00"),
        _field(3504, "idle\x00"),
        _field(3505, "tree\x00"),
        _field(3109, 2),
    )

    result = _read_model(model)

    assert result.model_id == 13
    assert result.name == "prp_stage"
    assert result.file == "prp_stage_0"
    assert result.scale == 1.5
    assert result.position == (1.0, 2.0, 3.0)
    assert result.orientation == (0.0, 0.0, 0.0, 1.0)
    assert result.bounds_center == (4.0, 5.0, 6.0)
    assert result.bounds_radius == 2.5
    assert result.instance_id == "instance"
    assert result.default_animation == "idle"
    assert result.blend_tree == "tree"
    # Per-model flag (``3109``): 0 for ordinary props, 2 for FX/snow/hangings.
    assert result.flag == 2


def test_model_without_flag_leaves_it_empty() -> None:
    result = _read_model(_struct(_field(3063, "prp_plain_0\x00")))

    assert result.flag is None


def test_fog_fields_are_mapped() -> None:
    fog = _struct(
        _field(3168, 1),
        _field(3165, [0.1, 0.2, 0.3]),
        _field(3169, 10.0),
        _field(3166, 100.0),
        _field(3167, 0.75),
    )

    result = _read_fog(fog)

    assert result.enabled is True
    assert result.color == (0.1, 0.2, 0.3)
    assert result.min_distance == 10.0
    assert result.max_distance == 100.0
    assert result.max_intensity == 0.75


def test_non_gff_payload_is_rejected(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"room.rml": b"not a gff"})

    with pytest.raises(RoomLayoutError):
        read_room_layout(container, "room.rml")


def test_summary_and_dict_serialize_room() -> None:
    layout = RoomLayout(
        container=Path("env.rim"),
        entry="env_0_1_0.rml",
        position=(1.0, 2.0, 3.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        models=(
            RoomModel(
                model_id=1,
                name="prp_stage",
                file="prp_stage_0",
                scale=1.0,
                position=None,
                orientation=None,
                bounds_center=None,
                bounds_radius=None,
                instance_id="",
                default_animation="",
                blend_tree="",
            ),
        ),
        fog=_read_fog(_struct()),
        scatter_prototype="",
        scatter_msi_data="",
    )

    compact = summary(layout)
    full = to_dict(layout)

    assert compact["models"] == 1
    assert compact["model_files"] == ["prp_stage_0"]
    assert full["model_count"] == 1
    assert full["models"][0]["file"] == "prp_stage_0"
