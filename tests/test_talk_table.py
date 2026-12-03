import json
import struct
from pathlib import Path

import pytest

from dao_port.talk_table import (
    MISSING_STRING_REF,
    TalkTableError,
    main,
    read_talk_table,
    read_talk_table_bytes,
    summary,
    table_digest,
    to_dict,
)


def _u32(value: int) -> bytes:
    return struct.pack("<I", value & 0xFFFFFFFF)


def _tag(value: str) -> bytes:
    return value.encode("ascii")[:4].ljust(4, b" ")


def _build_talk_table(
    entries: list[tuple[int, str]] | None = None,
    *,
    file_type: str = "TLK ",
    version: str = "V0.2",
) -> bytes:
    if entries is None:
        entries = [(10, "Hello"), (20, "World\x00")]

    data_offset = 0x60
    entries_start = data_offset + 0x14
    strings_start = entries_start + len(entries) * 8
    data = bytearray(strings_start + len(entries) * 0x10)

    header = (
        b"GFF "
        + b"V4.0"
        + _tag("PC")
        + _tag(file_type)
        + _tag(version)
        + _u32(2)
        + _u32(data_offset)
    )
    templates = (
        struct.pack(">I", int.from_bytes(_tag("TLK "), "big"))
        + _u32(1)
        + _u32(0x3C)
        + _u32(4)
        + struct.pack(">I", int.from_bytes(_tag("STRN"), "big"))
        + _u32(2)
        + _u32(0x48)
        + _u32(8)
    )
    fields = (
        _u32(19001)
        + _u32((0xC000 << 16) | 1)
        + _u32(0)
        + _u32(19002)
        + _u32(4)
        + _u32(0)
        + _u32(19003)
        + _u32(14)
        + _u32(4)
    )
    data[: len(header)] = header
    data[0x1C : 0x1C + len(templates)] = templates
    data[0x3C : 0x3C + len(fields)] = fields

    struct.pack_into("<I", data, data_offset, 0x10)
    struct.pack_into("<I", data, data_offset + 0x10, len(entries))
    for index, (string_id, text) in enumerate(entries):
        element = entries_start + index * 8
        string_offset = strings_start + index * 0x10
        struct.pack_into("<I", data, element, string_id)
        struct.pack_into("<I", data, element + 4, string_offset - data_offset)
        struct.pack_into("<I", data, string_offset, len(text))
        encoded = text.encode("utf-16-le")
        data[string_offset + 4 : string_offset + 4 + len(encoded)] = encoded
    return bytes(data)


def test_reads_entries_in_file_order() -> None:
    table = read_talk_table_bytes(_build_talk_table(), Path("sample.tlk"))

    assert table.path == Path("sample.tlk")
    assert [(entry.string_id, entry.text) for entry in table.entries] == [
        (10, "Hello"),
        (20, "World\x00"),
    ]
    assert table.entries[1].text.endswith("\x00")


def test_digest_uses_id_and_utf8_text() -> None:
    table = read_talk_table_bytes(_build_talk_table([(10, "Hello"), (20, "World")]))

    # Same encoding as native test: id u32 + utf8 length u32 + bytes.
    assert f"{table_digest(table):016x}" == "7e52d0a5c7105459"


def test_lookup_and_last_wins() -> None:
    table = read_talk_table_bytes(
        _build_talk_table([(10, "Hello"), (20, "World"), (10, "Again"), (30, "")])
    )

    assert table.lookup(10) == "Again"
    assert table.lookup(20) == "World"
    assert table.lookup(30) == ""
    assert table.lookup(40) is None
    assert table.lookup(40, "fallback") == "fallback"
    assert table.text_map() == {10: "Again", 20: "World", 30: ""}
    assert table.unique_ids() == 3
    assert table.duplicate_ids() == [10]


def test_summary_and_dict_shape() -> None:
    table = read_talk_table_bytes(_build_talk_table(), Path("sample.tlk"))
    payload = summary(table)

    assert payload["path"] == "sample.tlk"
    assert payload["entry_count"] == 2
    assert payload["unique_ids"] == 2
    assert payload["duplicate_ids"] == []
    assert payload["empty_text_entries"] == 0
    assert payload["digest"] == f"{table_digest(table):016x}"
    assert "entries" not in payload

    full = to_dict(table, include_entries=True)
    assert full["entries"] == [
        {"id": 10, "text": "Hello"},
        {"id": 20, "text": "World\x00"},
    ]


def test_missing_string_reference_is_data_not_error() -> None:
    table = read_talk_table_bytes(
        _build_talk_table([(MISSING_STRING_REF, ""), (7, "Text")])
    )

    assert table.lookup(MISSING_STRING_REF) == ""
    assert table.duplicate_ids() == []
    assert summary(table)["empty_text_entries"] == 1


def test_rejects_wrong_type_or_version() -> None:
    with pytest.raises(TalkTableError, match="not a talk table"):
        read_talk_table_bytes(_build_talk_table(file_type="CIF "))
    with pytest.raises(TalkTableError, match="unsupported talk table version"):
        read_talk_table_bytes(_build_talk_table(version="V0.1"))


def test_reads_from_disk(tmp_path: Path) -> None:
    path = tmp_path / "sample.tlk"
    path.write_bytes(_build_talk_table())

    table = read_talk_table(path)

    assert table.entries[1].text == "World\x00"
    assert table.lookup(20) == "World\x00"


def test_cli_summary_and_lookup(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    path = tmp_path / "sample.tlk"
    path.write_bytes(_build_talk_table())

    assert main([str(path), "--summary"]) == 0
    payload = json.loads(capsys.readouterr().out)
    assert payload["entry_count"] == 2

    assert main([str(path), "--id", "10"]) == 0
    lookup = json.loads(capsys.readouterr().out)
    assert lookup == {"id": 10, "found": True, "text": "Hello"}

    assert main([str(path), "--id", "999"]) == 0
    lookup = json.loads(capsys.readouterr().out)
    assert lookup == {"id": 999, "found": False, "text": None}
