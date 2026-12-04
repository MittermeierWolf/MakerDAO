import struct
from pathlib import Path

import pytest

from dao_port.gff4 import (
    GFF4Error,
    locate_list,
    read_gff4,
    read_gff4_bytes,
    read_gff4_selected,
    read_gff4_structure_bytes,
)


def _u32(value: int) -> bytes:
    return struct.pack("<I", value & 0xFFFFFFFF)


def _tag(value: str) -> bytes:
    return value.encode("ascii")[:4].ljust(4, b" ")


def _build_sample() -> bytes:
    data_offset = 0x80
    header = (
        b"GFF "
        + b"V4.0"
        + _tag("PC")
        + _tag("CIF")
        + _tag("V0.1")
        + _u32(2)
        + _u32(data_offset)
    )  # 0x1C bytes

    templates = (
        struct.pack(">I", int.from_bytes(_tag("TEST"), "big"))
        + _u32(4)
        + _u32(0x3C)
        + _u32(0x20)
        + struct.pack(">I", int.from_bytes(_tag("NEST"), "big"))
        + _u32(1)
        + _u32(0x6C)
        + _u32(0x10)
    )

    fields = b"".join(
        [
            _u32(0x1001) + _u32(4) + _u32(0),
            _u32(0x1002) + _u32(14) + _u32(4),
            _u32(0x1003) + _u32((0x8000 << 16) | 4) + _u32(8),
            _u32(0x1004) + _u32((0x4000 << 16) | 1) + _u32(12),
            _u32(0x2001) + _u32(4) + _u32(0),
        ]
    )

    data = bytearray(0xB0)
    struct.pack_into("<I", data, 0x80, 42)
    struct.pack_into("<I", data, 0x84, 0x1C)
    struct.pack_into("<I", data, 0x88, 0x24)
    struct.pack_into("<I", data, 0x8C, 7)
    struct.pack_into("<I", data, 0x9C, 2)
    data[0xA0:0xA4] = "hi".encode("utf-16-le")
    struct.pack_into("<I", data, 0xA4, 2)
    struct.pack_into("<I", data, 0xA8, 7)
    struct.pack_into("<I", data, 0xAC, 8)

    payload = header + templates + fields + bytes(data[: data_offset])
    return payload[:data_offset] + bytes(data[data_offset:])


def test_reads_header_templates_and_values(tmp_path: Path) -> None:
    path = tmp_path / "sample.cif"
    path.write_bytes(_build_sample())

    document = read_gff4(path)

    assert document.header.file_type == "CIF "
    assert document.header.type_version == "V0.1"
    assert document.header.struct_count == 2
    assert document.header.data_offset == 0x80

    assert [template.label_tag for template in document.templates] == ["TEST", "NEST"]
    assert document.templates[0].fields[2].is_list is True
    assert document.templates[0].fields[3].is_struct is True

    values = {field.label: field.value for field in document.top_level.fields}
    assert values[0x1001] == 42
    assert values[0x1002] == "hi"
    assert values[0x1003] == [7, 8]
    nested = values[0x1004]
    assert nested.fields[0].value == 7


def _build_generic_sample() -> bytes:
    data_offset = 0x60
    header = b"GFF " + b"V4.0" + _tag("PC") + _tag("TEST") + _tag("V0.1") + _u32(1) + _u32(data_offset)
    template = (
        struct.pack(">I", int.from_bytes(_tag("GEN "), "big"))
        + _u32(3)
        + _u32(0x2C)
        + _u32(0x20)
    )
    fields = b"".join(
        [
            _u32(0x1001) + _u32((0x2000 << 16) | 65535) + _u32(0x00),
            _u32(0x1002) + _u32((0x8000 << 16) | 14) + _u32(0x10),
            _u32(0x1003) + _u32(4) + _u32(0x18),
        ]
    )
    data = bytearray(0xC8)
    struct.pack_into("<I", data, 0x00, 5)  # generic element: sint32
    struct.pack_into("<I", data, 0x04, 0x30)  # relative pointer to the value
    struct.pack_into("<I", data, 0x10, 0x38)  # string-list block
    struct.pack_into("<I", data, 0x18, 7)
    struct.pack_into("<i", data, 0x30, -123)
    struct.pack_into("<I", data, 0x38, 2)
    struct.pack_into("<I", data, 0x3C, 0x48)
    struct.pack_into("<I", data, 0x40, 0x58)
    for offset, text in ((0x48, "hi\x00"), (0x58, "yo\x00")):
        struct.pack_into("<I", data, offset, len(text))
        data[offset + 4 : offset + 4 + len(text) * 2] = text.encode("utf-16-le")
    return header + template + fields + bytes(data_offset - (0x1C + 16 + len(fields))) + bytes(data)


def test_reads_generic_and_string_lists(tmp_path: Path) -> None:
    path = tmp_path / "generic.gff"
    path.write_bytes(_build_generic_sample())

    document = read_gff4(path)
    values = {field.label: field for field in document.top_level.fields}

    generic = values[0x1001].value
    assert generic.fields[0].value == -123
    assert values[0x1002].value == ["hi\x00", "yo\x00"]
    assert values[0x1003].value == 7


def test_selected_reads_only_requested_top_level_fields(tmp_path: Path) -> None:
    path = tmp_path / "sample.cif"
    path.write_bytes(_build_sample())

    document = read_gff4_selected(path, include={0x1001, 0x1003})
    values = {field.label: field.value for field in document.top_level.fields}

    assert values == {0x1001: 42, 0x1003: [7, 8]}


def test_selected_reads_skip_nested_fields(tmp_path: Path) -> None:
    path = tmp_path / "sample.cif"
    path.write_bytes(_build_sample())

    document = read_gff4_selected(path, include={0x1004}, skip=frozenset({0x2001}))
    nested = document.top_level.get(0x1004)

    assert nested is not None
    assert nested.value.fields == ()


def test_in_memory_reader_matches_file_reader(tmp_path: Path) -> None:
    raw = _build_sample()
    path = tmp_path / "sample.cif"
    path.write_bytes(raw)

    from_file = read_gff4(path)
    from_bytes = read_gff4_bytes(raw)
    header, templates = read_gff4_structure_bytes(raw)

    assert header == from_file.header
    assert templates == from_file.templates
    assert from_bytes.top_level == from_file.top_level


def test_locate_list_returns_raw_block_without_decoding(tmp_path: Path) -> None:
    raw = _build_sample()
    document = read_gff4_bytes(raw)

    located = locate_list(raw, document, document.top_level, 0x1003)

    assert located is not None
    assert located.count == 2
    assert located.element_type == 4
    assert located.element_size == 4
    assert located.offset == 0xA8
    assert int.from_bytes(raw[located.offset : located.offset + 4], "little") == 7


def test_truncated_file_is_rejected(tmp_path: Path) -> None:
    path = tmp_path / "broken.cif"
    path.write_bytes(b"GFF V4.0PC")

    with pytest.raises(GFF4Error):
        read_gff4(path)


def test_shared_string_variant_is_rejected_explicitly(tmp_path: Path) -> None:
    path = tmp_path / "shared.gff"
    path.write_bytes(b"GFF V4.1" + b"PC  " + b"TEST" + b"V0.1" + _u32(1) + _u32(0) + _u32(0) + _u32(0x24))

    with pytest.raises(GFF4Error, match="shared strings"):
        read_gff4(path)


def test_non_gff_file_is_rejected(tmp_path: Path) -> None:
    path = tmp_path / "plain.bin"
    path.write_bytes(b"ERF V2.0" + bytes(64))

    with pytest.raises(GFF4Error):
        read_gff4(path)


def _build_reference_struct_list() -> bytes:
    """A struct list flagged as a reference list (FLAG_LIST|FLAG_STRUCT|FLAG_REFERENCE).

    The field points directly at the count-prefixed block and every element is
    itself a relative pointer. This is the layout used by shipped ``.msh``
    chunk lists; it must not be decoded as an inline list.
    """

    data_offset = 0x60
    header = (
        b"GFF "
        + b"V4.0"
        + _tag("PC")
        + _tag("MESH")
        + _tag("V0.1")
        + _u32(2)
        + _u32(data_offset)
    )
    templates = (
        struct.pack(">I", int.from_bytes(_tag("ROOT"), "big"))
        + _u32(1)
        + _u32(0x3C)
        + _u32(0x10)
        + struct.pack(">I", int.from_bytes(_tag("ITEM"), "big"))
        + _u32(1)
        + _u32(0x48)
        + _u32(0x04)
    )
    fields = (
        _u32(0x1001) + _u32((0xE000 << 16) | 1) + _u32(0)
        + _u32(0x2001) + _u32(4) + _u32(0)
    )
    data = bytearray(0xA0 - data_offset)
    struct.pack_into("<I", data, 0x00, 0x10)  # root -> list block
    struct.pack_into("<I", data, 0x10, 2)  # list count
    struct.pack_into("<I", data, 0x14, 0x20)  # element 0 -> item
    struct.pack_into("<I", data, 0x18, 0x30)  # element 1 -> item
    struct.pack_into("<I", data, 0x20, 111)
    struct.pack_into("<I", data, 0x30, 222)
    return header + templates + fields + bytes(data_offset - (0x1C + len(templates) + len(fields))) + bytes(data)


def test_reads_reference_struct_list() -> None:
    raw = _build_reference_struct_list()
    document = read_gff4_bytes(raw)
    field = document.top_level.get(0x1001)

    assert field is not None
    assert field.is_list is True
    assert len(field.value) == 2
    assert [item.fields[0].value for item in field.value] == [111, 222]
    assert [item.position for item in field.value] == [
        document.header.data_offset + 0x20,
        document.header.data_offset + 0x30,
    ]


def test_locate_list_handles_reference_struct_list() -> None:
    raw = _build_reference_struct_list()
    document = read_gff4_bytes(raw)

    located = locate_list(raw, document, document.top_level, 0x1001)

    assert located is not None
    assert located.count == 2
    assert located.is_struct is True
    assert located.is_reference is True
    assert located.element_size == 4
    assert located.offset == document.header.data_offset + 0x14
    assert int.from_bytes(raw[located.offset : located.offset + 4], "little") == 0x20
