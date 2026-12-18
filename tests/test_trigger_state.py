"""What a trigger would read when the player crosses it."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from dao_port.ncs import NcsInstruction, NcsScript
from dao_port.trigger_state import (
    GET_LOCAL_INT,
    GET_LOCAL_STRING,
    ScriptVariable,
    local_accesses,
    read_var_table,
    trigger_report,
)

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


class _Field:
    def __init__(self, value: object) -> None:
        self.value = value


class _Entry:
    def __init__(self, fields: dict[str, object]) -> None:
        self.fields = {name: _Field(value) for name, value in fields.items()}


def test_var_table_reads_ints_floats_and_strings():
    entries = [
        _Entry({"Name": "TRIG_TALK_SPEAKER", "Type": 3, "Value": "urn110cr_genitivi"}),
        _Entry({"Name": "TRIG_TALK_REPEAT", "Type": 1, "Value": "0"}),
        _Entry({"Name": "CUT (was talk_trig_disabled)", "Type": 1, "Value": "-1"}),
        _Entry({"Name": "SCALE", "Type": 2, "Value": "1.5"}),
    ]
    variables = read_var_table(entries)
    assert variables["TRIG_TALK_SPEAKER"].value == "urn110cr_genitivi"
    assert variables["TRIG_TALK_SPEAKER"].kind == 3
    assert variables["TRIG_TALK_REPEAT"].value == 0
    # The toolset annotation is part of the stored name and is preserved.
    assert variables["CUT (was talk_trig_disabled)"].value == -1
    assert variables["SCALE"].value == pytest.approx(1.5)


def test_a_call_takes_the_name_of_the_nearest_pushed_string():
    script = NcsScript(path="synthetic", length=0)
    script.instructions = [
        NcsInstruction(offset=0, opcode=0x04, size=6, text=None),
        NcsInstruction(offset=6, opcode=0x04, size=12, text="TRIG_TALK_SPEAKER"),
        NcsInstruction(offset=18, opcode=0x05, size=5, action_id=GET_LOCAL_STRING),
        # A jump clears the pending constants, so the next call has no name.
        NcsInstruction(offset=23, opcode=0x1D, size=6),
        NcsInstruction(offset=29, opcode=0x05, size=5, action_id=GET_LOCAL_INT),
    ]
    accesses = local_accesses(script)
    assert [access.name for access in accesses] == ["TRIG_TALK_SPEAKER", None]
    assert [access.routine for access in accesses] == [GET_LOCAL_STRING, GET_LOCAL_INT]


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_temple_trigger_names_its_speaker_and_its_plot_gate():
    from dao_port.resource_manager import ResourceManager

    report = trigger_report(ResourceManager(str(INSTALL), use_cache=False),
                            "urn200ar_ruined_temple.are", "urn200tr_genitivi_intro")
    assert report.template == "urn200tr_genitivi_intro"
    assert report.event_script == "gen00tr_talk"
    # The trigger talks to one creature, gated by plot flag 12 of a plot GUID.
    assert report.variables["TRIG_TALK_SPEAKER"].value == "urn110cr_genitivi"
    assert report.variables["TRIG_TALK_REPEAT"].value == 0
    assert report.variables["TRIG_TALK_ACTIVE_FOR_FLAG"].value == 12
    assert report.variables["TRIG_TALK_ACTIVE_FOR_PLOT"].value == "8CE4023E92AE438DABFA2CDAB9A8290E"
    assert report.variables["TRIG_TALK_NO_TALK_IF_STEALTH"].value == 0
    # Reads are recovered in script order, all but the tail declared on the object.
    assert len(report.reads) == 18
    assert report.reads[0].name == "TRIG_TALK_SPEAKER"
    assert report.reads[0].answered == "urn110cr_genitivi"
    assert len(report.undeclared_reads) == 4
    assert [write.name for write in report.writes] == ["CREATURE_RULES_FLAG0"]