"""Unit tests for trigger volumes and polygon containment (no installation)."""

from __future__ import annotations

import math

from dao_port.area_objects import AreaObject, AreaObjects
from dao_port.trigger_volume import read_trigger_volumes, trigger_contains


def _area(geometry, position=(10.0, 20.0, 5.0), orientation=(0.0, 0.0, 0.0, 1.0)):
    trigger = AreaObject(
        kind="trigger",
        template_resref="test_tr",
        tag="test_trigger",
        position=position,
        orientation=orientation,
        geometry=tuple(geometry),
    )
    marker = AreaObject(
        kind="trigger",
        template_resref=None,
        tag=None,
        position=(0.0, 0.0, 0.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        geometry=((0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 1.0, 0.0)),
    )
    return AreaObjects(
        path=None,
        tag="area",
        layout="env",
        music_preset=None,
        reverb_preset=None,
        no_teleport=None,
        north=None,
        objects=(trigger, marker),
    )


def test_read_trigger_volumes_skips_tagless_and_templateless_rows() -> None:
    area = _area(((-1.0, -1.0, 0.0), (1.0, -1.0, 0.0), (1.0, 1.0, 0.0), (-1.0, 1.0, 0.0)))
    volumes = read_trigger_volumes(area)

    assert len(volumes) == 1
    volume = volumes[0]
    assert volume.tag == "test_trigger"
    assert volume.object_index == 0
    assert volume.polygon == ((-1.0, -1.0), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0))


def test_trigger_contains_points_relative_to_position() -> None:
    area = _area(((-1.0, -1.0, 0.0), (1.0, -1.0, 0.0), (1.0, 1.0, 0.0), (-1.0, 1.0, 0.0)))
    volume = read_trigger_volumes(area)[0]

    assert trigger_contains(volume, 10.5, 20.2)
    assert not trigger_contains(volume, 12.0, 20.0)
    assert not trigger_contains(volume, 10.0, 22.0)


def test_trigger_contains_rotates_the_point_into_local_space() -> None:
    half = math.sqrt(0.5)
    orientation = (0.0, 0.0, half, half)  # +90 degrees about Z
    area = _area(
        ((-1.0, -1.0, 0.0), (1.0, -1.0, 0.0), (1.0, 1.0, 0.0), (-1.0, 1.0, 0.0)),
        orientation=orientation,
    )
    volume = read_trigger_volumes(area)[0]

    # World +Y is local +X after the rotation, so it is inside; world +X is local -Y.
    assert trigger_contains(volume, 10.0, 20.5)
    assert not trigger_contains(volume, 11.5, 20.0)
