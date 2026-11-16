from pathlib import Path

from dao_port.resource_inventory import inspect_header, inventory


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
