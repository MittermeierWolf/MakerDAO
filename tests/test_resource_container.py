from pathlib import Path
import zlib

import pytest

from dao_port.resource_container import (
    ResourcePayloadError,
    find_entry,
    list_entries,
    read_entry,
    read_entry_payload,
)
from dao_port.resource_inventory import inspect_table


def _rim(path: Path, entries: dict[str, bytes]) -> None:
    names = list(entries)
    table_size = 0x20 + 72 * len(names)
    header = "ERF V2.0".encode("utf-16le")
    header += len(names).to_bytes(4, "little") + (0x20).to_bytes(4, "little") + bytes(8)
    table = b""
    payload = b""
    for name in names:
        data = entries[name]
        encoded = name.encode("utf-16le").ljust(64, b"\x00")
        table += encoded
        table += (table_size + len(payload)).to_bytes(4, "little")
        table += len(data).to_bytes(4, "little")
        payload += data
    path.write_bytes(header + table + payload)


def test_reads_one_entry_without_writing(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"first.rml": b"hello", "second.msh": b"world"})

    assert read_entry(container, "FIRST.RML") == b"hello"
    assert read_entry(container, "second.msh") == b"world"


def test_read_entry_payload_inflates_recognized_zlib(tmp_path: Path) -> None:
    container = tmp_path / "compressed.erf"
    payload = b"GFF payload" * 20
    stored = zlib.compress(payload)
    entry = b"sample.utc".ljust(32, b"\x00")
    entry += (76).to_bytes(4, "little")
    entry += len(stored).to_bytes(4, "little")
    entry += len(payload).to_bytes(4, "little")
    container.write_bytes(b"ERF V2.1" + bytes(8) + (1).to_bytes(4, "little") + bytes(12) + entry + stored)

    assert read_entry(container, "sample.utc") == stored
    assert read_entry_payload(container, "sample.utc") == payload


def test_read_entry_payload_leaves_unrecognized_payload_opaque(tmp_path: Path) -> None:
    container = tmp_path / "opaque.erf"
    stored = b"protected bytes"
    entry = b"sample.utc".ljust(32, b"\x00")
    entry += (76).to_bytes(4, "little")
    entry += len(stored).to_bytes(4, "little")
    entry += (len(stored) + 1).to_bytes(4, "little")
    container.write_bytes(b"ERF V2.1" + bytes(8) + (1).to_bytes(4, "little") + bytes(12) + entry + stored)

    assert read_entry_payload(container, "sample.utc") == stored


def test_find_entry_is_case_insensitive(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"Mixed.RML": b"x"})

    table = inspect_table(container)
    entry = find_entry(table, "mixed.rml")

    assert entry is not None
    assert entry.name == "Mixed.RML"


def test_missing_entry_is_rejected(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"first.rml": b"hello"})

    with pytest.raises(ResourcePayloadError, match="not found"):
        read_entry(container, "missing.rml")


def test_size_limit_is_enforced(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"big.rml": b"0123456789"})

    with pytest.raises(ResourcePayloadError, match="above the limit"):
        read_entry(container, "big.rml", max_bytes=4)


def test_lists_entries_by_suffix(tmp_path: Path) -> None:
    container = tmp_path / "sample.rim"
    _rim(container, {"a.rml": b"a", "b.msh": b"b", "c.RML": b"c"})

    names = [entry.name for entry in list_entries(container, ".rml")]

    assert names == ["a.rml", "c.RML"]
