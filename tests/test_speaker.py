"""Trigger speaker -> creature -> conversation, and the talk table that feeds it."""

from __future__ import annotations

from pathlib import Path

import pytest

from dao_port.speaker import (
    SpeakerError,
    read_conversation,
    read_creature,
    walk_conversation,
)

INSTALL = Path("/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition")
TALK = INSTALL / "packages/core/data/talktables/core_en-us.tlk"
MODULE_TALK = INSTALL / "modules/single player/data/talktables/singleplayer_en-us.tlk"


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_the_speaker_resolves_to_a_creature_and_its_conversation():
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    creature = read_creature(manager, "urn110cr_genitivi")
    assert creature.tag == "urn110cr_genitivi"
    assert creature.dialog_resref == "urn110_genitivi"
    assert creature.plot == 1

    conversation = read_conversation(manager, creature.dialog_resref, opening=3,
                                     owner_tag=creature.tag)
    assert conversation.resref == "urn110_genitivi"
    assert conversation.total_lines > 500
    assert len(conversation.roots) >= 5
    # The opening line is real shipped text, spoken by the creature itself.
    assert conversation.opening
    first = conversation.opening[0]
    assert first.strref == 62240
    assert "My own expedition" in first.text
    assert first.speaker == "urn110cr_genitivi"
    assert first.links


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


@pytest.mark.skipif(not MODULE_TALK.exists(), reason="module talk table not available")
def test_dialogue_text_lives_in_the_module_table():
    """Conversation strrefs index the module table, not the core one.

    62240 is the Genitivi opener. It is absent from ``core_en-us.tlk`` (51,846 ids,
    codex/UI) and present in ``singleplayer_en-us.tlk`` — which declares 194,753
    entries, above the generic GFF4 list guard, so the talk-table reader lifts it.
    """
    from dao_port.talk_table import read_talk_table_any

    module = read_talk_table_any(MODULE_TALK).text_map()
    core = read_talk_table_any(TALK).text_map()
    assert 62240 in module
    assert "My own expedition" in module[62240].replace("\x00", "")
    assert 62240 not in core
    assert len(module) > 140_000


@pytest.mark.skipif(not INSTALL.exists(), reason="install not available")
def test_walking_the_graph_produces_the_actual_conversation():
    """From the first node, the links give the exchange a player would have."""
    from dao_port.resource_manager import ResourceManager

    manager = ResourceManager(str(INSTALL), use_cache=False)
    steps = walk_conversation(manager, "urn110_genitivi", start=0,
                              owner_tag="urn110cr_genitivi", max_steps=12)
    assert len(steps) >= 8
    first = steps[0]
    assert first.speaker == "urn110cr_genitivi"
    assert "My own expedition" in first.text
    # The node offers four replies, and the first of them is the player asking why.
    assert first.choices == 4
    replies = [step for step in steps if step.speaker == "player"]
    assert replies
    assert any("Why are you still here then?" in step.text for step in replies)
    # A DFS with a visited set terminates: no node appears twice.
    assert len({step.index for step in steps}) == len(steps)
