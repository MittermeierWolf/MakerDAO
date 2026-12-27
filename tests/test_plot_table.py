"""PLTS plot table model, persisted flag words, and VM plot routines."""

from __future__ import annotations

import struct

from dao_port.ncs import read_ncs_bytes
from dao_port.plot_table import (
    CodexEntry,
    JournalEntry,
    JournalState,
    PlotAssist,
    PlotDefinition,
    PlotFlag,
    PlotState,
    PlotTable,
    PlotType,
)
from dao_port.script_vm import (
    GET_PARTY_PLOT_FLAG,
    GET_PLOT_ENTRY_NAME,
    GET_PLOT_FLAG_NAME,
    GET_PLOT_GUID,
    GET_PLOT_RESREF,
    GET_PLOT_REWARD_ID,
    SET_PARTY_PLOT_FLAG,
    SET_STORY_PLOT,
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


def test_journal_and_codex_side_effects_of_plot_flags():
    table = PlotTable()
    table.plot_types.rows[3] = PlotType(3, "Codex - Creatures", True, False)
    table.plot_types.rows[13] = PlotType(13, "Tutorial - Controls", True, True)

    def add_plot(guid: str, resref: str, entry_type: int, name: str,
                 flags: tuple[PlotFlag, ...]) -> None:
        table.entries[guid.lower()] = PlotDefinition(
            guid=guid, resref=resref, name_strref=7000, name_text=name, script="",
            priority=1, entry_type=entry_type, allow_pausing=False,
            flags_words=(0, 0, 0, 0), flags=flags,
        )
        table.by_resref[resref.lower()] = guid.lower()

    add_plot("STORYGUID", "story_plot", 2, "Story",
             (PlotFlag(0, "SHOW_STORY", 0, 9001, "Chapter One", False, False, "", ""),))
    add_plot("QUESTGUID", "quest_one", 1, "Test Quest", (
        PlotFlag(0, "START_QUEST", 0, 9002, "Find the thing", False, False, "area1", "offer1",
                 (PlotAssist("marker", True),)),
        PlotFlag(1, "END_QUEST", 0, 9003, "Done", True, False, "", ""),
    ))
    add_plot("CODEXGUID", "codex_wolf", 3, "Wolf",
             (PlotFlag(0, "SHOW_CODEX", 0, 9004, "Wolf codex", False, False, "", ""),))
    add_plot("TUTORIALGUID", "tut_controls", 13, "Controls",
             (PlotFlag(0, "SHOW_TUTORIAL", 0, 9005, "Press W", False, False, "", ""),))

    state = PlotState(table)
    game = GameState(plots=state)
    machine, result = _run(_const_string("STORYGUID") + _action(SET_STORY_PLOT, 1), game)
    assert result.halted == "retn"
    assert state.journal.story_plot == "story_plot"

    assert state.set_flag("STORYGUID", 0, True)
    assert state.journal.story_text == "Chapter One"
    assert state.journal.story_text_strref == 9001

    assert state.set_flag("QUESTGUID", 0, True)
    assert len(state.journal.active) == 1
    entry = state.journal.active[0]
    assert (entry.resref, entry.title, entry.text, entry.parent_plot, entry.area_tag,
            entry.offer_id) == ("quest_one", "Test Quest", "Find the thing", "", "area1",
                                "offer1")
    # Journal::UpdateEntry activates the first added quest when none is active.
    assert state.journal.active_plot == "quest_one"
    assert state.journal.destinations["marker"] == {"questguid"}
    assert state.set_flag("QUESTGUID", 1, True)
    assert state.journal.active == []
    assert len(state.journal.completed) == 1
    assert state.journal.completed[0].text == "Done"
    assert state.journal.completed[0].completed is True

    assert state.set_flag("CODEXGUID", 0, True)
    assert state.set_flag("TUTORIALGUID", 0, True)
    assert [(item.resref, item.text, item.unread) for item in state.journal.codex] == [
        ("codex_wolf", "Wolf codex", True),
        ("tut_controls", "Press W", False),
    ]
    assert state.journal.unread_codex() == ["codex_wolf"]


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


def test_journal_text_lookup_and_conversation_records():
    table = PlotTable()
    table.plot_types.rows[1] = PlotType(1, "Quests", False, False)
    table.entries["questlookup"] = PlotDefinition(
        guid="QUESTLOOKUP", resref="lookup_quest", name_strref=0,
        name_text="Lookup Quest", script="", priority=1, entry_type=1,
        allow_pausing=False, flags_words=(0, 0, 0, 0),
        flags=(
            PlotFlag(0, "START", 0, 7001, "", False, False, "", ""),
            PlotFlag(1, "UPDATE", 0, 7002, "", False, False, "", ""),
        ),
    )
    table.by_resref["lookup_quest"] = "questlookup"
    state = PlotState(table)
    # A strref that resolves empty is not journal text; flags only count when
    # the talk-table lookup reports non-empty text.
    state.journal.flag_text_lookup = lambda strref: False
    assert state.set_flag("QUESTLOOKUP", 0, True)
    assert state.journal.active == []
    state.journal.flag_text_lookup = lambda strref: strref == 7002
    assert state.set_flag("QUESTLOOKUP", 1, True)
    assert len(state.journal.active) == 1
    assert state.journal.active[0].text == ""
    assert state.journal.active[0].text_strref == 7002

    # Journal::BeginConversationRecord keeps 25 newest-first transcripts.
    for _ in range(27):
        state.journal.begin_conversation_record()
    assert len(state.journal.conversations) == 25
    state.journal.add_conversation_line(300, 301)
    state.journal.add_player_conversation_line(302)
    assert len(state.journal.conversations[0].lines) == 2
    first, second = state.journal.conversations[0].lines
    assert (first.speaker, first.line, first.is_player) == (300, 301, False)
    assert (second.speaker, second.line, second.is_player) == (0, 302, True)


def test_seed_stone_prisoner_offer_startup():
    table = PlotTable()
    table.plot_types.rows[1] = PlotType(1, "Quests", False, False)
    table.plot_types.rows[14] = PlotType(14, "Plot Group", False, False)

    def add_plot(guid: str, resref: str, entry_type: int, name_strref: int,
                 parent: str = "", flags: tuple[PlotFlag, ...] = ()) -> None:
        table.entries[guid.lower()] = PlotDefinition(
            guid=guid, resref=resref, name_strref=name_strref, name_text="",
            script="", priority=1, entry_type=entry_type, allow_pausing=False,
            flags_words=(0, 0, 0, 0), flags=flags, parent_plot=parent,
        )
        table.by_resref[resref.lower()] = guid.lower()

    add_plot("5A5C0ECE5C1243F0AA6C23F172EEE762", "gwb_plot_group", 14, 395092)
    add_plot(
        "83CA726284D348AF92357FBA3C4B63AE", "shl000pt_main", 1, 402878,
        parent="gwb_plot_group",
        flags=(
            PlotFlag(0, "SHL_TALKED_TO_FELIX", 0, 402875, "", False, False, "", ""),
            PlotFlag(8, "SHL_INSTALLED", 0, 404370, "", False, False, "", ""),
        ),
    )

    state = PlotState(table)
    assert state.seed_dlc_offer_startup() is True
    entry = state.journal.active[0]
    assert (entry.resref, entry.title_strref, entry.text_strref, entry.group_name,
            entry.updated) == ("shl000pt_main", 402878, 404370, "gwb_plot_group", True)
    assert state.get_flag("83CA726284D348AF92357FBA3C4B63AE", 8) is True
    assert state.journal.active_plot == "shl000pt_main"
    assert state.seed_dlc_offer_startup() is False
    assert len(state.journal.active) == 1

    empty = PlotState(PlotTable())
    assert empty.seed_dlc_offer_startup() is False
    assert empty.journal.active == []
    assert empty.journal.active_plot == ""


def test_journal_active_quest_and_read_actions():
    journal = JournalState(
        active=[
            JournalEntry(resref="q1", updated=True),
            JournalEntry(resref="q2", updated=False),
        ],
        codex=[
            CodexEntry(resref="cod_a", unread=True, updated=True),
            CodexEntry(resref="cod_b", unread=True, updated=False),
        ],
    )
    journal.set_active_plot("q2")
    assert journal.active_plot == "q2"
    journal.mark_all_quests_read()
    assert [entry.updated for entry in journal.active] == [False, False]
    journal.mark_codex_read("COD_A")
    assert [(entry.updated, entry.unread) for entry in journal.codex] == [
        (False, False),
        (False, True),
    ]
    journal.mark_all_codex_read()
    assert all(not entry.updated and not entry.unread for entry in journal.codex)
