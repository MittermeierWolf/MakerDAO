"""Tests for the loose-file index."""

from __future__ import annotations

import pytest

from dao_port.loose_files import LooseFileIndex


@pytest.fixture()
def tree(tmp_path):
    (tmp_path / "modules" / "single player" / "audio" / "sound").mkdir(parents=True)
    (tmp_path / "Addins" / "DLC1" / "module" / "audio").mkdir(parents=True)
    (tmp_path / "modules" / "single player" / "audio" / "sound" / "Amb_Water.fsb").write_bytes(b"x" * 10)
    (tmp_path / "Addins" / "DLC1" / "module" / "audio" / "amb_water.fsb").write_bytes(b"y" * 4)
    (tmp_path / "modules" / "single player" / "story.bik").write_bytes(b"z" * 7)
    return tmp_path


def test_finds_by_relative_path_case_insensitively(tree):
    index = LooseFileIndex(tree)
    entry = index.find("Modules/Single Player/Audio/Sound/amb_water.fsb")
    assert entry is not None
    assert entry.relative.endswith("Amb_Water.fsb")
    assert entry.size == 10


def test_basename_lookup_prefers_the_shortest_path(tree):
    index = LooseFileIndex(tree)
    entry = index.find("amb_water.fsb")
    assert entry is not None
    assert entry.relative == "Addins/DLC1/module/audio/amb_water.fsb"


def test_extension_filter_limits_the_scan(tree):
    index = LooseFileIndex(tree, extensions={"fsb"})
    assert index.names("fsb") == [
        "Addins/DLC1/module/audio/amb_water.fsb",
        "modules/single player/audio/sound/Amb_Water.fsb",
    ]
    assert index.find("story.bik") is None


def test_missing_root_is_reported(tmp_path):
    with pytest.raises(FileNotFoundError, match="install root not found"):
        LooseFileIndex(tmp_path / "nope")


def test_read_returns_bytes(tree):
    index = LooseFileIndex(tree)
    assert index.read("modules/single player/story.bik") == b"z" * 7


def test_unknown_name_returns_none(tree):
    index = LooseFileIndex(tree)
    assert index.find("does_not_exist.fsb") is None
