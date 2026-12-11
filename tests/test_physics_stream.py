"""NxuStream object table: header words, record walking and type counts."""

from __future__ import annotations

import struct

import pytest

from dao_port.physics_stream import (
    HEADER_MARKER,
    RECORD_MARKER,
    STREAM_MAGIC,
    TYPE_ACTOR,
    TYPE_BOX_OR_CAPSULE,
    TYPE_PHYSICS,
    TYPE_TRIANGLE_MESH,
    PhysicsStreamError,
    is_nxu_stream,
    parse_objects,
    stream_header,
    summarise,
)


def _record(type_id: int, size: int, name: str) -> bytes:
    payload = name.encode("latin-1") + b"\x00"
    return (
        RECORD_MARKER
        + struct.pack("<II", type_id, size)
        + struct.pack("<I", HEADER_MARKER)
        + struct.pack("<I", len(payload))
        + payload
    )


def _blob(records: bytes) -> bytes:
    head = struct.pack("<II", 0, 0) + STREAM_MAGIC + b"\x00" + struct.pack("<III", 0x00011000, 0, 0)
    body = head + records
    return struct.pack("<I", len(body)) + body[4:]


def test_header_words_are_read_in_order() -> None:
    blob = _blob(b"")

    header = stream_header(blob)

    assert header["total_size"] == len(blob)
    assert header["version"] == 0x00011000


def test_rejects_a_blob_without_the_magic() -> None:
    assert is_nxu_stream(b"not a stream at all") is False
    with pytest.raises(PhysicsStreamError):
        parse_objects(b"not a stream at all")


def test_records_are_walked_in_order() -> None:
    blob = _blob(
        _record(TYPE_PHYSICS, 194, "Physics")
        + _record(TYPE_TRIANGLE_MESH, 667, "TriangleMesh_0")
        + _record(TYPE_BOX_OR_CAPSULE, 1330, "Box7")
    )

    objects = parse_objects(blob)

    assert [entry.name for entry in objects] == ["Physics", "TriangleMesh_0", "Box7"]
    assert [entry.type_id for entry in objects] == [TYPE_PHYSICS, TYPE_TRIANGLE_MESH, TYPE_BOX_OR_CAPSULE]
    assert [entry.type_name for entry in objects] == ["physics", "triangle-mesh", "box/capsule"]


def test_record_offsets_point_at_the_marker() -> None:
    blob = _blob(_record(TYPE_TRIANGLE_MESH, 667, "TriangleMesh_0"))

    (entry,) = parse_objects(blob)

    assert blob[entry.offset : entry.offset + 4] == RECORD_MARKER
    assert entry.size == 667


def test_a_record_without_the_header_marker_is_skipped() -> None:
    broken = RECORD_MARKER + struct.pack("<II", 9, 667) + struct.pack("<I", 0xDEADBEEF)
    blob = _blob(broken + _record(TYPE_ACTOR, 2730, "Actor_1"))

    objects = parse_objects(blob)

    assert [entry.name for entry in objects] == ["Actor_1"]


def test_names_longer_than_the_limit_are_rejected() -> None:
    blob = _blob(_record(TYPE_ACTOR, 10, "A" * 80))

    assert parse_objects(blob) == []


def test_binary_noise_that_spells_the_marker_is_ignored() -> None:
    noise = RECORD_MARKER + struct.pack("<II", 7, 700) + struct.pack("<I", HEADER_MARKER)
    noise += struct.pack("<I", 8) + b"\xd3\xbf,?\xf2}!?\x00"
    blob = _blob(noise + _record(TYPE_ACTOR, 2730, "Actor_1"))

    objects = parse_objects(blob)

    assert [entry.name for entry in objects] == ["Actor_1"]


def test_summarise_counts_by_type_name() -> None:
    blob = _blob(
        _record(TYPE_ACTOR, 2730, "Actor_0")
        + _record(TYPE_ACTOR, 2730, "Actor_1")
        + _record(TYPE_TRIANGLE_MESH, 667, "TriangleMesh_0")
    )

    counts = summarise(parse_objects(blob))

    assert counts == {"actor": 2, "triangle-mesh": 1}
