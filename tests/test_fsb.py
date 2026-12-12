"""Tests for the FSB4 sample-bank reader."""

from __future__ import annotations

import struct
from pathlib import Path

import pytest

from dao_port.fsb import FsbError, bank_digest, canonical_bytes, read_fsb_bytes

INSTALL = Path(
    "/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
)


def build_bank(samples: list[dict], *, flags: int = 0x20, record_size: int = 80) -> bytes:
    """Build a minimal FSB4 payload for the given samples."""
    table = b""
    for sample in samples:
        name = sample.get("name", "").encode("ascii").ljust(30, b"\x00")[:30]
        body = struct.pack(
            "<IIIIIiHhHHffiHh",
            sample.get("length", 0),
            sample.get("size", 0),
            sample.get("loop_start", 0),
            sample.get("loop_end", 0),
            sample.get("sample_flags", 0),
            sample.get("frequency", 44100),
            sample.get("volume", 255),
            sample.get("pan", 0),
            sample.get("priority", 128),
            sample.get("channels", 1),
            sample.get("min_distance", 0.0),
            sample.get("max_distance", 100.0),
            sample.get("variance_frequency", 0),
            sample.get("variance_volume", 0),
            sample.get("variance_pan", 0),
        )
        assert len(body) == 48
        record = struct.pack("<H", record_size) + name + body
        if record_size > 80:
            record += b"\x00" * (record_size - 80)
        table += record
    data_size = sum(sample.get("size", 0) for sample in samples)
    header = (
        b"FSB4"
        + struct.pack("<III", len(samples), len(table), data_size)
        + struct.pack("<II", 0x00040000, flags)
        + b"\x00" * 24
    )
    assert len(header) == 48
    return header + table + b"\x00" * data_size


def test_reads_sample_table():
    payload = build_bank(
        [
            {"name": "a.wav", "length": 100, "size": 40, "frequency": 22050, "channels": 2},
            {"name": "b.wav", "length": 200, "size": 60, "sample_flags": 0x200},
        ]
    )
    bank = read_fsb_bytes(payload)
    assert bank.sample_count == 2
    assert [sample.name for sample in bank.samples] == ["a.wav", "b.wav"]
    assert bank.samples[0].frequency == 22050
    assert bank.samples[0].channels == 2
    assert bank.samples[1].codec == "mp3"
    assert bank.samples[0].codec.startswith("unknown_0x")


def test_data_offsets_follow_the_table():
    payload = build_bank(
        [
            {"name": "a", "size": 10},
            {"name": "b", "size": 20},
        ]
    )
    bank = read_fsb_bytes(payload)
    table_end = 48 + 2 * 80
    assert bank.samples[0].offset == table_end
    assert bank.samples[1].offset == table_end + 10


def test_variable_record_size_is_honoured():
    payload = build_bank([{"name": "a", "size": 4}, {"name": "b", "size": 8}], record_size=82)
    bank = read_fsb_bytes(payload)
    assert [sample.name for sample in bank.samples] == ["a", "b"]


def test_simple_info_repeats_the_first_sample():
    payload = build_bank(
        [{"name": "a", "size": 4}, {"name": "", "size": 8, "length": 64}],
        flags=0x20 | 0x2,
    )
    # The second record in simple mode is only length + size, so rebuild the table.
    header = payload[:48]
    first = struct.pack(
        "<H", 80
    ) + b"a".ljust(30, b"\x00") + struct.pack("<IIIIIiHhHHffiHh", 0, 4, 0, 0, 0, 44100, 255, 0, 128, 1, 0.0, 100.0, 0, 0, 0)
    second = struct.pack("<II", 64, 8)
    simple = header[:8] + struct.pack("<II", len(first) + len(second), 0) + header[16:]
    bank = read_fsb_bytes(simple + first + second + b"\x00" * 12)
    assert len(bank.samples) == 2
    assert bank.samples[1].name == ""
    assert bank.samples[1].length == 64
    assert bank.samples[1].size == 8


def test_digest_is_stable():
    payload = build_bank([{"name": "a", "size": 4}])
    first = bank_digest(read_fsb_bytes(payload))
    second = bank_digest(read_fsb_bytes(payload))
    assert first == second
    assert len(canonical_bytes(read_fsb_bytes(payload))) == 12 + 2 + 1 + 30


@pytest.mark.parametrize(
    ("payload", "message"),
    [
        (b"FSB3" + b"\x00" * 60, "not an FSB4 bank"),
        (b"FSB4", "short FSB header"),
    ],
)
def test_rejects_bad_payloads(payload: bytes, message: str):
    with pytest.raises(FsbError, match=message):
        read_fsb_bytes(payload)


def test_rejects_undersized_record():
    payload = bytearray(build_bank([{"name": "a", "size": 4}]))
    struct.pack_into("<H", payload, 48, 40)
    with pytest.raises(FsbError, match="declares a 40-byte record"):
        read_fsb_bytes(bytes(payload))


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not present")
def test_retail_bank_decodes():
    from dao_port.loose_files import LooseFileIndex

    index = LooseFileIndex(INSTALL, extensions={"fsb"})
    names = index.names("fsb")
    assert len(names) > 2000
    bank = read_fsb_bytes(index.read(names[0]))
    assert bank.sample_count == len(bank.samples) >= 1
    assert bank.samples[0].frequency > 0
    assert bank.samples[0].channels >= 1
