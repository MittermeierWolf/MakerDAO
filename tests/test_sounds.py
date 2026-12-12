"""Tests for resolving placed sound objects to their sample families."""

from __future__ import annotations

import pytest

from dao_port.sounds import (
    SoundSample,
    build_sample_index,
    family_key,
    leaf_of,
    resolve_objects,
)


class FakeObject:
    def __init__(self, kind, tag, sound, active=True):
        self.kind = kind
        self.tag = tag
        self.sound = sound
        self.active = active


@pytest.mark.parametrize(
    ("name", "expected"),
    [
        ("amb_wallcrk1_sgl.wav", "amb_wallcrk_sgl"),
        ("amb_wallcrk4_sgl.wav", "amb_wallcrk_sgl"),
        ("amb_int_amblow2_sgl.wav", "amb_int_amblow_sgl"),
        ("416698_m.wav", "416698_m"),
        ("amb_ext_strgcry20_sgl.wav", "amb_ext_strgcry_sgl"),
    ],
)
def test_family_key_strips_only_variant_numbers(name: str, expected: str):
    assert family_key(name) == expected


def test_leaf_of_handles_paths():
    assert leaf_of("global_amb_glo/sea_lakeside/amb_wallcrk_sgl") == "amb_wallcrk_sgl"
    assert leaf_of("plain_name") == "plain_name"


def test_index_groups_variants_by_family():
    entries = {
        "bank_a": [
            ("bank_a", 0, "amb_wallcrk1_sgl.wav", 100, "ima_adpcm"),
            ("bank_a", 1, "amb_wallcrk2_sgl.wav", 120, "ima_adpcm"),
            ("bank_a", 2, "amb_other_sgl.wav", 90, "mp3"),
        ]
    }
    index = build_sample_index(entries)
    assert len(index["amb_wallcrk_sgl"]) == 2
    assert index["amb_wallcrk_sgl"][0].sample_index == 0
    assert index["amb_other_sgl"][0].codec == "mp3"


def test_resolve_objects_matches_event_paths():
    index = {
        "amb_wallcrk_sgl": [
            SoundSample("bank_a", 0, "amb_wallcrk1_sgl.wav", 100, "ima_adpcm"),
        ]
    }
    objects = [
        FakeObject("sound", "amb_wallcrk_sgl", "global_amb_glo/3d_areaeffect/amb_wallcrk_sgl"),
        FakeObject("sound", "unknown", "global_amb_glo/3d_areaeffect/amb_missing_sgl"),
        FakeObject("creature", "npc", None),
        FakeObject("sound", "inactive", "x/amb_wallcrk_sgl", active=False),
    ]
    placements = resolve_objects(objects, index)
    assert len(placements) == 3  # creatures are skipped
    assert placements[0].variants[0].bank == "bank_a"
    assert placements[0].active is True
    assert placements[1].variants == ()
    assert placements[2].active is False
