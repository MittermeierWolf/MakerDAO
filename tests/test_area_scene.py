from array import array
from pathlib import Path

import pytest

from dao_port.area_layout import AreaLayout
from dao_port.area_scene import AreaScene, AreaSceneError, resolve_environment, to_dict
from dao_port.navigation import NavigationGrid
from dao_port.room_layout import RoomLayout


def _layout() -> AreaLayout:
    return AreaLayout(
        path=Path("lak100d.arl"),
        area_id=1,
        area_name="RedCliffe",
        layout_name="al_arl01al_redcliffe_villag",
        start_point_name="start",
        skydome_model="",
        global_wind="",
        center=None,
        minimap_lower_left=None,
        minimap_upper_right=None,
        cutoff_height=None,
        cutoff_enabled=None,
        rooms=(),
        navigation=None,
        chunk=None,
        light_subset_entries=None,
    )


def _navigation() -> NavigationGrid:
    return NavigationGrid(
        path=Path("lak100d.arl"),
        columns=4,
        rows=2,
        cell_size=0.5,
        clearance=1.0,
        base_position=(1.0, 2.0, 3.0),
        normal=(0.0, 0.0, 1.0),
        abstract_sector_size=16,
        link_room_id=None,
        data=array("i", [1] * 8),
        heights=array("h", [0] * 8),
        room_ids=array("h", [0] * 8),
        links=None,
        link_ids=None,
        data_count=8,
        height_count=8,
        room_id_count=8,
        link_count=0,
        link_id_count=0,
    )


def _room() -> RoomLayout:
    return RoomLayout(
        container=Path("lak100d.rim"),
        entry="lak100d_0_0_0.rml",
        position=(1.0, 2.0, 3.0),
        orientation=(0.0, 0.0, 0.0, 1.0),
        models=(),
        fog=None,  # type: ignore[arg-type]
        scatter_prototype="",
        scatter_msi_data="",
    )


def test_resolve_environment_name_directory_arl_and_opf(tmp_path: Path) -> None:
    root = tmp_path / "root"
    directory = root / "packages" / "core" / "env" / "lak100d"
    directory.mkdir(parents=True)
    (directory / "lak100d.rim").write_bytes(b"")
    (directory.parent / "lak100d.arl").write_bytes(b"")
    (directory.parent / "lak100d.opf").write_bytes(b"")

    assert resolve_environment("lak100d", root) == (directory, directory.parent / "lak100d.arl")
    assert resolve_environment(directory) == (directory, directory.parent / "lak100d.arl")
    assert resolve_environment(directory.parent / "lak100d.arl") == (
        directory,
        directory.parent / "lak100d.arl",
    )
    assert resolve_environment(directory.parent / "lak100d.opf") == (
        directory,
        directory.parent / "lak100d.arl",
    )


def test_resolve_environment_name_requires_root() -> None:
    with pytest.raises(AreaSceneError):
        resolve_environment("lak100d")


def test_resolve_environment_rejects_unknown_file(tmp_path: Path) -> None:
    with pytest.raises(AreaSceneError):
        resolve_environment(tmp_path / "area.txt")


def test_to_dict_reports_scene_without_collision() -> None:
    scene = AreaScene(
        environment="lak100d",
        directory=Path("lak100d"),
        arl_path=Path("lak100d.arl"),
        layout=_layout(),
        navigation=_navigation(),
        rooms=(_room(),),
        collision=None,
    )
    payload = to_dict(scene)

    assert payload["environment"] == "lak100d"
    assert payload["area"] == "RedCliffe"
    assert payload["rooms"] == 1
    assert payload["model_instances"] == 0
    assert payload["navigation"]["cells"] == 8
    assert payload["navigation"]["base_position"] == [1.0, 2.0, 3.0]
    assert payload["collision"] is None


def test_to_dict_includes_room_list_on_request() -> None:
    scene = AreaScene(
        environment="lak100d",
        directory=Path("lak100d"),
        arl_path=Path("lak100d.arl"),
        layout=_layout(),
        navigation=None,
        rooms=(_room(),),
        collision=None,
    )
    payload = to_dict(scene, include_rooms=True)

    assert payload["navigation"] is None
    assert payload["room_list"][0]["entry"] == "lak100d_0_0_0.rml"
    assert payload["room_list"][0]["position"] == [1.0, 2.0, 3.0]
