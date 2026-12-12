"""Tests for the FEV1 event-file reader (verified part only)."""

from __future__ import annotations

import struct
from pathlib import Path

import pytest

from dao_port.fev import FevError, canonical_bytes, fev_digest, read_fev_bytes

INSTALL = Path(
    "/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
)


def make_string(text: str) -> bytes:
    raw = text.encode("ascii") + b"\x00"
    return struct.pack("<I", len(raw)) + raw


def build_category(name: str, children: list[bytes], *, volume: float = 1.0, pitch: float = 0.0) -> bytes:
    return (
        make_string(name)
        + struct.pack("<ff", volume, pitch)
        + b"\x00" * 8
        + struct.pack("<I", len(children))
        + b"".join(children)
    )


def build_fev(banks: list[tuple[str, int, int]], category: bytes) -> bytes:
    body = b"FEV1" + b"\x00" * 12 + make_string("test_bank")
    body += struct.pack("<I", len(banks))
    for name, max_streams, streaming_type in banks:
        body += struct.pack("<II", max_streams, streaming_type) + make_string(name)
    return body + category


def test_reads_header_banks_and_categories():
    leaf = build_category("voice", [], volume=0.5)
    root = build_category("master", [leaf])
    payload = build_fev([("test_bank", 128, 2)], root)

    fev = read_fev_bytes(payload)
    assert fev.bank_name == "test_bank"
    assert fev.wave_bank_names == ["test_bank"]
    assert fev.wave_banks[0].max_streams == 128
    assert fev.categories[0].name == "master"
    assert [category.name for category in fev.all_categories()] == ["master", "voice"]
    assert fev.categories[0].children[0].volume == pytest.approx(0.5)
    assert fev.unparsed_bytes == 0


def test_unparsed_tail_is_reported():
    root = build_category("master", [])
    payload = build_fev([], root) + b"\xAA" * 32
    fev = read_fev_bytes(payload)
    assert fev.unparsed_bytes == 32


def test_digest_is_stable():
    root = build_category("master", [build_category("sfx", [])])
    payload = build_fev([("bank_a", 4, 2)], root)
    assert fev_digest(read_fev_bytes(payload)) == fev_digest(read_fev_bytes(payload))
    assert len(canonical_bytes(read_fev_bytes(payload))) > 0


@pytest.mark.parametrize(
    ("payload", "message"),
    [
        (b"FEV2" + b"\x00" * 40, "not a FEV1 file"),
        (b"FEV1", "short FEV header"),
    ],
)
def test_rejects_bad_payloads(payload: bytes, message: str):
    with pytest.raises(FevError, match=message):
        read_fev_bytes(payload)


def test_rejects_truncated_bank_table():
    payload = bytearray(build_fev([("bank", 1, 2)], build_category("master", [])))
    with pytest.raises(FevError, match="truncated"):
        read_fev_bytes(bytes(payload[:-int(len(payload) * 0.6)]))


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not present")
def test_retail_event_file_decodes():
    from dao_port.loose_files import LooseFileIndex

    index = LooseFileIndex(INSTALL, extensions={"fev"})
    names = index.names("fev")
    assert len(names) > 2000
    fev = read_fev_bytes(index.read(names[0]))
    assert fev.bank_name
    assert fev.wave_banks
    assert fev.categories[0].name
    assert fev.unparsed_bytes > 0  # the event section is documented as undecoded
