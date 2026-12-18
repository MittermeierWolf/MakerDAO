"""Action ids from the engine's own script language definition."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from dao_port.ncs import read_ncs_bytes
from dao_port.script_ldf import ScriptLdfError, describe, merge_definitions, parse_script_ldf

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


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


def test_merge_keeps_what_each_copy_declares():
    first = parse_script_ldf("int A( ) = 1;")
    second = parse_script_ldf("int B( ) = 2;\nint A( ) = 1;")
    merged = merge_definitions(first, second)
    assert sorted(merged) == [1, 2]
    assert merged[1].name == "A"


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_patch_copies_disagree_and_the_union_is_taken():
    # Measured: base 651, patch001 653, patch002 657, patch003 653. patch003 is not a
    # superset of patch002, so "newest patch wins" would lose four declarations.
    from dao_port.resource_container import read_entry_payload

    tables = []
    for name in ("data/scripts.erf", "patch/patch001.erf", "patch/patch002.erf",
                 "patch/patch003.erf"):
        container = INSTALL / "packages/core" / name
        data = read_entry_payload(str(container), "script.ldf")
        tables.append(parse_script_ldf(data))
    assert [len(table) for table in tables] == [651, 653, 657, 653]
    assert 443 not in tables[3] and 443 in tables[2]
    merged = merge_definitions(*tables)
    assert len(merged) == 657


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_declared_table_still_leaves_twenty_ids_unnamed():
    """The LDF is not the whole table; this pins the measured gap.

    Across the 253 retail scripts, 20 routine ids are called but declared nowhere:
    patch-level union gives 657 names, and ``cscript.ldf`` is a different id space
    (160 actions, ids 0..171), so it cannot fill them. ``712`` alone is called 268
    times, which is why the gap is worth recording instead of hiding.
    """
    from dao_port.resource_container import list_entries, read_entry_payload
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    tables = []
    for name in ("data/scripts.erf", "patch/patch001.erf", "patch/patch002.erf",
                 "patch/patch003.erf"):
        container = INSTALL / "packages/core" / name
        tables.append(parse_script_ldf(read_entry_payload(str(container), "script.ldf")))
    merged = merge_definitions(*tables)

    rim = INSTALL / "packages/core/data/designerscripts.rim"
    names = [entry.name for entry in list_entries(rim) if entry.name.lower().endswith(".ncs")]
    undeclared: dict[int, int] = {}
    for name in names:
        script = read_ncs_bytes(read_entry_payload(str(rim), name), name)
        for action_id, count in script.actions.items():
            if action_id not in merged:
                undeclared[action_id] = undeclared.get(action_id, 0) + count
    assert len(undeclared) == 20
    assert max(undeclared, key=undeclared.get) == 712
    assert sum(undeclared.values()) == 691