"""Action ids from the engine's own script language definition."""

from __future__ import annotations

from pathlib import Path

import pytest

from dao_port.script_ldf import ScriptLdfError, describe, parse_script_ldf

INSTALL = Path("/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition")


def test_declarations_are_parsed_with_ids_types_and_parameters():
    text = """
/// A comment line.
int GetLocalInt( object oObject, string sVarName ) = 63;
void SetLocalInt( object oObject, string sVarName, int nValue ) = 64;
object GetHero( ) = 502;
"""
    actions = parse_script_ldf(text)
    assert actions[63].name == "GetLocalInt"
    assert actions[63].return_type == "int"
    assert actions[63].parameters == ("object oObject", "string sVarName")
    assert actions[64].name == "SetLocalInt"
    assert actions[502].parameters == ()
    assert actions[502].signature() == "object GetHero()"


def test_undeclared_ids_are_marked_rather_than_invented():
    actions = parse_script_ldf("int Thing( ) = 7;")
    assert describe(actions, 7) == "int Thing()"
    assert describe(actions, 504) == "action_504(?)"


def test_empty_input_is_rejected():
    with pytest.raises(ScriptLdfError):
        parse_script_ldf("// nothing here\n")


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_retail_definition_declares_the_known_actions():
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    actions = parse_script_ldf(manager.read_resolution(manager.resolve("script.ldf")))
    assert len(actions) > 600
    assert actions[63].name == "GetLocalInt"
    assert actions[502].name == "GetHero"
    assert actions[209].name == "GetTag"
