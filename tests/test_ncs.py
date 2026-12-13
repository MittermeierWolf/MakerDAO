"""NWScript bytecode: the parts of the layout that are established.

The walk is deliberately strict — it only returns a script when it consumes exactly
the declared length. ``gen00tr_talk.ncs`` currently stops being walkable at offset
165, so no retail script is asserted to parse here; these tests pin the header
rules, the type-byte convention and the refusal behaviour.
"""

from __future__ import annotations

import struct

import pytest

from dao_port.ncs import NcsError, read_ncs_bytes, script_digest


def _script(body: bytes) -> bytes:
    length = 13 + len(body)
    return b"NCS V1.0" + bytes([0x42]) + struct.pack(">I", length) + body


def test_declared_length_includes_the_header():
    # A single `retn` (opcode 0x20, type byte 0x00) is the smallest walkable body.
    data = _script(bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "tiny.ncs")
    assert script.length == 15
    assert len(script.instructions) == 1
    assert script.instructions[0].name == "retn"


def test_const_float_is_type_four_and_four_bytes():
    # const float 0.45, then retn.
    body = bytes([0x04, 0x04]) + struct.pack(">f", 0.45) + bytes([0x20, 0x00])
    script = read_ncs_bytes(_script(body), "const.ncs")
    assert [instruction.name for instruction in script.instructions] == ["const", "retn"]
    assert script.instructions[0].size == 6


def test_const_string_records_its_text():
    text = b"hello"
    body = bytes([0x04, 0x05]) + struct.pack(">H", len(text)) + text + bytes([0x20, 0x00])
    script = read_ncs_bytes(_script(body), "string.ncs")
    assert script.strings == ["hello"]


def test_action_carries_routine_and_argument_count():
    body = bytes([0x05, 0x00]) + struct.pack(">H", 111) + bytes([0x01, 0x01, 0x01])
    body += bytes([0x20, 0x00])
    script = read_ncs_bytes(_script(body), "action.ncs")
    action = script.instructions[0]
    assert action.action_id == 111
    assert action.arguments == 1
    assert action.size == 7


def test_bad_signature_and_short_headers_are_rejected():
    with pytest.raises(NcsError):
        read_ncs_bytes(b"NCS V1.1" + bytes([0x42, 0, 0, 0, 9]), "bad.ncs")
    with pytest.raises(NcsError):
        read_ncs_bytes(b"NCS V1.0", "short.ncs")
    with pytest.raises(NcsError):
        read_ncs_bytes(b"NCS V1.0" + bytes([0x41, 0, 0, 0, 9]), "bad42.ncs")


def test_length_beyond_the_payload_is_rejected():
    with pytest.raises(NcsError):
        read_ncs_bytes(b"NCS V1.0" + bytes([0x42]) + struct.pack(">I", 4096) + bytes([0x20, 0x00]),
                       "long.ncs")


def test_unknown_opcode_is_rejected_rather_than_skipped():
    with pytest.raises(NcsError):
        read_ncs_bytes(_script(bytes([0xEE, 0x00])), "opcode.ncs")


def test_digest_is_stable_and_order_sensitive():
    first = read_ncs_bytes(_script(bytes([0x20, 0x00])), "a.ncs")
    second = read_ncs_bytes(_script(bytes([0x20, 0x00, 0x20, 0x00])), "b.ncs")
    assert script_digest(first) == script_digest(read_ncs_bytes(_script(bytes([0x20, 0x00])), "c.ncs"))
    assert script_digest(first) != script_digest(second)
