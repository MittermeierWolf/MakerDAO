"""Save-game reader model tests and real-save checks (read-only)."""

from __future__ import annotations

from dataclasses import replace
from pathlib import Path

import pytest

from dao_port.savegame import (
    CharacterXml,
    SavedApproval,
    SavedArea,
    SavedConversation,
    SavedConversationLine,
    SavedCreature,
    SavedGroupHostility,
    SavedJournalDestination,
    SavedJournalEntry,
    SavedPlaceable,
    SavedPlayer,
    SavedPlotFlag,
    SavedStatProperty,
    SavedPortrait,
    SavedPlotGroup,
    SavedTrigger,
    SaveGame,
    SaveGameError,
    SaveMetadata,
    build_metadata_bytes,
    build_save_bytes,
    copy_character_xml_for,
    discover_save_slots,
    discovery_canonical_lines,
    parse_save_bytes,
    patch_save_bytes,
    portable_documents_root,
    portable_save_path,
    read_profile,
    read_save,
    write_save,
)

REAL_SAVES = Path(
    "/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/compatdata/47810/"
    "pfx/drive_c/users/steamuser/Documents/BioWare/Dragon Age"
)


def _manual_save() -> SaveGame:
    player = SavedPlayer(
        template_resref="default_player",
        position=(1.0, 2.0, 3.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        object_id=42,
        name="Tester",
        name_strref=7,
        active=True,
        appearance_type=3,
        appearance_gender=2,
        appearance_morph_name="",
        sound_set="ss_pc_fdwarf_sultry",
        map_zoom=1.0,
        map_legend=0,
        time_played=9,
    )
    area = SavedArea(
        resref="test_area",
        object_id=5,
        placeables=(
            SavedPlaceable(
                "test_door", (4.0, 5.0, 6.0), (0.0, 0.0, 0.0, 1.0), 10, 2, True, True, "", False
            ),
        ),
        area_map=(1, 0, 1),
        rooms_viewed=(3,),
    )
    return SaveGame(
        version_build=13263,
        version_internal=1,
        cheat_used=False,
        campaign_resource="single player",
        areas=(area,),
        player=player,
        party_leader_id=42,
        selected_character_id=42,
        money=17,
        plot_flags=(
            SavedPlotFlag("BBBB", (2, 0, 0, 0)),
            SavedPlotFlag("AAAA", (1, 0, 0, 0)),
        ),
        unread_codex=("codex_b", "codex_a"),
        metadata=SaveMetadata(name="Tester", area_name="Test Area"),
    )


def test_player_stats_and_abilities_round_trip():
    save = replace(
        _manual_save(),
        player=replace(
            _manual_save().player,
            stats=(
                SavedStatProperty(1, 20.0, 0.0),
                SavedStatProperty(7, 100.0, 0.0, True, 100.0),
            ),
            spells=(20,),
            talents=(4022, 14),
            skills=(4001, 4002, 100100),
        ),
    )
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.player.stats == (
        SavedStatProperty(1, 20.0, 0.0, True, 20.0),
        SavedStatProperty(7, 100.0, 0.0, True, 100.0),
    )
    assert parsed.player.spells == (20,)
    assert parsed.player.talents == (4022, 14)
    assert parsed.player.skills == (4001, 4002, 100100)
    lines = parsed.canonical_lines()
    assert "PLAYERSTAT\t1=20.000000/0.000000/20.000000;7=100.000000/0.000000/100.000000" in lines
    assert "PLAYERABILITY\t20\t4022,14\t4001,4002,100100" in lines
    assert patch_save_bytes(payload, parsed) == payload


def test_player_morph_blob_round_trip():
    blob = b"DMORPH1|HM_CPS_P01.mop|-|none|-|-|-2|-2|"
    save = replace(
        _manual_save(),
        player=replace(_manual_save().player, morph_blob=blob),
    )
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.player == save.player
    assert parsed.player.morph_blob == blob
    assert "PLAYERMORPH\t40:59cd7ae4053a56c7" in parsed.canonical_lines()
    assert patch_save_bytes(payload, parsed) == payload


def test_player_portrait_round_trip():
    portrait = SavedPortrait(
        pitch=10.0,
        yaw=-20.0,
        background=18.0,
        expression=0.25,
        distance=0.5,
        horizontal=-0.25,
        vertical=0.5,
    )
    save = replace(_manual_save(), player=replace(_manual_save().player, portrait=portrait))
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.player.portrait == portrait
    assert (
        "PLAYERPORTRAIT\t10.000000\t-20.000000\t18.000000\t0.250000\t0.500000\t"
        "-0.250000\t0.500000"
    ) in parsed.canonical_lines()
    assert patch_save_bytes(payload, parsed) == payload
    # A patched portrait change updates the existing save bytes.
    changed = replace(parsed.player, portrait=SavedPortrait(pitch=-5.0, background=9.0))
    patched = patch_save_bytes(payload, replace(parsed, player=changed))
    assert parse_save_bytes(patched).player.portrait == changed.portrait
    # Patching changed stats/ability lists rewrites the nested list blocks.
    rich = replace(
        _manual_save(),
        player=replace(
            _manual_save().player,
            stats=(SavedStatProperty(1, 20.0, 0.0, True, 20.0),),
            spells=(20,),
            talents=(4022,),
            skills=(4001, 4002),
        ),
    )
    rich_payload = build_save_bytes(rich)
    rich_parsed = parse_save_bytes(rich_payload)
    assert patch_save_bytes(rich_payload, rich_parsed) == rich_payload
    changed_player = replace(
        rich_parsed.player,
        stats=(
            SavedStatProperty(1, 30.0, 5.0, True, 35.0),
            SavedStatProperty(7, 100.0, 10.0, True, 110.0),
        ),
        spells=(20, 21),
        talents=(4022, 14),
        skills=(4001, 4002, 100100),
    )
    patched_stats = patch_save_bytes(rich_payload, replace(rich_parsed, player=changed_player))
    reparsed = parse_save_bytes(patched_stats)
    assert reparsed.player.stats == changed_player.stats
    assert reparsed.player.spells == (20, 21)
    assert reparsed.player.talents == (4022, 14)
    assert reparsed.player.skills == (4001, 4002, 100100)
    assert patch_save_bytes(patched_stats, reparsed) == patched_stats


def test_canonical_lines_define_settled_order_and_fields():
    lines = _manual_save().canonical_lines()
    assert lines[0] == "VERSION\t13263\t1\t0"
    assert lines[1] == "CAMPAIGN\tsingle player"
    assert lines[2].startswith("PARTY\t42\t42\t17\t2\t2\t0")
    assert lines[3].startswith(
        "PLAYER\tdefault_player\t1.000000,2.000000,3.000000\t"
        "0.000000,0.000000,0.000000,1.000000\t42\tTester"
    )
    assert lines[4] == (
        "META\t\tTest Area\t0\t0\t0\t0\t0\t0\tTester\t\t\t"
    )
    assert lines[5] == "PLOT\tAAAA\t1\t0\t0\t0"
    assert lines[6] == "PLOT\tBBBB\t2\t0\t0\t0"
    assert lines[7] == "CODEX\tcodex_a"
    assert lines[8] == "CODEX\tcodex_b"
    assert lines[9] == "AREA\ttest_area\t5\t1\t0\t0\t0\t0\t0\t1,0,1\t3"
    assert lines[10] == (
        "PLACEABLE\ttest_door\t4.000000,5.000000,6.000000\t"
        "0.000000,0.000000,0.000000,1.000000\t10\t2\t1\t1\t\t0"
    )


def test_journal_entries_round_trip_from_scratch():
    active = SavedJournalEntry(
        resref="quest_one", title="Test Quest", title_strref=7001, text="Find the thing",
        text_strref=9002, parent_plot="", area_tag="area1", offer_id="offer1",
        completed=False, group_name="", updated=True,
    )
    completed = SavedJournalEntry(
        resref="quest_zero", title="Old Quest", title_strref=7002, text="Done",
        text_strref=9003, parent_plot="group", area_tag="", offer_id="",
        completed=True, group_name="group", updated=False,
    )
    save = replace(
        _manual_save(),
        journal_active=(active,),
        journal_completed=(completed,),
        journal_story_plot="story_plot",
        journal_story_text="Chapter One",
        journal_story_text_strref=9001,
    )
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.journal_active == (active,)
    assert parsed.journal_completed == (completed,)
    assert parsed.journal_story_plot == "story_plot"
    assert parsed.journal_story_text == "Chapter One"
    assert parsed.journal_story_text_strref == 9001
    assert parsed.unread_codex == save.unread_codex
    lines = parsed.canonical_lines()
    assert (
        "JOURNAL\t0\tquest_one\t7001\tTest Quest\t9002\tFind the thing\t\tarea1\toffer1\t\t1"
        in lines
    )
    assert (
        "JOURNAL\t1\tquest_zero\t7002\tOld Quest\t9003\tDone\tgroup\t\t\tgroup\t0" in lines
    )
    assert "STORY\tstory_plot\t9001\tChapter One" in lines


def test_from_scratch_journal_related_lists_round_trip():
    manual = _manual_save()
    destination = SavedJournalDestination(tag="dest_tag", plots=("GUID1", "GUID2"))
    conversation = SavedConversation(
        lines=(SavedConversationLine(101, 202, 0), SavedConversationLine(303, 404, 1))
    )
    orphan = SavedJournalEntry(
        resref="orphan_one", title="Orphan", title_strref=7001, text="Lost",
        text_strref=9001, parent_plot="parent", area_tag="area", offer_id="offer",
        completed=False, group_name="group", updated=True,
    )
    group = SavedPlotGroup(name="plot_group", flag1=1, flag2=0, group_type=5)
    save = replace(
        manual,
        journal_destinations=(destination,),
        journal_conversations=(conversation,),
        journal_orphans=(orphan,),
        plot_groups=(group,),
    )
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.journal_destinations == (destination,)
    assert parsed.journal_conversations == (conversation,)
    assert parsed.journal_orphans == (orphan,)
    assert parsed.plot_groups == (group,)
    lines = parsed.canonical_lines()
    assert "DEST\tdest_tag\tGUID1,GUID2" in lines
    assert "CONV\t0\t101\t202\t0" in lines
    assert "CONV\t0\t303\t404\t1" in lines
    assert "ORPHAN\torphan_one\t7001\tOrphan\t9001\tLost\tparent\tarea\toffer\tgroup\t1" in lines
    assert "GROUP\tplot_group\t1\t0\t5" in lines


def test_patch_resizes_journal_and_unread_codex_on_fresh_save():
    manual = _manual_save()
    first = SavedJournalEntry(
        resref="quest_one", title="Test Quest", title_strref=7001, text="Find the thing",
        text_strref=9002, parent_plot="", area_tag="area1", offer_id="offer1",
        completed=False, group_name="", updated=True,
    )
    second = SavedJournalEntry(
        resref="quest_two", title="Second Quest", title_strref=7003, text="More work",
        text_strref=9004, parent_plot="group", area_tag="area2", offer_id="offer2",
        completed=False, group_name="group", updated=False,
    )
    completed = SavedJournalEntry(
        resref="quest_zero", title="Old Quest", title_strref=7002, text="Done",
        text_strref=9003, parent_plot="group", area_tag="", offer_id="",
        completed=True, group_name="group", updated=False,
    )
    destination = SavedJournalDestination(tag="dest_tag", plots=("GUID1", "GUID2"))
    conversation = SavedConversation(
        lines=(SavedConversationLine(101, 202, 0), SavedConversationLine(303, 404, 1))
    )
    orphan = SavedJournalEntry(
        resref="orphan_one", title="Orphan", title_strref=7001, text="Lost",
        text_strref=9001, parent_plot="parent", area_tag="area", offer_id="offer",
        completed=False, group_name="group", updated=True,
    )
    group = SavedPlotGroup(name="plot_group", flag1=1, flag2=0, group_type=5)
    initial = replace(manual, journal_active=(first,), unread_codex=())
    base = build_save_bytes(initial)
    assert patch_save_bytes(base, initial) == base
    target = replace(
        initial,
        journal_active=(first, second),
        journal_completed=(completed,),
        journal_story_plot="story_plot",
        journal_story_text="Chapter One",
        journal_story_text_strref=9001,
        unread_codex=("codex_a", "codex_b"),
        journal_destinations=(destination,),
        journal_conversations=(conversation,),
        journal_orphans=(orphan,),
        plot_groups=(group,),
    )
    patched = patch_save_bytes(base, target)
    reparsed = parse_save_bytes(patched)
    assert reparsed.journal_active == (first, second)
    assert reparsed.journal_completed == (completed,)
    assert (reparsed.journal_story_plot, reparsed.journal_story_text,
            reparsed.journal_story_text_strref) == ("story_plot", "Chapter One", 9001)
    assert reparsed.unread_codex == ("codex_a", "codex_b")
    assert reparsed.journal_destinations == (destination,)
    assert reparsed.journal_conversations == (conversation,)
    assert reparsed.journal_orphans == (orphan,)
    assert reparsed.plot_groups == (group,)
    assert patch_save_bytes(patched, reparsed) == patched


def test_from_scratch_creature_health_uses_crs1_stats():
    manual = _manual_save()
    creature = SavedCreature(
        template_resref="test_creature", position=(7.0, 8.0, 9.0),
        orientation=(0.0, 0.0, 0.0, 1.0), object_id=11, active=True, tag="test_creature",
        plot=False, health=77, max_health=120, rank=1, group_id=3, team_id=-1,
    )
    save = replace(manual, areas=(replace(manual.area, creatures=(creature,)),))
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert len(parsed.area.creatures) == 1
    assert (parsed.area.creatures[0].health, parsed.area.creatures[0].max_health) == (77, 120)
    assert patch_save_bytes(payload, parsed) == payload
    assert any(
        line.startswith("CREATURE\ttest_creature\t") and "\t77\t120\t" in line
        for line in parsed.canonical_lines()
    )


def test_rejects_non_save_payload():
    plot_bytes = (REAL_SAVES / "Settings/Profile.dap").read_bytes() if REAL_SAVES.exists() else b""
    if plot_bytes:
        with pytest.raises(SaveGameError):
            parse_save_bytes(plot_bytes)
    with pytest.raises(Exception):
        parse_save_bytes(b"not a gff file")


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_real_aedan_save_and_all_local_saves():
    save = read_save(REAL_SAVES / "Characters/Aedan/Saves/AutoSave_1/savegame.das")
    assert save.version_build == 13263
    assert save.area.resref == "bhn100ar_castle_cousland"
    assert save.player.name == "Aedan"
    assert save.player.position == pytest.approx((-37.8555107, -10.0016975, 0.0228390))
    assert save.player.appearance_type == 15
    assert len(save.plot_flags) == 972
    assert sum(entry.any_set for entry in save.plot_flags) == 50
    assert len(save.area.placeables) == 56
    assert len(save.area.creatures) == 57
    assert len(save.area.waypoints) == 33
    assert save.metadata is not None
    assert save.metadata.name == "Aedan"
    assert save.metadata.area_name == "Castle Cousland"
    assert save.metadata.gender == 1 and save.metadata.race == 3 and save.metadata.class_id == 1

    # Representative saves parse (Aedan + a small and a large Hero save).
    for relative in (
        "Characters/Aedan/Saves/AutoSave_1/savegame.das",
        "Characters/Aedan/Saves/QuickSave_1/savegame.das",
        "Characters/Hero/Saves/Slot_1/savegame.das",
    ):
        parsed = read_save(REAL_SAVES / relative)
        assert parsed.area.resref
        assert parsed.player.name

    profile = read_profile(REAL_SAVES / "Settings/Profile.dap")
    assert profile.build_number == 13263
    assert profile.last_used_profile == "default"
    assert profile.addin_count == 19
    assert profile.offer_count == 9
    assert profile.addins[0].name == "DAO_PRC_NRX_1"
    assert profile.addins[0].enabled


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_patch_writer_identity_and_mutations():
    path = REAL_SAVES / "Characters/Aedan/Saves/AutoSave_1/savegame.das"
    base = path.read_bytes()
    save = read_save(path)
    assert patch_save_bytes(base, save) == base

    changed_player = replace(
        save.player,
        position=(-12.5, 34.25, 1.5),
        orientation=(0.0, 0.0, 0.25, 0.9682458),
        active=False,
    )
    first_plot = replace(save.plot_flags[0], words=(0xAABBCCDD, 2, 0, 0x80000000))
    plots = (first_plot,) + save.plot_flags[1:]
    first_placeable = replace(save.area.placeables[0], state=2, usable=False, plot=True)
    first_creature = replace(
        save.area.creatures[0],
        position=(9.0, 8.0, 7.0),
        orientation=(0.0, 0.0, 0.5, 0.8660254),
        active=False,
        plot=True,
    )
    changed_area = replace(
        save.area,
        placeables=(first_placeable,) + save.area.placeables[1:],
        creatures=(first_creature,) + save.area.creatures[1:],
    )
    changed = replace(save, player=changed_player, plot_flags=plots, areas=(changed_area,))
    patched = patch_save_bytes(base, changed)
    assert len(patched) == len(base)
    parsed = parse_save_bytes(patched)
    assert parsed.player.position == pytest.approx((-12.5, 34.25, 1.5))
    assert parsed.player.orientation == pytest.approx((0.0, 0.0, 0.25, 0.9682458))
    assert parsed.player.active is False
    assert parsed.plot_flags[0].words == (0xAABBCCDD, 2, 0, 0x80000000)
    assert parsed.area.placeables[0].state == 2
    assert parsed.area.placeables[0].usable is False
    assert parsed.area.placeables[0].plot is True
    assert parsed.area.creatures[0].position == pytest.approx((9.0, 8.0, 7.0))
    assert parsed.area.creatures[0].active is False
    assert parsed.area.creatures[0].plot is True
    # Untouched structures stay intact.
    assert parsed.area.resref == save.area.resref
    assert len(parsed.area.placeables) == len(save.area.placeables)
    assert len(parsed.area.creatures) == len(save.area.creatures)
    assert parsed.plot_flags[1].words == save.plot_flags[1].words


def test_character_xml_parse_and_optional_fields():
    xml = (
        '<PlayerCharacter Name="Tester" Folder="Tester" Portrait="p.png" '
        'Avatar="a.jpg" Race="3" Class="1" Gender="1" Area="" Origin="5" '
        'SoundSet="ss_pc_mhuman_wise" Money="0" CurrentHealth="140" MaxHealth="140" '
        'CurrentStamina="100" MaxStamina="100" Level="1" XP="0" XPNeeded="1" '
        'Platform="PC" Tint="1"><SpellList /></PlayerCharacter>'
    )
    parsed = CharacterXml.parse_text(xml)
    assert parsed.name == "Tester"
    assert parsed.race == 3 and parsed.class_id == 1 and parsed.gender == 1
    assert parsed.origin == 5 and parsed.sound_set == "ss_pc_mhuman_wise"
    assert parsed.max_health == 140 and parsed.level == 1
    with pytest.raises(Exception):
        CharacterXml.parse_text("<NotACharacter />")


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_real_save_creature_health_comes_from_stats_and_patches_current():
    base = REAL_SAVES / "Characters/Aedan/Saves/AutoSave_1/savegame.das"
    data = base.read_bytes()
    save = read_save(base)
    by_resref = {creature.template_resref: creature for creature in save.areas[0].creatures}
    mother = by_resref["bhn100cr_mother"]
    assert (mother.health, mother.max_health) == (120, 120)
    dog = by_resref["gen00fl_dog"]
    assert (dog.health, dog.max_health) == (150, 150)
    assert patch_save_bytes(data, save) == data

    creatures = list(save.areas[0].creatures)
    index = creatures.index(mother)
    creatures[index] = replace(mother, health=77)
    patched = replace(save, areas=(replace(save.areas[0], creatures=tuple(creatures)),))
    patched_bytes = patch_save_bytes(data, patched)
    reparsed = parse_save_bytes(patched_bytes)
    changed = {
        creature.template_resref: creature for creature in reparsed.areas[0].creatures
    }["bhn100cr_mother"]
    assert (changed.health, changed.max_health) == (77, 120)
    assert patch_save_bytes(patched_bytes, reparsed) == patched_bytes


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_real_save_patch_resizes_journal_and_unread_codex():
    base = REAL_SAVES / "Characters/Aedan/Saves/AutoSave_1/savegame.das"
    data = base.read_bytes()
    save = read_save(base)
    assert patch_save_bytes(data, save) == data
    added = SavedJournalEntry(
        resref="quest_new", title="New Quest", title_strref=7001, text="Do it",
        text_strref=9001, parent_plot="grp", area_tag="area", offer_id="off",
        completed=False, group_name="grp", updated=True,
    )
    destination = SavedJournalDestination(tag="tag_new", plots=("GUID1", "GUID2"))
    conversation = SavedConversation(
        lines=(SavedConversationLine(101, 202, 0), SavedConversationLine(303, 404, 1))
    )
    orphan = SavedJournalEntry(
        resref="orphan_new", title="Orphan", title_strref=7001, text="Lost",
        text_strref=9001, parent_plot="parent", area_tag="area", offer_id="offer",
        completed=False, group_name="group", updated=True,
    )
    group = SavedPlotGroup(name="new_group", flag1=1, flag2=0, group_type=5)
    changed = replace(
        save,
        journal_active=save.journal_active + (added,),
        journal_story_plot="story_new",
        journal_story_text="Story Text",
        journal_story_text_strref=9002,
        unread_codex=("cod_cha_duncan", "codex_new"),
        journal_destinations=save.journal_destinations + (destination,),
        journal_conversations=save.journal_conversations + (conversation,),
        journal_orphans=save.journal_orphans + (orphan,),
        plot_groups=save.plot_groups + (group,),
    )
    patched = patch_save_bytes(data, changed)
    reparsed = parse_save_bytes(patched)
    assert reparsed.journal_active[-1] == added
    assert reparsed.journal_active[:-1] == save.journal_active
    assert (reparsed.journal_story_plot, reparsed.journal_story_text,
            reparsed.journal_story_text_strref) == ("story_new", "Story Text", 9002)
    assert reparsed.unread_codex == ("cod_cha_duncan", "codex_new")
    assert reparsed.journal_destinations == save.journal_destinations + (destination,)
    assert reparsed.journal_conversations == save.journal_conversations + (conversation,)
    assert reparsed.journal_orphans == save.journal_orphans + (orphan,)
    assert reparsed.plot_groups == save.plot_groups + (group,)
    assert patch_save_bytes(patched, reparsed) == patched


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_discovery_of_real_characters_and_slots():
    slots = discover_save_slots(REAL_SAVES)
    assert len(slots) == 23
    characters = {slot.character_folder for slot in slots}
    assert characters == {"Aedan", "Hero"}
    aedan = [slot for slot in slots if slot.character_folder == "Aedan"]
    assert len(aedan) == 2
    assert all(slot.has_character_xml for slot in aedan)
    assert aedan[0].character is not None and aedan[0].character.name == "Aedan"
    assert aedan[0].character.race == 3 and aedan[0].character.class_id == 1
    assert aedan[0].character.origin == 5
    assert aedan[0].metadata is not None and aedan[0].metadata.area_name == "Castle Cousland"

    hero = [slot for slot in slots if slot.character_folder == "Hero"]
    assert len(hero) == 21
    assert all(not slot.has_character_xml for slot in hero)
    assert all(slot.metadata is not None and slot.metadata.name == "Александра" for slot in hero)

    lines = discovery_canonical_lines(slots)
    assert any(line.startswith("CHARACTER\tAedan\t1\tAedan") for line in lines)
    assert any(line.startswith("CHARACTER\tHero\t0\tАлександра") for line in lines)
    assert sum(line.startswith("SLOT\t") for line in lines) == 23


def test_portable_documents_root_and_slot_path(monkeypatch, tmp_path):
    monkeypatch.delenv("DAO_SAVES", raising=False)
    repo_root = Path(__file__).resolve().parents[1]
    assert portable_documents_root() == repo_root / "saves"
    slot_path = portable_save_path("Aedan", "AutoSave_1", tmp_path)
    assert slot_path == tmp_path / "Characters" / "Aedan" / "Saves" / "AutoSave_1" / "savegame.das"

    monkeypatch.setenv("DAO_SAVES", str(tmp_path / "custom"))
    assert portable_documents_root() == tmp_path / "custom"


@pytest.mark.skipif(not REAL_SAVES.exists(), reason="local DAO saves not mounted")
def test_character_xml_copied_to_portable_slot(tmp_path):
    base = REAL_SAVES / "Characters/Aedan/Saves/AutoSave_1/savegame.das"
    target = portable_save_path("Aedan", "Portable_1", tmp_path)
    target.parent.mkdir(parents=True)
    assert copy_character_xml_for(base, target) is True
    copied = tmp_path / "Characters" / "Aedan" / "Aedan.xml"
    assert copied.is_file()
    assert copied.read_bytes() == (REAL_SAVES / "Characters/Aedan/Aedan.xml").read_bytes()


def test_fresh_save_writer_roundtrip_and_cross_language_digest():
    """From-scratch SAVE + SVMT bytes; the C++ test asserts the same FNV64."""
    import hashlib

    placeable = SavedPlaceable(
        "test_door", (4.0, 5.0, 6.0), (0.0, 0.0, 0.0, 1.0), 10, 2, True, True, "", False
    )
    save = SaveGame(
        version_build=13263,
        version_internal=1,
        cheat_used=False,
        campaign_resource="single player",
        areas=(SavedArea(resref="test_area", object_id=5, placeables=(placeable,)),),
        player=SavedPlayer(
            template_resref="default_player",
            position=(1.0, 2.0, 3.0),
            orientation=(0.0, 0.0, 0.0, 1.0),
            object_id=42,
            name="Tester",
            name_strref=7,
            active=True,
            appearance_type=3,
            appearance_gender=2,
            appearance_morph_name="",
            sound_set="ss_pc_fdwarf_sultry",
            map_zoom=1.0,
            map_legend=0,
            time_played=9,
        ),
        party_leader_id=42,
        selected_character_id=42,
        money=17,
        plot_flags=(SavedPlotFlag("BBBB", (2, 0, 0, 0)), SavedPlotFlag("AAAA", (1, 0, 0, 0))),
        unread_codex=(),
    )
    metadata = SaveMetadata(
        description="Story",
        area_name="Test Area",
        time_played=42,
        level=2,
        class_id=1,
        gender=2,
        race=1,
        background=5,
        name="Tester",
        save_name="Name",
        module_list="single player;",
        module_override_list="SP;",
    )
    payload = build_save_bytes(save)
    meta_bytes = build_metadata_bytes(metadata)
    assert len(payload) == 2548
    assert hashlib.sha256(payload).hexdigest() == (
        "ac0917c4ca18258016cf85503b28639e6fa70f9e60b54987e982ee40433db7ac"
    )
    assert len(meta_bytes) == 346
    assert hashlib.sha256(meta_bytes).hexdigest() == (
        "82e9a54095b27f9c483a94bb14f99ef45cd237248cb442a6192b3bcffff5c3b2"
    )
    parsed = parse_save_bytes(payload)
    assert parsed.player == save.player
    assert parsed.area.placeables == save.area.placeables
    assert parsed.plot_flags == (SavedPlotFlag("AAAA", (1, 0, 0, 0)),
                                 SavedPlotFlag("BBBB", (2, 0, 0, 0)))
    assert SaveMetadata.parse_bytes(meta_bytes) == metadata

    def fnv64(data: bytes) -> int:
        value = 0xCBF29CE484222325
        for byte in data:
            value ^= byte
            value = (value * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
        return value

    assert fnv64(payload) == 0x2367F462425C821E
    assert fnv64(meta_bytes) == 0xC1EECDD1BACF2F5B


def test_party_approvals_round_trip_and_patch():
    approval = SavedApproval(
        object_id=77, approval=-20, description="Ser Gilmore approves", description_strref=7001
    )
    save = replace(_manual_save(), party_approvals=(approval,))
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.party_approvals == (approval,)
    assert any(
        line.startswith("APPROVAL\t77\t-20\t7001\tSer Gilmore approves")
        for line in parsed.canonical_lines()
    )
    assert patch_save_bytes(payload, parsed) == payload

    base = build_save_bytes(_manual_save())
    patched = patch_save_bytes(base, save)
    reparsed = parse_save_bytes(patched)
    assert reparsed.party_approvals == (approval,)
    assert patch_save_bytes(patched, reparsed) == patched

    cleared = replace(reparsed, party_approvals=())
    cleared_bytes = patch_save_bytes(patched, cleared)
    assert parse_save_bytes(cleared_bytes).party_approvals == ()


def test_party_followers_round_trip_and_patch():
    follower = SavedCreature(
        template_resref="bhn100cr_gilmore",
        position=(0.0, 0.0, 0.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        object_id=1020,
        active=True,
        tag="bhn100cr_gilmore",
        plot=False,
        health=0,
        max_health=0,
        rank=0,
        group_id=0,
        team_id=0,
    )
    save = replace(_manual_save(), party_followers=(follower,))
    payload = build_save_bytes(save)
    assert len(payload) == 2750
    value = 0xCBF29CE484222325
    for byte in payload:
        value ^= byte
        value = (value * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    assert value == 0xD7CC79CC764B717
    parsed = parse_save_bytes(payload)
    assert parsed.party_followers == (follower,)
    assert any(line.startswith("FOLLOWER\tbhn100cr_gilmore\t") for line in parsed.canonical_lines())
    assert patch_save_bytes(payload, parsed) == payload

    base = build_save_bytes(_manual_save())
    patched = patch_save_bytes(base, save)
    reparsed = parse_save_bytes(patched)
    assert reparsed.party_followers == (follower,)


def test_triggers_round_trip_and_patch(tmp_path):
    trigger = SavedTrigger(
        tag="bhn100tr_cook_init",
        template_resref="bhn100tr_cook_init",
        position=(0.0, 0.0, 0.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        object_id=500,
        active=False,
        event_script="gen00tr_talk",
        trigger_type=0,
    )
    base_save = _manual_save()
    area = replace(base_save.areas[0], triggers=(trigger,), trigger_count=1)
    save = replace(base_save, areas=(area,))
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.areas[0].triggers == (trigger,)
    assert parsed.areas[0].trigger_count == 1
    assert any(
        line.startswith("TRIGGER\tbhn100tr_cook_init\tbhn100tr_cook_init\t")
        for line in parsed.canonical_lines()
    )
    assert patch_save_bytes(payload, parsed) == payload

    active_trigger = replace(trigger, active=True)
    base_with_trigger = build_save_bytes(
        replace(base_save, areas=(replace(area, triggers=(active_trigger,)),))
    )
    patched = patch_save_bytes(base_with_trigger, save)
    assert parse_save_bytes(patched).areas[0].triggers == (trigger,)

    base_path = tmp_path / "base.das"
    out_path = tmp_path / "out.das"
    base_path.write_bytes(build_save_bytes(base_save))
    write_save(base_path, out_path, save)
    assert parse_save_bytes(out_path.read_bytes()).areas[0].triggers == (trigger,)


def test_group_hostility_round_trip_and_patch() -> None:
    rows = (SavedGroupHostility(1, (0,)), SavedGroupHostility(2, (1,)))
    base = _manual_save()
    save = replace(base, group_hostilities=rows)
    payload = build_save_bytes(save)
    parsed = parse_save_bytes(payload)
    assert parsed.group_hostilities == rows
    lines = parsed.canonical_lines()
    assert "HOSTILITY\t1\t0" in lines
    assert "HOSTILITY\t2\t1" in lines
    assert patch_save_bytes(payload, parsed) == payload
    patched = patch_save_bytes(build_save_bytes(base), save)
    assert parse_save_bytes(patched).group_hostilities == rows
