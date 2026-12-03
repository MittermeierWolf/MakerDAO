import struct

import pytest

from dao_port.gff3 import GFF3Error, read_gff3_bytes
from gff3_builder import (
    BYTE,
    FLOAT,
    INT,
    LIST,
    LOCSTRING,
    RESREF,
    STRING,
    STRUCT,
    build_gff3,
)


def _payload() -> bytes:
    creature = {
        "type_id": 4,
        "fields": [
            ("TemplateResRef", RESREF, "test_creature"),
            ("Tag", STRING, "creature_tag"),
            ("XPosition", FLOAT, 1.5),
            ("Active", INT, 1),
        ],
    }
    variable = {
        "type_id": 0,
        "fields": [
            ("Name", STRING, "AREA_COUNTER_1"),
            ("Type", BYTE, 1),
            ("Value", INT, 7),
        ],
    }
    root = {
        "type_id": 0,
        "fields": [
            ("Tag", STRING, "test_area"),
            ("Layout", STRING, "lak100d"),
            ("NoTeleport", BYTE, 1),
            ("Name", LOCSTRING, {"string_ref": 4242, "strings": {0: "Redcliffe"}}),
            ("CreatureList", LIST, [creature]),
            ("VarTable", LIST, [variable]),
        ],
    }
    return build_gff3("ARE", "V3.2", root)


def test_header_and_file_type_are_read() -> None:
    file = read_gff3_bytes(_payload())

    assert file.file_type == "ARE"
    assert file.header.version == "V3.2"
    assert file.struct_count == 3
    assert file.header.field_count == 13
    assert file.header.label_count == 11


def test_cexostring_uses_a_u32_length_prefix() -> None:
    root = read_gff3_bytes(_payload()).root

    assert root.get("Tag") == "test_area"
    assert root.get("Layout") == "lak100d"
    assert root.fields["Tag"].type_name == "string"


def test_resref_uses_a_u8_length_prefix() -> None:
    creature = read_gff3_bytes(_payload()).root.get("CreatureList")[0]

    assert creature.get("TemplateResRef") == "test_creature"
    assert creature.fields["TemplateResRef"].type_name == "resref"


def test_locstring_keeps_string_ref_and_inline_strings() -> None:
    name = read_gff3_bytes(_payload()).root.get("Name")

    assert name["string_ref"] == 4242
    assert name["strings"] == {0: "Redcliffe"}


def test_nested_lists_and_inline_values_are_read() -> None:
    file = read_gff3_bytes(_payload())
    creature = file.root.get("CreatureList")[0]
    variable = file.root.get("VarTable")[0]

    assert creature.get("XPosition") == pytest.approx(1.5)
    assert creature.get("Active") == 1
    assert variable.get("Name") == "AREA_COUNTER_1"
    assert variable.get("Type") == 1
    assert variable.get("Value") == 7


def test_nested_struct_field_is_read() -> None:
    inner = {"type_id": 2, "fields": [("Tag", STRING, "inner")]}
    root = {"type_id": 0, "fields": [("Child", STRUCT, inner)]}

    file = read_gff3_bytes(build_gff3("ARE", "V3.2", root))

    assert file.root.get("Child").get("Tag") == "inner"


def test_single_field_struct_uses_direct_field_table_index() -> None:
    child = {"type_id": 2, "fields": [("Value", INT, 42)]}
    root = {"type_id": 0, "fields": [("Before", INT, 7), ("Child", STRUCT, child)]}

    payload = build_gff3("UTC", "V3.2", root)
    field_indices_bytes = struct.unpack_from("<I", payload, 44)[0]
    assert field_indices_bytes == 8
    assert struct.unpack_from("<I", payload, 56 + 12 + 4)[0] == 1

    file = read_gff3_bytes(payload)

    assert file.root.get("Child").get("Value") == 42


def test_single_field_struct_rejects_out_of_range_field_index() -> None:
    payload = bytearray(build_gff3("UTC", "V3.2", {"type_id": 0, "fields": [("Value", INT, 42)]}))
    struct.pack_into("<I", payload, 56 + 4, 99)

    with pytest.raises(GFF3Error, match="field 99 is out of range"):
        read_gff3_bytes(bytes(payload))


def test_non_v3_version_is_rejected() -> None:
    payload = build_gff3("ARE", "V4.0", {"type_id": 0, "fields": []})

    with pytest.raises(GFF3Error, match="unsupported GFF3 version"):
        read_gff3_bytes(payload)


def test_truncated_string_is_rejected() -> None:
    payload = bytearray(_payload())
    field_data_offset = struct.unpack_from("<I", payload, 8 + 6 * 4)[0]
    struct.pack_into("<I", payload, field_data_offset, 0xFFFF)

    with pytest.raises(GFF3Error, match="string text is truncated"):
        read_gff3_bytes(bytes(payload))


def test_struct_count_must_match_the_table_layout() -> None:
    payload = bytearray(_payload())
    struct.pack_into("<I", payload, 12, 999)

    with pytest.raises(GFF3Error, match="struct count"):
        read_gff3_bytes(bytes(payload))
