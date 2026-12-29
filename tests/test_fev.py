"""Tests for the FEV1 event-file reader (verified part only)."""

from __future__ import annotations

import os
import struct
from pathlib import Path

import pytest

from dao_port.fev import FevError, canonical_bytes, fev_digest, read_fev_bytes

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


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


def build_sound_table(records: list[tuple[str, str, int, int, int]]) -> bytes:
    """Build the trailing wave -> event table (16-byte preamble, then records)."""
    table = struct.pack("<IIII", 0, len(records), 0, 100)
    for wave, event, index, duration, volume in records:
        table += make_string(wave) + make_string(event)
        table += struct.pack("<IIII", index, duration, 0, volume)
    return table


def build_event_section(events: list[tuple[str, list[tuple[str, str, int, int, int]]]]) -> bytes:
    """Build the decoded event -> wave section (event path, then wave records)."""
    tail = b""
    for path, waves in events:
        tail += make_string(path)
        tail += struct.pack("<II", 0, len(waves))
        for wave, bank, index, duration, volume in waves:
            tail += struct.pack("<II", 0, volume)
            tail += make_string(wave) + make_string(bank)
            tail += struct.pack("<II", index, duration)
    return tail


def test_extracts_event_table_validated_by_bank_samples():
    from dao_port.fev import event_table_bytes, extract_event_table

    tail = build_event_section(
        [
            (
                "/bark",
                [
                    ("bank/a.wav", "bank", 0, 1200, 100),
                    ("bank/b.wav", "bank", 1, 2400, 80),
                ],
            ),
            (
                "/other",
                [("bank/a.wav", "bank", 0, 1200, 100)],
            ),
        ]
    )
    payload = build_fev([("bank", 4, 2)], build_category("master", [])) + tail
    events = extract_event_table(payload, {"bank": ["a.wav", "b.wav"]})
    assert [event.path for event in events] == ["/bark", "/other"]
    assert [wave.bank for wave in events[0].waves] == ["bank", "bank"]
    assert [wave.sample_index for wave in events[0].waves] == [0, 1]
    assert events[0].waves[1].duration_ms == 2400
    assert events[0].waves[1].volume == 80
    assert len(event_table_bytes(events)) > 0


def test_event_table_rejects_wrong_sample_index():
    from dao_port.fev import extract_event_table

    tail = build_event_section(
        [("/bark", [("bank/b.wav", "bank", 0, 1200, 100)])]
    )
    payload = build_fev([("bank", 4, 2)], build_category("master", [])) + tail
    assert extract_event_table(payload, {"bank": ["a.wav", "b.wav"]}) == ()


def test_extracts_wave_event_table_when_it_matches_the_bank():
    from dao_port.fev import extract_sound_table

    root = build_category("master", [])
    table = build_sound_table(
        [
            ("a.wav", "vo_line", 0, 1200, 100),
            ("b.wav", "vo_line", 1, 2400, 100),
        ]
    )
    payload = build_fev([("bank_one", 4, 2)], root) + table
    entries, bank = extract_sound_table(payload, {"bank_one": ["b.wav", "a.wav"]})
    # The bank order is b, a; the table claims a=0 which is b.wav, so it must reject.
    assert entries == ()
    assert bank is None

    entries, bank = extract_sound_table(payload, {"bank_one": ["a.wav", "b.wav"]})
    assert bank == "bank_one"
    assert [entry.event for entry in entries] == ["vo_line", "vo_line"]
    assert [entry.sample_index for entry in entries] == [0, 1]
    assert entries[0].duration_ms == 1200


def test_table_without_matching_bank_is_rejected():
    from dao_port.fev import extract_sound_table

    payload = build_fev([("bank_one", 4, 2)], build_category("master", [])) + build_sound_table(
        [("a.wav", "vo_line", 0, 1200, 100)]
    )
    entries, bank = extract_sound_table(payload, {"bank_one": ["c.wav"]})
    assert (entries, bank) == ((), None)


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not present")
def test_retail_voice_file_maps_waves_to_events():
    from dao_port.fev import extract_sound_table
    from dao_port.fsb import read_fsb_bytes
    from dao_port.loose_files import LooseFileIndex

    index = LooseFileIndex(INSTALL, extensions={"fev", "fsb"})
    name = "Addins/dao_prc_cp_1/module/audio/vo/en-us/vo/kcc000_dog.fev"
    payload = index.read(name)
    bank = read_fsb_bytes(index.read("Addins/dao_prc_cp_1/module/audio/vo/en-us/vo/kcc000_dog.fsb"))
    entries, bank_name = extract_sound_table(payload, {bank_name_of(name): [s.name for s in bank.samples]})
    assert bank_name == bank_name_of(name)
    assert len(entries) == 10
    for entry in entries:
        assert bank.samples[entry.sample_index].name == entry.wave
        assert entry.event == "kcc000_dog"


def bank_name_of(fev_path: str) -> str:
    return fev_path.rsplit("/", 1)[-1][:-4]