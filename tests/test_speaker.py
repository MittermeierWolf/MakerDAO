"""Trigger speaker -> creature -> conversation, and the talk table that feeds it."""

from __future__ import annotations

from pathlib import Path

import pytest

from dao_port.speaker import SpeakerError, read_conversation, read_creature

INSTALL = Path("/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition")
TALK = INSTALL / "packages/core/data/talktables/core_en-us.tlk"


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_speaker_resolves_to_a_creature_and_its_conversation():
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    creature = read_creature(manager, "urn110cr_genitivi")
    assert creature.tag == "urn110cr_genitivi"
    assert creature.dialog_resref == "urn110_genitivi"
    assert creature.plot == 1

    conversation = read_conversation(manager, creature.dialog_resref, opening=3)
    assert conversation.resref == "urn110_genitivi"
    assert conversation.total_lines > 500
    assert len(conversation.roots) >= 5
    # The nodes are real: they carry talk-table references and outgoing links.
    assert conversation.opening
    assert conversation.opening[0].strref > 0
    assert conversation.opening[0].links


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_a_missing_creature_is_reported_rather_than_invented():
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    with pytest.raises(SpeakerError):
        read_creature(manager, "no_such_creature_tag")


@pytest.mark.skipif(not TALK.exists(), reason="talk table not available")
def test_the_talk_table_is_gff4_not_tlk_v3():
    """DAO ships talk tables as GFF4 ``TLK `` payloads, not TLK V3 binaries.

    The V3 reader reads garbage here (ids like 274524 and tens of thousands of
    0xFFFFFFFF), which is why dialogue text resolved to nothing at first.
    """
    from dao_port.talk_table import read_talk_table_any

    data = TALK.read_bytes()
    assert data[:4] == b"GFF "
    table = read_talk_table_any(TALK)
    assert len(table.entries) > 60_000
    first = table.entries[0]
    assert first.string_id > 0
    assert len(first.text) > 10
