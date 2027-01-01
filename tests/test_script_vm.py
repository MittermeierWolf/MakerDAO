"""The small NWScript stack machine: opcodes, locals, and honest limits."""

from __future__ import annotations

import os
import struct
from pathlib import Path

import pytest

from dao_port.ncs import read_ncs_bytes
from dao_port.script_vm import (
    GET_LOCAL_INT,
    GET_LOCAL_STRING,
    ADJUST_FOLLOWER_APPROVAL,
    GET_FOLLOWER_APPROVAL,
    GET_TAG,
    GET_GAME_DIFFICULTY,
    IS_OBJECT_VALID,
    ensure_default_follower_approval,
    is_companion_approval_id,
    SET_FOLLOWER_APPROVAL_DESCRIPTION,
    SET_FOLLOWER_APPROVAL_ENABLED,
    TYPE_ARRAY,
    TYPE_FLOAT,
    TYPE_OBJECT,
    GET_CREATURE_PROPERTY,
    HAS_ABILITY,
    ADD_ABILITY,
    REMOVE_ABILITY,
    SET_CREATURE_PROPERTY,
    GameState,
    Machine,
    ObjectRef,
    ObjectState,
    ScriptVmError,
    UnimplementedRoutine,
)

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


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


def test_game_difficulty_query():
    machine, result = _run_with_state(_action(GET_GAME_DIFFICULTY, 0), GameState())
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == 1
    state = GameState(game_difficulty=2)
    machine, result = _run_with_state(_action(GET_GAME_DIFFICULTY, 0), state)
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == 2


def test_hero_properties_and_abilities_from_chargen():
    state = GameState(hero_tag="hero", hero_properties={1: 20.0}, hero_abilities={4001, 4022})

    # GetCreatureProperty(GetHero(), PROPERTY_ATTRIBUTE_STRENGTH)
    body = _const_int(1) + _action(502) + _action(GET_CREATURE_PROPERTY, 2)
    machine, result = _run_with_state(body, state)
    assert result.halted == "retn"
    top = machine.stack[machine.sp - 1]
    assert top.kind == TYPE_FLOAT
    assert top.data == 20.0

    body = _const_int(9) + _action(502) + _action(GET_CREATURE_PROPERTY, 2)
    machine, _ = _run_with_state(body, state)
    assert machine.stack[machine.sp - 1].data == 0.0

    body = _const_int(4001) + _action(502) + _action(HAS_ABILITY, 2)
    machine, _ = _run_with_state(body, state)
    assert machine.stack[machine.sp - 1].data == 1
    body = _const_int(999) + _action(502) + _action(HAS_ABILITY, 2)
    machine, _ = _run_with_state(body, state)
    assert machine.stack[machine.sp - 1].data == 0

    body = (_const_int(100100) + _action(502) + _action(ADD_ABILITY, 2)
            + _const_int(100100) + _action(502) + _action(HAS_ABILITY, 2))
    machine, _ = _run_with_state(body, state)
    assert machine.stack[machine.sp - 1].data == 1
    assert 100100 in state.hero_abilities

    body = (_const_int(100100) + _action(502) + _action(REMOVE_ABILITY, 2)
            + _const_int(100100) + _action(502) + _action(HAS_ABILITY, 2))
    machine, _ = _run_with_state(body, state)
    assert machine.stack[machine.sp - 1].data == 0
    assert 100100 not in state.hero_abilities

    body = _const_int(14) + _const_int(2) + _action(502) + _action(SET_CREATURE_PROPERTY, 3)
    machine, _ = _run_with_state(body, state)
    assert state.hero_properties[2] == 14.0


def test_follower_approval_routines_update_state_and_clamp():
    # AdjustFollowerApproval(obj, n) pushes n then obj (parameter pop order is
    # last-pushed = first parameter).
    enabled = _const_int(1) + _obj_by_tag("follower") + _action(SET_FOLLOWER_APPROVAL_ENABLED, 2)
    raise_by_30 = _const_int(30) + _obj_by_tag("follower") + _action(ADJUST_FOLLOWER_APPROVAL, 2)
    raise_by_80 = _const_int(80) + _obj_by_tag("follower") + _action(ADJUST_FOLLOWER_APPROVAL, 2)
    description = _const_int(371241) + _obj_by_tag("follower") + _action(
        SET_FOLLOWER_APPROVAL_DESCRIPTION, 2)
    get_value = _obj_by_tag("follower") + _action(GET_FOLLOWER_APPROVAL, 1)
    state = GameState()

    def run(body: bytes):
        data = _wrap(body + bytes([0x20, 0x00]))
        script = read_ncs_bytes(data, "approval.ncs")
        machine = Machine(script, {})
        machine.state = state
        machine.objects["follower"] = ObjectState(tag="follower", kind="creature")
        return machine, machine.run(data)

    machine, result = run(enabled + raise_by_30 + raise_by_80 + description + get_value)
    assert result.halted == "retn"
    assert state.follower_approval == {"follower": 100}
    assert state.follower_approval_description == {"follower": 371241}
    assert machine.stack[machine.sp - 1].data == 100

    lower_by_250 = _const_int(-250) + _obj_by_tag("follower") + _action(
        ADJUST_FOLLOWER_APPROVAL, 2)
    machine, result = run(lower_by_250 + get_value)
    assert result.halted == "retn"
    assert state.follower_approval == {"follower": -100}
    assert machine.stack[machine.sp - 1].data == -100

    disable = _const_int(0) + _obj_by_tag("follower") + _action(
        SET_FOLLOWER_APPROVAL_ENABLED, 2)
    machine, result = run(disable + get_value)
    assert result.halted == "retn"
    assert state.follower_approval == {}
    assert machine.stack[machine.sp - 1].data == 0


def test_default_companion_approval_fallback_for_missing_save_entries():
    assert is_companion_approval_id("gen00fl_dog")
    assert is_companion_approval_id("GEN00FL_ALISTAIR")
    assert not is_companion_approval_id("bear_black")
    assert not is_companion_approval_id("bhn100cr_gilmore")
    state = GameState()
    ensure_default_follower_approval(state, "gen00fl_dog", "gen00fl_dog")
    assert state.follower_approval == {"gen00fl_dog": 100}
    assert state.follower_approval_description == {"gen00fl_dog": 371489}
    ensure_default_follower_approval(state, "gen00fl_alistair", "gen00fl_alistair")
    assert state.follower_approval["gen00fl_alistair"] == 0
    assert state.follower_approval_description["gen00fl_alistair"] == 371487
    # Existing save/script entries are preserved.
    state.follower_approval["gen00fl_dog"] = 12
    ensure_default_follower_approval(state, "gen00fl_dog", "gen00fl_dog")
    assert state.follower_approval["gen00fl_dog"] == 12
    ensure_default_follower_approval(state, "bear_black", "bear_black")
    assert "bear_black" not in state.follower_approval


def test_an_unimplemented_engine_function_names_itself():
    # 2457 is not an implemented engine routine; the VM must name the routine instead of
    # inventing an answer.
    body = bytes([0x05, 0x00]) + struct.pack(">H", 2457) + bytes([0x00])
    with pytest.raises(UnimplementedRoutine) as error:
        _run(body)
    assert error.value.routine == 2457
    assert "2457" in str(error.value)


def _action(routine: int, argc: int = 0) -> bytes:
    return bytes([0x05, 0x00]) + struct.pack(">H", routine) + bytes([argc])


def _obj_by_tag(tag: str) -> bytes:
    return _const_string(tag) + _action(211, 1)


def _run_with_state(body: bytes, state: GameState, variables: dict[str, object] | None = None):
    data = _wrap(body + bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "synthetic.ncs")
    machine = Machine(script, variables or {})
    machine.state = state
    return machine, machine.run(data)


def test_module_object_locals_are_read_from_the_module_table():
    # GetLocalString(GetModule(), "PLOT") reads CUTSCENE_SET_PLOT-style module locals.
    body = _const_string("PLOT") + _action(224) + _action(69, 2)
    state = GameState(module="area", module_variables={"PLOT": "GUID"})
    machine, result = _run_with_state(body, state)
    assert result.halted == "retn"
    assert result.writes == []
    assert machine.stack[machine.sp - 1].data == "GUID"


def test_begin_conversation_records_the_request():
    body = (_const_string("") + _action(224) + _action(502) + _action(440, 3))
    state = GameState(module="area", hero_tag="PLAYER")
    machine, result = _run_with_state(body, state)
    assert result.halted == "retn"
    assert result.conversations == [("PLAYER", "area", "")]
    assert machine.stack[machine.sp - 1].data == 1


def test_ut_get_nearest_object_by_tag_answers_from_the_object_map():
    body = _const_int(0) + _const_string("father") + _action(223) + _action(360, 3)
    state = GameState(module="area", hero_tag="PLAYER")
    data = _wrap(body + bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "synthetic.ncs")
    machine = Machine(script, {})
    machine.state = state
    father = ObjectState(tag="father", kind="creature")
    machine.objects["father"] = father
    result = machine.run(data)
    assert result.halted == "retn"
    assert isinstance(machine.stack[machine.sp - 1].data, ObjectRef)
    assert machine.stack[machine.sp - 1].data.tag == "father"


def test_get_nearest_objects_by_tag_returns_readable_array():
    body = _const_string("father") + _action(435, 1)
    state = GameState(module="area", hero_tag="PLAYER")

    def run(script_body: bytes):
        data = _wrap(script_body + bytes([0x20, 0x00]))
        script = read_ncs_bytes(data, "synthetic.ncs")
        machine = Machine(script, {})
        machine.state = state
        machine.objects["father"] = ObjectState(tag="father", kind="creature")
        return machine, machine.run(data)

    machine, result = run(body)
    assert result.halted == "retn"
    top = machine.stack[machine.sp - 1]
    assert top.kind == TYPE_ARRAY
    assert len(top.data) == 1
    assert top.data[0].data.tag == "father"

    size_machine, _ = run(body + _action(708, 1))
    assert size_machine.stack[size_machine.sp - 1].data == 1


def test_readarray_indexes_a_stored_array_and_party_list_is_an_array():
    cpdownsp = bytes([0x01, 0x01]) + struct.pack(">i", -8) + struct.pack(">h", 4)
    movsp = bytes([0x1B, 0x00]) + struct.pack(">i", -4)
    readarray = bytes([0x32, 0x01]) + struct.pack(">i", -8) + struct.pack(">h", 4)
    body = (bytes([0x02, 0x06]) + _const_string("father") + _action(435, 1) + cpdownsp
            + movsp + _const_int(0) + readarray)
    state = GameState(module="area", hero_tag="PLAYER", followers={"follower"})
    data = _wrap(body + bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "synthetic.ncs")
    machine = Machine(script, {})
    machine.state = state
    machine.objects["father"] = ObjectState(tag="father", kind="creature")
    result = machine.run(data)
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].kind == TYPE_OBJECT
    assert machine.stack[machine.sp - 1].data.tag == "father"

    # Index 1 is out of range for the one-element match list and reads as int 0.
    oob_body = (bytes([0x02, 0x06]) + _const_string("father") + _action(435, 1)
                + cpdownsp + movsp + _const_int(1) + readarray)
    machine2, _ = _run_with_state(oob_body, state)
    assert machine2.stack[machine2.sp - 1].kind == 3
    assert machine2.stack[machine2.sp - 1].data == 0

    party_machine, _ = _run_with_state(_action(504, 0) + _action(708, 1), state)
    assert party_machine.stack[party_machine.sp - 1].data == 2


def test_nearest_objects_sort_by_distance_and_get_team_is_an_array():
    source = ObjectState(tag="area", kind="area", position=(0.0, 0.0, 0.0))
    near = ObjectState(tag="Guard", kind="creature", position=(1.0, 0.0, 0.0))
    far = ObjectState(tag="guard", kind="creature", position=(5.0, 0.0, 0.0))
    body = (_const_int(0) + _const_int(0) + _const_int(-1) + _const_int(2)
            + _const_int(-1) + _const_string("GUARD") + _action(223, 0)
            + _action(435, 7))
    # Handcrafted bytecode keeps the same source object (GET_AREA) used by shipped scripts.
    source_ref = ObjectRef(tag="area", kind="area")
    state = GameState(module="area")
    data = _wrap(body + bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "synthetic.ncs")
    machine = Machine(script, {}, state=state, object_list=[source, far, near])
    machine.set_self(source_ref)
    result = machine.run(data)
    assert result.halted == "retn"
    top = machine.stack[machine.sp - 1]
    assert top.kind == TYPE_ARRAY
    assert len(top.data) == 2
    assert [item.data.tag for item in top.data] == ["Guard", "guard"]

    team_body = _const_int(1) + _action(808, 1)
    team_machine, _ = _run_with_state(team_body, state)
    team_top = team_machine.stack[team_machine.sp - 1]
    assert team_top.kind == TYPE_ARRAY
    assert team_top.data == ()

    inc_body = _const_int(5) + bytes([0x24, 0x03]) + struct.pack(">i", -4)
    inc_machine, _ = _run(inc_body)
    assert inc_machine.stack[inc_machine.sp - 1].data == 6


def test_team_membership_group_hostility_and_perception_state():
    a = ObjectState(tag="a", kind="creature", team_id=2, group_id=1,
                    position=(0.0, 0.0, 0.0), perceived={"b", "p"})
    b = ObjectState(tag="b", kind="creature", team_id=2, group_id=2,
                    position=(3.0, 0.0, 0.0))
    c = ObjectState(tag="c", kind="creature", team_id=3, group_id=1,
                    position=(1.0, 0.0, 0.0))
    p = ObjectState(tag="p", kind="placeable", team_id=2, group_id=1,
                    position=(2.0, 0.0, 0.0))
    state = GameState(module="area", hero_tag="a", followers={"b"})
    objects = [a, b, c, p]

    def run(body: bytes):
        data = _wrap(body + bytes([0x20, 0x00]))
        machine = Machine(read_ncs_bytes(data, "team.ncs"), {}, state=state,
                          object_list=objects)
        return machine, machine.run(data)

    machine, result = run(_const_int(32) + _const_int(2) + _action(808, 2))
    assert result.halted == "retn"
    top = machine.stack[machine.sp - 1]
    assert top.kind == TYPE_ARRAY
    assert [item.data.tag for item in top.data] == ["a", "b"]
    machine, _ = run(_const_int(2) + _action(808, 1))
    assert [item.data.tag for item in machine.stack[machine.sp - 1].data] == ["a", "b"]
    machine, _ = run(_const_int(512) + _const_int(2) + _action(808, 2))
    assert [item.data.tag for item in machine.stack[machine.sp - 1].data] == ["p"]
    machine, _ = run(_const_int(32) + _const_int(-1) + _action(808, 2))
    assert machine.stack[machine.sp - 1].data == ()

    machine, _ = run(_obj_by_tag("a") + _action(807, 1))
    assert machine.stack[machine.sp - 1].data == 2
    machine, _ = run(_obj_by_tag("ghost") + _action(807, 1))
    assert machine.stack[machine.sp - 1].data == -1
    machine, _ = run(_obj_by_tag("b") + _action(469, 1))
    assert machine.stack[machine.sp - 1].data == 2
    machine, _ = run(_obj_by_tag("ghost") + _action(469, 1))
    assert machine.stack[machine.sp - 1].data == -1

    machine, _ = run(_const_int(1) + _const_int(2) + _const_int(1) + _action(467, 3))
    assert machine.sp == 0
    machine, _ = run(_const_int(2) + _const_int(1) + _action(466, 2))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("b") + _obj_by_tag("a") + _action(468, 2))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("c") + _obj_by_tag("a") + _action(468, 2))
    assert machine.stack[machine.sp - 1].data == 0
    machine, _ = run(_obj_by_tag("b") + _obj_by_tag("a") + _action(170, 2))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("c") + _obj_by_tag("a") + _action(170, 2))
    assert machine.stack[machine.sp - 1].data == 0
    machine, _ = run(_obj_by_tag("a") + _action(164, 1))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("c") + _action(164, 1))
    assert machine.stack[machine.sp - 1].data == 0
    machine, _ = run(_obj_by_tag("a") + _action(165, 1))
    assert machine.stack[machine.sp - 1].data == 1

    c.alive = False
    machine, _ = run(_obj_by_tag("c") + _action(237, 1))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("a") + _action(237, 1))
    assert machine.stack[machine.sp - 1].data == 0

    machine, _ = run(_const_int(5) + _obj_by_tag("c") + _action(806, 2)
                     + _obj_by_tag("c") + _action(807, 1))
    assert machine.stack[machine.sp - 1].data == 5
    # Persist the mutated object states (the Machine copies its input list).
    objects[:] = machine.object_list
    machine, _ = run(_const_int(4) + _obj_by_tag("a") + _action(470, 2)
                     + _obj_by_tag("a") + _action(469, 1))
    assert machine.stack[machine.sp - 1].data == 4
    machine, _ = run(_const_int(32) + _const_int(5) + _action(808, 2))
    assert [item.data.tag for item in machine.stack[machine.sp - 1].data] == ["c"]
    machine, _ = run(_const_int(32) + _const_int(2) + _action(808, 2))
    assert [item.data.tag for item in machine.stack[machine.sp - 1].data] == ["a", "b"]


def test_nearest_filters_use_living_and_perceived_object_state():
    area = ObjectState(tag="area", kind="area", position=(0.0, 0.0, 0.0))
    dead = ObjectState(tag="Guard", kind="creature", position=(1.0, 0.0, 0.0), alive=False)
    alive = ObjectState(tag="guard", kind="creature", position=(5.0, 0.0, 0.0))
    state = GameState(module="area")

    def run(objects, body: bytes):
        data = _wrap(body + bytes([0x20, 0x00]))
        machine = Machine(read_ncs_bytes(data, "nearest_filter.ncs"), {}, state=state,
                          object_list=objects)
        return machine, machine.run(data)

    def by_tag(living: int) -> bytes:
        # GetNearestObjectsByTag(GetArea, "GUARD", -1, 5, living, perceived, include)
        return (_const_int(0) + _const_int(0) + _const_int(living) + _const_int(5)
                + _const_int(-1) + _const_string("GUARD") + _action(223, 0)
                + _action(435, 7))

    machine, _ = run([area, dead, alive], by_tag(1))
    top = machine.stack[machine.sp - 1]
    assert [item.data.tag for item in top.data] == ["guard"]
    machine, _ = run([area, dead, alive], by_tag(0))
    top = machine.stack[machine.sp - 1]
    assert [item.data.tag for item in top.data] == ["Guard", "guard"]

    source = ObjectState(tag="seer", kind="creature", position=(0.0, 0.0, 0.0),
                         perceived={"near_guard"})
    near = ObjectState(tag="near_guard", kind="creature", position=(1.0, 0.0, 0.0))
    far = ObjectState(tag="far_guard", kind="creature", position=(5.0, 0.0, 0.0))
    off = ObjectState(tag="off_guard", kind="creature", active=False,
                      position=(0.0, 2.0, 0.0))

    def all_nearest(perceived: int) -> bytes:
        # GetNearestObjects(seer, OBJECT_TYPE_CREATURE, 5, 0, perceived, 0)
        return (_const_int(0) + _const_int(perceived) + _const_int(0) + _const_int(5)
                + _const_int(32) + _obj_by_tag("seer") + _action(433, 6))

    machine, _ = run([source, near, far, off], all_nearest(1))
    top = machine.stack[machine.sp - 1]
    assert [item.data.tag for item in top.data] == ["near_guard"]
    machine, _ = run([source, near, far, off], all_nearest(0))
    top = machine.stack[machine.sp - 1]
    assert [item.data.tag for item in top.data] == ["near_guard", "far_guard"]

    machine, _ = run([area], _const_int(0) + _const_int(1) + _const_int(0)
                     + _const_int(5) + _const_int(32) + _action(223, 0) + _action(433, 6))
    assert machine.stack[machine.sp - 1].data == ()


def test_dialogue_ambient_state_and_requests():
    hero = ObjectState(tag="hero", kind="creature", conversation="hero.dlg")
    npc = ObjectState(tag="npc", kind="creature")
    state = GameState(hero_tag="hero", conversation_ambient=True,
                      conversation_parameter=7)

    def run(body: bytes):
        data = _wrap(body + bytes([0x20, 0x00]))
        machine = Machine(read_ncs_bytes(data, "dialogue.ncs"), {},
                          state=state, object_list=[hero, npc])
        return machine, machine.run(data)

    machine, result = run(_action(344, 0))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_action(443, 0))
    assert machine.stack[machine.sp - 1].data == 7
    machine, _ = run(_action(438, 0))
    assert machine.stack[machine.sp - 1].data.tag == "hero"
    machine, _ = run(_obj_by_tag("hero") + _action(444, 1))
    assert machine.stack[machine.sp - 1].data == 1
    machine, _ = run(_obj_by_tag("npc") + _action(444, 1))
    assert machine.stack[machine.sp - 1].data == 0

    machine, result = run(_const_string("npc.dlg") + _obj_by_tag("npc") + _action(579, 2))
    assert machine.stack[machine.sp - 1].data == 0
    assert len(result.dispatched) == 1
    event = result.dispatched[0]
    assert event.event_type == "command_start_conversation"
    assert event.target_tag == "npc"
    assert event.string1 == "npc.dlg"

    machine, result = run(_obj_by_tag("npc") + _action(626, 1))
    assert machine.stack[machine.sp - 1].data == 1
    event = result.dispatched[-1]
    assert event.event_type == "clear_ambient_dialogs"
    assert event.object_tag == "npc"
    assert event.param1 == 0 and event.param2 == 1
    machine, result = run(_action(626, 0))
    assert machine.stack[machine.sp - 1].data == 1
    event = result.dispatched[-1]
    assert event.object_tag == ""
    assert event.param1 == 1 and event.param2 == 1


def test_writearray_and_ut_nearest_distance():
    source = ObjectState(tag="area", kind="area", position=(0.0, 0.0, 0.0))
    near = ObjectState(tag="Guard", kind="creature", position=(1.0, 0.0, 0.0))
    far = ObjectState(tag="guard", kind="creature", position=(5.0, 0.0, 0.0))
    cpdownsp = bytes([0x01, 0x01]) + struct.pack(">i", -8) + struct.pack(">h", 4)
    movsp = bytes([0x1B, 0x00]) + struct.pack(">i", -4)
    writearray = bytes([0x30, 0x01]) + struct.pack(">i", -12) + struct.pack(">h", 4)
    readarray = bytes([0x32, 0x01]) + struct.pack(">i", -8) + struct.pack(">h", 4)
    body = (bytes([0x02, 0x06]) + _const_string("GUARD") + _action(435, 1) + cpdownsp
            + movsp + _const_int(0) + _action(223, 0) + writearray + _const_int(0)
            + readarray)
    state = GameState(module="area")
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "write.ncs"), {}, state=state,
                      object_list=[source, far, near])
    result = machine.run(data)
    assert result.halted == "retn"
    # The array element was overwritten with the area object by writearray.
    assert machine.stack[machine.sp - 1].kind == TYPE_OBJECT
    assert machine.stack[machine.sp - 1].data.tag == "area"

    ut_body = (_const_int(0) + _const_string("GUARD") + _action(223, 0)
               + _action(360, 3))
    ut_data = _wrap(ut_body + bytes([0x20, 0x00]))
    ut_machine = Machine(read_ncs_bytes(ut_data, "ut.ncs"), {}, state=state,
                         object_list=[source, far, near])
    ut_machine.run(ut_data)
    top = ut_machine.stack[ut_machine.sp - 1]
    assert top.kind == TYPE_OBJECT
    assert top.data.tag == "Guard"


def test_set_local_writes_persist_into_the_module_table():
    # SetLocalString(GetModule(), "PLOT", "VALUE"): arguments push value, name, object.
    body = (_const_string("VALUE") + _const_string("PLOT") + _action(224) + _action(70, 3))
    state = GameState(module="area", module_variables={})
    machine, result = _run_with_state(body, state)
    assert result.halted == "retn"
    assert result.writes == [("SetLocalString", "PLOT")]
    assert state.module_variables["PLOT"] == "VALUE"


def test_string_left_and_load_cutscene_request():
    left_body = (_const_int(2) + _const_string("abcd") + _action(100, 2))
    machine, result = _run_with_state(left_body, GameState(module="area"))
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == "ab"

    right_body = (_const_int(2) + _const_string("abcd") + _action(99, 2))
    machine, result = _run_with_state(right_body, GameState(module="area"))
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == "cd"

    cut_body = (_const_string("intro.cut") + _action(647, 1))
    machine, result = _run_with_state(cut_body, GameState(module="area"))
    assert result.halted == "retn"
    assert result.cut_requests == [("intro.cut", "", 0)]


def test_event_integer_and_string_payload_maps():
    from dao_port.script_vm import (
        GET_CURRENT_EVENT,
        GET_EVENT_INTEGER,
        GET_EVENT_STRING,
        GameEvent,
    )

    event = GameEvent(kind="plot_flag", type_id=27,
                      integers=((2, 77),), strings=((0, "plot-guid"),))

    body = (_const_int(2) + _action(GET_CURRENT_EVENT, 0)
            + _action(GET_EVENT_INTEGER, 2))
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "event_int.ncs"), {}, event=event)
    result = machine.run(data)
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == 77

    body = (_const_int(0) + _action(GET_CURRENT_EVENT, 0)
            + _action(GET_EVENT_STRING, 2))
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "event_str.ncs"), {}, event=event)
    result = machine.run(data)
    assert result.halted == "retn"
    assert machine.stack[machine.sp - 1].data == "plot-guid"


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
    from dao_port.script_vm import GameEvent, ObjectRef
    from dao_port.trigger_state import trigger_report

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


def test_unary_neg_consumes_one_stack_cell():
    # Treating neg as binary popped the frame's low local on every neg.
    machine, result = _run(_const_int(5) + bytes([0x19, 0x00]))
    assert result.halted == "retn"
    assert machine.sp == 1
    assert machine.stack[0].data == -5

    # A value beneath the operand must survive the neg.
    data = _wrap(_const_int(41) + _const_int(5) + bytes([0x19, 0x00]) + bytes([0x20, 0x00]))
    script = read_ncs_bytes(data, "neg.ncs")
    m = Machine(script, {})
    m.run(data)
    assert m.sp == 2
    assert m.stack[0].data == 41
    assert m.stack[1].data == -5


def test_void_engine_command_leaves_the_stack_unchanged():
    # SetLoadHint is declared void: it pops its two arguments and pushes nothing.
    body = (_const_int(1) + _const_string("world_map")
            + bytes([0x05, 0x00]) + struct.pack(">H", 322) + bytes([0x02]))
    machine, result = _run(body)
    assert result.halted == "retn"
    assert machine.sp == 0


def test_do_area_transition_records_area_then_waypoint():
    # Call convention: the compiler pushes arguments in reverse, so the top of stack
    # is the first parameter (sArea); DAO's handler pops area first, waypoint second.
    body = (_const_string("wmw_den_alienage_ne") + _const_string("den300ar_elven_alienage")
            + bytes([0x05, 0x00]) + struct.pack(">H", 745) + bytes([0x02]))
    machine, result = _run(body)
    assert result.halted == "retn"
    assert result.transitions == [("den300ar_elven_alienage", "wmw_den_alienage_ne")]
    assert machine.sp == 1
    assert machine.stack[0].data == 1


def test_get_placeable_action_uses_object_variables():

    state = ObjectState(tag="door", kind="placeable", active=True,
                        variables={"PLC_AT_DEST_AREA_TAG": "dest_area",
                                   "PLC_AT_DEST_TAG": "dest_wp"})
    body = (bytes([0x04, 0x06]) + struct.pack(">i", 0)
            + bytes([0x05, 0x00]) + struct.pack(">H", 152) + bytes([0x01]))
    data = _wrap(body + bytes([0x20, 0x00]))
    machine = Machine(read_ncs_bytes(data, "use.ncs"), {}, event=None,
                      objects={"door": state},
                      self_object=ObjectRef("door", "placeable"))
    machine.run(data)
    assert machine.stack[machine.sp - 1].data == 15


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_real_placeable_area_transition_script_resolves_both_arguments():
    """den360ip_to_map (from den360ar_slaver_compound) reaches DoAreaTransition."""
    from dao_port.area_templates import read_area_template_resource
    from dao_port.resource_manager import ResourceManager
    from dao_port.script_vm import GameEvent, GameState

    manager = ResourceManager(str(INSTALL), use_cache=False)
    template = read_area_template_resource(manager, "den360ip_to_map.utp")
    variables: dict[str, object] = {}
    for entry in template.root.get("VarTable", []) or []:
        fields = entry.fields
        name = fields.get("Name")
        value = fields.get("Value")
        kind = fields.get("Type")
        if name is None or value is None:
            continue
        kind_id = int(kind.value) if kind is not None else 1
        raw = str(value.value)
        if kind_id == 1:
            try:
                variables[str(name.value).strip()] = int(raw.strip() or 0)
            except ValueError:
                variables[str(name.value).strip()] = 0
        elif kind_id == 2:
            try:
                variables[str(name.value).strip()] = float(raw.strip() or 0)
            except ValueError:
                variables[str(name.value).strip()] = 0.0
        else:
            variables[str(name.value).strip()] = raw
    assert variables["PLC_AT_DEST_AREA_TAG"] == "den300ar_elven_alienage"
    assert variables["PLC_AT_DEST_TAG"] == "wmw_den_alienage_ne"

    payload = manager.read_resolution(manager.resolve("den360ip_to_map.ncs"))
    script = read_ncs_bytes(payload, "den360ip_to_map.ncs")
    self_ref = ObjectRef("den360ip_to_map", "placeable")
    event = GameEvent(kind="placeable_use", creator=ObjectRef("player", "creature"), type_id=14)
    machine = Machine(
        script,
        variables,
        event=event,
        objects={
            "den360ip_to_map": ObjectState(tag="den360ip_to_map", kind="placeable",
                                           active=True,
                                           variables={k: str(v) for k, v in variables.items()}),
            "player": ObjectState(tag="player", kind="creature", active=True),
        },
        state=GameState(module="den360ar_slaver_compound", hero_tag="player"),
        self_object=self_ref,
    )
    result = machine.run(payload)
    assert result.halted == "retn"
    assert result.instructions == 308
    assert result.transitions == [("den300ar_elven_alienage", "wmw_den_alienage_ne")]


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_real_placeable_core_compound_door_uses_door_waypoint():
    """den360ip_to_alienage runs placeable_core and exits at den300wp_from_compound."""
    from dao_port.area_templates import read_area_template_resource
    from dao_port.resource_manager import ResourceManager
    from dao_port.script_vm import GameEvent, GameState

    manager = ResourceManager(str(INSTALL), use_cache=False)
    template = read_area_template_resource(manager, "den360ip_to_alienage.utp")
    variables: dict[str, object] = {}
    for entry in template.root.get("VarTable", []) or []:
        fields = entry.fields
        name = fields.get("Name")
        value = fields.get("Value")
        kind = fields.get("Type")
        if name is None or value is None:
            continue
        kind_id = int(kind.value) if kind is not None else 1
        raw = str(value.value)
        if kind_id == 1:
            try:
                variables[str(name.value).strip()] = int(raw.strip() or 0)
            except ValueError:
                variables[str(name.value).strip()] = 0
        elif kind_id == 2:
            try:
                variables[str(name.value).strip()] = float(raw.strip() or 0)
            except ValueError:
                variables[str(name.value).strip()] = 0.0
        else:
            variables[str(name.value).strip()] = raw
    assert variables["PLC_AT_DEST_AREA_TAG"] == "den300ar_elven_alienage"
    assert variables["PLC_AT_DEST_TAG"] == "den300wp_from_compound"
    assert template.event_script == "placeable_core"

    payload = manager.read_resolution(manager.resolve("placeable_core.ncs"))
    script = read_ncs_bytes(payload, "placeable_core.ncs")
    self_ref = ObjectRef("den360ip_to_alienage", "placeable")
    event = GameEvent(kind="placeable_use", creator=ObjectRef("player", "creature"), type_id=14)
    machine = Machine(
        script,
        variables,
        event=event,
        objects={
            "den360ip_to_alienage": ObjectState(
                tag="den360ip_to_alienage",
                kind="placeable",
                active=True,
                variables={k: str(v) for k, v in variables.items()},
            ),
            "player": ObjectState(tag="player", kind="creature", active=True),
        },
        state=GameState(module="den360ar_slaver_compound", hero_tag="player"),
        self_object=self_ref,
    )
    result = machine.run(payload)
    assert result.halted == "retn"
    assert result.instructions == 366
    assert result.transitions == [("den300ar_elven_alienage", "den300wp_from_compound")]