from array import array
from pathlib import Path

import pytest

from dao_port.navigation import (
    NavigationError,
    NavigationGrid,
    read_navigation,
    room_histogram,
    sample,
    summary,
)


def _grid() -> NavigationGrid:
    return NavigationGrid(
        path=Path("area.arl"),
        columns=3,
        rows=2,
        cell_size=0.5,
        clearance=2.0,
        base_position=(0.0, 0.0, 0.0),
        normal=(0.0, 0.0, 1.0),
        abstract_sector_size=16,
        link_room_id=0.25,
        data=array("B", [1, 2, 3, 4, 5, 6]),
        heights=array("h", [-10, 0, 10, 20, 30, 40]),
        room_ids=array("b", [-1, 0, 0, 1, 1, 1]),
        links=array("B", [0, 1, 1, 0, 0, 1]),
        link_ids=None,
        data_count=6,
        height_count=6,
        room_id_count=6,
        link_count=6,
        link_id_count=0,
    )


def test_summary_reports_counts_and_ranges() -> None:
    result = summary(_grid())

    assert result["cells"] == 6
    assert result["counts"]["data"] == 6
    assert result["ranges"]["heights"] == [-10, 40]
    assert result["ranges"]["room_ids"] == [-1, 1]
    assert result["height_scale"] == 16.0
    assert result["matches_cell_count"] == {
        "data": True,
        "heights": True,
        "room_ids": True,
    }


def test_room_histogram_counts_cells() -> None:
    assert room_histogram(_grid()) == {"-1": 1, "0": 2, "1": 3}


def test_sample_returns_requested_cells() -> None:
    result = sample(_grid(), 3)

    assert result["cells"] == [
        {"index": 0, "data": 1, "height": -10, "world_height": -0.625, "room_id": -1},
        {"index": 1, "data": 2, "height": 0, "world_height": 0.0, "room_id": 0},
        {"index": 2, "data": 3, "height": 10, "world_height": 0.625, "room_id": 0},
    ]


def test_world_heights_apply_the_confirmed_scale() -> None:
    heights = _grid().world_heights()

    assert heights is not None
    assert list(heights) == pytest.approx([-0.625, 0.0, 0.625, 1.25, 1.875, 2.5])


def test_non_arl_payload_is_rejected(tmp_path: Path) -> None:
    path = tmp_path / "other.gff"
    path.write_bytes(b"GFF V4.0PC  CIF V0.1" + bytes(16))

    with pytest.raises(NavigationError):
        read_navigation(path)
