"""NWScript bytecode: the parts of the layout that are established.

The walk is deliberately strict — it only returns a script when it consumes exactly
the declared length. These tests pin the header rules, the type-byte convention, the
five-byte ``action`` and the refusal behaviour, and then assert that the whole
retail script set walks.
"""

from __future__ import annotations

import struct
from pathlib import Path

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


def test_action_is_five_bytes_and_has_no_inline_arguments():
    # Bytes from the retail `zz_upgrade.ncs`: action, type 0, routine 0x027c,
    # argument count 0, then the trailing retn.
    body = bytes([0x05, 0x00, 0x02, 0x7C, 0x00]) + bytes([0x20, 0x00])
    script = read_ncs_bytes(_script(body), "action.ncs")
    action = script.instructions[0]
    assert action.action_id == 0x027C
    assert action.arguments == 0
    assert action.size == 5
    assert [instruction.name for instruction in script.instructions] == ["action", "retn"]


def test_opcode_2e_is_two_bytes_like_every_typed_instruction():
    # 0x2E has no entry in xoreos' table; measured as opcode + type with no operand.
    body = bytes([0x2E, 0x00, 0x20, 0x00])
    script = read_ncs_bytes(_script(body), "op2e.ncs")
    assert [instruction.size for instruction in script.instructions] == [2, 2]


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


INSTALL = Path("/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition")
SCRIPTS = INSTALL / "packages/core/data/designerscripts.rim"


@pytest.mark.skipif(not SCRIPTS.exists(), reason="install not available")
def test_every_retail_script_walks_to_its_declared_length():
    from dao_port.resource_container import list_entries, read_entry_payload

    names = [entry.name for entry in list_entries(SCRIPTS)
             if entry.name.lower().endswith(".ncs")]
    assert len(names) > 200
    failed = []
    for name in names:
        try:
            read_ncs_bytes(read_entry_payload(str(SCRIPTS), name), name)
        except NcsError as error:
            failed.append((name, str(error)))
    assert failed == []


@pytest.mark.skipif(not SCRIPTS.exists(), reason="install not available")
def test_the_temple_intro_script_reads_its_trigger_variables():
    from dao_port.resource_container import read_entry_payload

    script = read_ncs_bytes(read_entry_payload(str(SCRIPTS), "gen00tr_talk.ncs"),
                            "gen00tr_talk.ncs")
    assert len(script.instructions) > 1000
    assert "TRIG_TALK_SPEAKER" in script.strings
    assert "TRIG_TALK_DIALOG_OVERRIDE" in script.strings
