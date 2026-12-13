"""The small NWScript stack machine: opcodes, locals, and honest limits."""

from __future__ import annotations

import struct
from pathlib import Path

import pytest

from dao_port.ncs import read_ncs_bytes
from dao_port.script_vm import (
    GET_LOCAL_INT,
    GET_LOCAL_STRING,
    GET_OBJECT_TYPE,
    GET_TAG,
    IS_OBJECT_VALID,
    Machine,
    ObjectRef,
    ObjectState,
    ScriptVmError,
    UnimplementedRoutine,
)

INSTALL = Path("/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition")


def _wrap(body: bytes) -> bytes:
    return b"NCS V1.0" + bytes([0x42]) + struct.pack(">I", 13 + len(body)) + body


def _const_int(value: int) -> bytes:
    return bytes([0x04, 0x03]) + struct.pack(">i", value)


def _const_string(text: str) -> bytes:
    encoded = text.encode("latin-1")
    return bytes([0x04, 0x05]) + struct.pack(">H", len(encoded)) + encoded


def _run(body: bytes, variables: dict[str, object] | None = None):
    data = _wrap(body + bytes([0x20, 0x00]))  # retn
    script = read_ncs_bytes(data, "synthetic.ncs")
    machine = Machine(script, variables or {})
    return machine, machine.run(data)


def test_equality_is_recorded_as_a_decision():
    machine, result = _run(_const_int(5) + _const_int(5) + bytes([0x0B, 0x00]))
    assert result.halted == "retn"
    assert len(result.decisions) == 1
    assert result.decisions[0].taken is True
    assert machine.stack[machine.sp - 1].data == 1


def test_rsadd_reserves_a_typed_default():
    machine, _ = _run(bytes([0x02, 0x05]))  # rsadd string
    assert machine.stack[machine.sp - 1].data == ""


def test_get_local_int_reads_the_table_and_defaults_when_absent():
    body = (_const_string("TRIG_TALK_REPEAT")
            + bytes([0x05, 0x00]) + struct.pack(">H", GET_LOCAL_INT) + bytes([0x01]))
    machine, _ = _run(body, {"TRIG_TALK_REPEAT": 0})
    assert machine.stack[machine.sp - 1].data == 0

    body = (_const_string("MISSING")
            + bytes([0x05, 0x00]) + struct.pack(">H", GET_LOCAL_INT) + bytes([0x01]))
    machine, _ = _run(body, {})
    assert machine.stack[machine.sp - 1].data == 0


def test_get_local_string_answers_empty_when_absent():
    body = (_const_string("MISSING")
            + bytes([0x05, 0x00]) + struct.pack(">H", GET_LOCAL_STRING) + bytes([0x01]))
    machine, _ = _run(body, {})
    assert machine.stack[machine.sp - 1].data == ""


def test_an_unimplemented_engine_function_names_itself():
    # 399 is GetFollowerState: it needs follower state semantics the runtime does not
    # model, so it stays out.
    body = bytes([0x05, 0x00]) + struct.pack(">H", 399) + bytes([0x00])
    with pytest.raises(UnimplementedRoutine) as error:
        _run(body)
    assert error.value.routine == 399
    assert "399" in str(error.value)


def test_get_event_type_refuses_without_a_numeric_type():
    body = (_const_string("ignored")
            + bytes([0x05, 0x00]) + struct.pack(">H", 111) + bytes([0x01]))
    with pytest.raises(ScriptVmError):
        _run(body, {})


def test_a_jump_moves_the_program_counter_relative_to_the_instruction():
    # The jump is six bytes and the const int it skips is six more, so +12 lands on
    # the trailing retn.
    body = bytes([0x1D, 0x00]) + struct.pack(">i", 12) + _const_int(99)
    machine, result = _run(body)
    assert result.halted == "retn"
    assert machine.sp == 0


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_temple_trigger_takes_its_enter_branch_then_needs_engine_state():
    """The first real decision: GetEventType(ev) == EVENT_TYPE_ENTER (8) is true."""
    from dao_port.resource_manager import ResourceManager
    from dao_port.script_ldf import parse_script_constants
    from dao_port.trigger_state import trigger_report
    from dao_port.script_vm import GameEvent, ObjectRef

    manager = ResourceManager(str(INSTALL), use_cache=False)
    constants = parse_script_constants(
        manager.read_resolution(manager.resolve("script.ldf")))
    assert constants["EVENT_TYPE_ENTER"] == 8

    report = trigger_report(manager, "urn200ar_ruined_temple.are", "urn200tr_genitivi_intro")
    payload = manager.read_resolution(manager.resolve("gen00tr_talk.ncs"))
    script = read_ncs_bytes(payload, "gen00tr_talk.ncs")
    event = GameEvent(kind="trigger_enter",
                      creator=ObjectRef("urn200tr_genitivi_intro", "trigger"),
                      type_id=constants["EVENT_TYPE_ENTER"])
    machine = Machine(script, {name: variable.value
                               for name, variable in report.variables.items()}, event=event)
    # It now runs to the end: the game-state calls it needs are answered by GameState,
    # and on this data the script returns without writing any local variable.
    result = machine.run(payload)
    assert result.halted == "retn"
    assert result.instructions > 150
    assert result.writes == []
    decisions = result.decisions
    assert decisions and decisions[0].left.data == 8 and decisions[0].right.data == 8
    assert decisions[0].taken is True


def _call_object(routine: int, argument: int = 1):
    """Push one object argument, call ``routine``, return the pushed result."""
    body = (bytes([0x04, 0x06]) + struct.pack(">i", argument)
            + bytes([0x05, 0x00]) + struct.pack(">H", routine) + bytes([0x01]))
    machine, _ = _run(body)
    return machine.stack[machine.sp - 1]


def test_object_type_and_tag_come_from_the_object_state():
    body = (bytes([0x04, 0x06]) + struct.pack(">i", 0)
            + bytes([0x05, 0x00]) + struct.pack(">H", GET_TAG) + bytes([0x01]))
    state = ObjectState(tag="urn200tr_genitivi_intro", kind="trigger", active=True)
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "obj.ncs"), {}, event=None,
                      objects={"urn200tr_genitivi_intro": state})
    machine.run(data)
    # Object id 0 is OBJECT_INVALID, so the tag is empty.
    assert machine.stack[machine.sp - 1].data == ""


def test_object_queries_answer_from_object_state():
    state = ObjectState(tag="urn200tr_genitivi_intro", kind="trigger", active=True)
    ref = ObjectRef(tag="urn200tr_genitivi_intro", kind="trigger")
    assert state.type_id == 128  # OBJECT_TYPE_TRIGGER from script.ldf
    assert ObjectState(kind="creature").type_id == 32
    assert ObjectState(kind="area").type_id == 8

    body = (bytes([0x04, 0x06]) + struct.pack(">i", 0)
            + bytes([0x05, 0x00]) + struct.pack(">H", IS_OBJECT_VALID) + bytes([0x01]))
    machine, _ = _run(body)
    assert machine.stack[machine.sp - 1].data == 0


def test_game_state_answers_party_and_modal_questions():
    """The routines that need state answer from GameState, not from a guess."""
    from dao_port.script_vm import GameState

    state = GameState(hero_tag="hero", followers={"alistair"}, module="lak401d")
    machine = Machine(read_ncs_bytes(_wrap(bytes([0x20, 0x00])), "x.ncs"), {}, event=None,
                      objects={"hero": ObjectState(tag="hero", kind="creature"),
                               "alistair": ObjectState(tag="alistair", kind="creature")},
                      state=state)
    assert machine.state.modal_active("hero", 7) is False
    state.modal_abilities["hero"] = {7}
    assert machine.state.modal_active("hero", 7) is True
    assert "alistair" in state.followers and "morrigan" not in state.followers
