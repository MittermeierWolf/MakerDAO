from pathlib import Path

from dao_port.resource_inventory import inspect_header, inspect_table, inventory, validate_table


def test_erf_v2_header_is_recognized(tmp_path: Path) -> None:
    path = tmp_path / "sample.erf"
    path.write_bytes("ERF V2.0".encode("utf-16le") + bytes(range(16)))

    header = inspect_header(path, tmp_path)

    assert header.recognized
    assert header.signature == "ERF V2.0"
    assert header.version == "V2.0"
    assert header.path == "sample.erf"


def test_erf_v22_header_is_recognized(tmp_path: Path) -> None:
    path = tmp_path / "sample.erf"
    path.write_bytes("ERF V2.2".encode("utf-16le") + bytes(16))

    header = inspect_header(path, tmp_path)

    assert header.recognized
    assert header.version == "V2.2"


def test_ascii_erf_v21_header_is_recognized(tmp_path: Path) -> None:
    path = tmp_path / "sample.rim"
    path.write_bytes(b"ERF V2.1" + bytes(24))

    header = inspect_header(path, tmp_path)

    assert header.recognized
    assert header.signature == "ERF V2.1"
    assert header.version == "V2.1"


def test_inventory_does_not_read_unknown_extensions(tmp_path: Path) -> None:
    (tmp_path / "known.rim").write_bytes("ERF V2.0".encode("utf-16le") + bytes(16))
    (tmp_path / "ignored.bin").write_bytes(b"ERF V2.0" + bytes(16))

    rows = inventory(tmp_path)

    assert [row.path for row in rows] == ["known.rim"]


def test_v20_entry_table_is_parsed(tmp_path: Path) -> None:
    path = tmp_path / "sample.erf"
    header = "ERF V2.0".encode("utf-16le")
    entry = "first.gda".encode("utf-16le") + bytes(64 - len("first.gda".encode("utf-16le")))
    entry += (104).to_bytes(4, "little") + (12).to_bytes(4, "little")
    path.write_bytes(header + (1).to_bytes(4, "little") + bytes(12) + entry + bytes(12))

    table = inspect_table(path, tmp_path)

    assert table.supported
    assert table.entry_size == 72
    assert table.entries[0].name == "first.gda"
    assert table.entries[0].offset == 104
    assert table.entries[0].stored_bytes == 12


def test_v21_entry_table_is_parsed(tmp_path: Path) -> None:
    path = tmp_path / "sample.rim"
    entry = b"first.plo" + bytes(32 - len(b"first.plo"))
    entry += (76).to_bytes(4, "little") + (10).to_bytes(4, "little") + (20).to_bytes(4, "little")
    path.write_bytes(b"ERF V2.1" + bytes(8) + (1).to_bytes(4, "little") + bytes(12) + entry + bytes(20))

    table = inspect_table(path, tmp_path)

    assert table.supported
    assert table.entry_size == 44
    assert table.entries[0].name == "first.plo"
    assert table.entries[0].unpacked_bytes == 20


def test_v20_table_validation_accepts_bounded_entries(tmp_path: Path) -> None:
    path = tmp_path / "sample.erf"
    header = "ERF V2.0".encode("utf-16le")
    entry = "first.gda".encode("utf-16le") + bytes(64 - len("first.gda".encode("utf-16le")))
    entry += (104).to_bytes(4, "little") + (12).to_bytes(4, "little")
    path.write_bytes(header + (1).to_bytes(4, "little") + bytes(12) + entry + bytes(12))

    validation = validate_table(path, tmp_path)

    assert validation.supported
    assert validation.valid_entries == 1
    assert validation.issues == ()


def test_v22_table_metadata_and_entries_are_parsed(tmp_path: Path) -> None:
    path = tmp_path / "sample.erf"
    name = "reward.ncs".encode("utf-16le")
    entry = name + bytes(64 - len(name))
    entry += (132).to_bytes(4, "little") + (8).to_bytes(4, "little") + (8).to_bytes(4, "little")
    digest = bytes.fromhex("00112233445566778899aabbccddeeff")
    path.write_bytes(
        "ERF V2.2".encode("utf-16le")
        + (1).to_bytes(4, "little")
        + (110).to_bytes(4, "little")
        + (196).to_bytes(4, "little")
        + (0xFFFFFFFF).to_bytes(4, "little")
        + (0x21).to_bytes(4, "little")
        + (196).to_bytes(4, "little")
        + digest
        + entry
        + bytes(8)
    )

    table = inspect_table(path, tmp_path)

    assert table.supported
    assert table.entry_size == 76
    assert table.flags == 0x21
    assert table.module_id == 196
    assert table.password_digest == digest.hex()
    assert table.entries[0].name == "reward.ncs"
    assert table.entries[0].offset == 132
