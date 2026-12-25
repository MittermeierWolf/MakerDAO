"""PLTS plot table model, persisted flag words, and VM plot routines."""

from __future__ import annotations

import struct

from dao_port.ncs import read_ncs_bytes
from dao_port.plot_table import PlotDefinition, PlotFlag, PlotState, PlotTable
from dao_port.script_vm import (
    GET_PARTY_PLOT_FLAG,
    GET_PLOT_ENTRY_NAME,
    GET_PLOT_FLAG_NAME,
    GET_PLOT_GUID,
    GET_PLOT_RESREF,
    GET_PLOT_REWARD_ID,
    SET_PARTY_PLOT_FLAG,
    GameState,
    Machine,
)


def _table() -> PlotTable:
    table = PlotTable()
    plot = PlotDefinition(
        guid="TESTGUID0001",
        resref="test_plot",
        name_strref=4242,
        name_text="",
        script="",
        priority=1,
        entry_type=9,
        allow_pausing=False,
        flags_words=(0, 0, 0, 0),
        flags=(PlotFlag(0, "FIRST_FLAG", 17, 0, "", False, False, "", ""),
               PlotFlag(129, "HIGH_FLAG", 0, 0, "", False, False, "", "")),
    )
    table.entries[plot.guid.lower()] = plot
    table.by_resref[plot.resref.lower()] = plot.guid.lower()
    table.parsed_resources = 1
    return table


def _wrap(body: bytes) -> bytes:
    return b"NCS V1.0" + bytes([0x42]) + struct.pack(">I", 13 + len(body)) + body


def _const_int(value: int) -> bytes:
    return bytes([0x04, 0x03]) + struct.pack(">i", value)


def _const_string(text: str) -> bytes:
    encoded = text.encode("latin-1")
    return bytes([0x04, 0x05]) + struct.pack(">H", len(encoded)) + encoded


def _const_object_zero() -> bytes:
    return bytes([0x04, 0x06]) + struct.pack(">i", 0)


def _action(routine: int, argc: int) -> bytes:
    return bytes([0x05, 0x00]) + struct.pack(">H", routine) + bytes([argc])


def _run(body: bytes, state: GameState):
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "plot.ncs"), {}, state=state)
    return machine, machine.run(data)


def test_plot_state_uses_four_flag_words_and_declared_flags_only():
    table = _table()
    state = PlotState(table)
    assert state.get_flag("testguid0001", 0) is False
    assert state.set_flag("testguid0001", 0, True) is True
    assert state.get_flag("TESTGUID0001", 0) is True
    assert state.words["testguid0001"] == [1, 0, 0, 0]
    # Undeclared flags are refused, mirroring PlotManager::SetPlotFlag.
    assert state.set_flag("testguid0001", 5, True) is False
    assert state.get_flag("testguid0001", 5) is False
    # Unknown GUIDs read false and cannot be written.
    assert state.get_flag("missing", 0) is False
    assert state.set_flag("missing", 0, True) is False


def test_flag_above_127_is_host_computed_not_stored():
    table = _table()
    state = PlotState(table)
    assert state.get_flag("testguid0001", 129) is False
    assert state.set_flag("testguid0001", 129, True) is False
    state.set_computed("testguid0001", 129, True)
    assert state.get_flag("testguid0001", 129) is True
    assert state.words["testguid0001"] == [0, 0, 0, 0]


def test_vm_party_plot_flag_reads_and_writes_state():
    state = GameState(plots=PlotState(_table()))
    body = (_const_int(0) + _const_string("TESTGUID0001") + _const_object_zero()
            + _action(GET_PARTY_PLOT_FLAG, 3))
    machine, result = _run(body, state)
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == 0

    body = (_const_int(1) + _const_int(0) + _const_string("TESTGUID0001")
            + _const_object_zero() + _action(SET_PARTY_PLOT_FLAG, 4))
    machine, result = _run(body, state)
    assert result.halted == "retn"
    assert machine.sp == 0  # declared void, leaves no result
    assert state.plot_flag("TESTGUID0001", 0) is True

    body = (_const_int(0) + _const_string("TESTGUID0001") + _const_object_zero()
            + _action(GET_PARTY_PLOT_FLAG, 3))
    machine, result = _run(body, state)
    assert machine.stack[machine.sp - 1].data == 1


def test_vm_plot_metadata_queries():
    state = GameState(plots=PlotState(_table()))

    def call(body: bytes):
        machine, result = _run(body, state)
        assert result.halted == "retn"
        return machine.stack[machine.sp - 1].data

    assert call(_const_string("TESTGUID0001") + _action(GET_PLOT_ENTRY_NAME, 1)) == 4242
    assert call(_const_string("TESTGUID0001") + _action(GET_PLOT_RESREF, 1)) == "test_plot"
    assert call(_const_string("test_plot") + _action(GET_PLOT_GUID, 1)) == "TESTGUID0001"
    assert call(_const_int(0) + _const_string("TESTGUID0001")
                + _action(GET_PLOT_FLAG_NAME, 2)) == "FIRST_FLAG"
    assert call(_const_int(0) + _const_string("TESTGUID0001")
                + _action(GET_PLOT_REWARD_ID, 2)) == 17
    assert call(_const_string("missing") + _action(GET_PLOT_ENTRY_NAME, 1)) == 0
