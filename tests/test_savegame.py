"""Save-game reader model tests and real-save checks (read-only)."""

from __future__ import annotations

from pathlib import Path

import pytest

from dao_port.savegame import (
    ProfileAddin,
    ProfileData,
    SaveGame,
    SaveGameError,
    SaveMetadata,
    SavedArea,
    SavedPlaceable,
    SavedPlayer,
    SavedPlotFlag,
    parse_save_bytes,
    read_profile,
    read_save,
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
