from array import array
from pathlib import Path

import pytest

from dao_port import area_collision
from dao_port.area_collision import (
    MODEL_GROUP,
    AreaCollision,
    AreaCollisionError,
    ModelInstance,
    _environment_paths,
    build_phy_index,
    merge_collision,
    to_dict,
)
from dao_port.collision_scene import TriangleSoup
from dao_port.model_collision import ModelCollision, WorldMesh, WorldPrimitive


def _soup(offset: float, groups=(5, 5)) -> TriangleSoup:
    return TriangleSoup(
        vertices=array("f", [offset, 0.0, 0.0, offset + 1.0, 0.0, 0.0, offset, 1.0, 0.0]),
        triangles=array("i", [0, 1, 2]),
        groups=array("i", list(groups)),
        bounds_min=(offset, 0.0, 0.0),
        bounds_max=(offset + 1.0, 1.0, 0.0),
    )


def _collision(name: str, offset: float) -> ModelCollision:
    return ModelCollision(
        model=name,
        entry=f"{name}.phy",
        pose=(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, offset, 0.0, 0.0),
        meshes=(
            WorldMesh(
                vertices=array("f", [offset, 0.0, 0.0, offset + 1.0, 0.0, 0.0, offset, 1.0, 0.0]),
                triangles=array("I", [0, 1, 2]),
                flags=8,
            ),
        ),
        primitives=(),
        bounds_min=(offset, 0.0, 0.0),
        bounds_max=(offset + 1.0, 1.0, 0.0),
    )


def _instance(name: str, offset: float) -> ModelInstance:
    return ModelInstance(
        room="room.rml",
        model=name,
        entry=f"{name}.phy",
        container="room.rim",
        collision=_collision(name, offset),
    )


def test_merge_collision_offsets_indices_and_marks_model_groups() -> None:
    static = _soup(10.0, groups=(5,))
    merged = merge_collision(static, (_instance("prop_0", 20.0),))

    assert merged.triangle_count == 2
    assert list(merged.triangles) == [0, 1, 2, 3, 4, 5]
    assert list(merged.groups) == [5, MODEL_GROUP]
    assert list(merged.vertices[0:3]) == [10.0, 0.0, 0.0]
    assert list(merged.vertices[9:12]) == [20.0, 0.0, 0.0]


def test_merge_collision_union_bounds_and_empty_sources() -> None:
    merged = merge_collision(_soup(10.0), (_instance("prop_0", 20.0),))
    assert merged.bounds_min == (10.0, 0.0, 0.0)
    assert merged.bounds_max == (21.0, 1.0, 0.0)

    empty = merge_collision(None, ())
    assert empty.triangle_count == 0
    assert empty.bounds_min is None and empty.bounds_max is None


def test_merge_collision_enforces_triangle_limit() -> None:
    with pytest.raises(AreaCollisionError):
        merge_collision(_soup(0.0), (_instance("prop_0", 20.0),), max_triangles=1)


def test_build_phy_index_is_case_insensitive_and_first_wins(monkeypatch) -> None:
    calls: list[Path] = []

    def fake_list(container):
        calls.append(container)
        if container.name == "a.rim":
            return ["Prop_0.PHY", "shared.phy"]
        return ["shared.phy", "other.phy"]

    monkeypatch.setattr(area_collision, "list_phy_entries", fake_list)
    index = build_phy_index([Path("a.rim"), Path("b.rim")])

    assert index["prop_0.phy"] == (Path("a.rim"), "Prop_0.PHY")
    assert index["shared.phy"] == (Path("a.rim"), "shared.phy")
    assert index["other.phy"] == (Path("b.rim"), "other.phy")
    assert calls == [Path("a.rim"), Path("b.rim")]


def test_build_phy_index_skips_unreadable_container(monkeypatch) -> None:
    def fake_list(container):
        if container.name == "bad.rim":
            raise OSError("broken")
        return ["ok.phy"]

    monkeypatch.setattr(area_collision, "list_phy_entries", fake_list)
    index = build_phy_index([Path("bad.rim"), Path("good.rim")])
    assert index == {"ok.phy": (Path("good.rim"), "ok.phy")}


def test_environment_paths_from_directory_arl_and_opf(tmp_path: Path) -> None:
    directory = tmp_path / "lak100d"
    directory.mkdir()
    (directory / "lak100d.rim").write_bytes(b"")
    (tmp_path / "lak100d.opf").write_bytes(b"")
    (tmp_path / "lak100d.arl").write_bytes(b"")

    resolved = _environment_paths(directory)
    assert resolved == (directory, directory / "lak100d.rim", tmp_path / "lak100d.opf", tmp_path / "lak100d.arl")

    resolved = _environment_paths(tmp_path / "lak100d.arl")
    assert resolved[0] == directory and resolved[1] == directory / "lak100d.rim"

    resolved = _environment_paths(tmp_path / "lak100d.opf")
    assert resolved[0] == directory and resolved[2] == tmp_path / "lak100d.opf"


def test_environment_paths_rejects_unknown_file(tmp_path: Path) -> None:
    with pytest.raises(AreaCollisionError):
        _environment_paths(tmp_path / "area.txt")


def test_to_dict_reports_static_and_model_counts() -> None:
    collision = AreaCollision(
        environment="lak100d",
        area="Redcliffe Village",
        static=_soup(0.0, groups=(5, 5)),
        static_path="lak100d.opf",
        models=(_instance("prop_0", 20.0),),
        missing=("prop_1",),
        soup=merge_collision(_soup(0.0, groups=(5, 5)), (_instance("prop_0", 20.0),)),
    )
    payload = to_dict(collision)

    assert payload["static_triangles"] == 1
    assert payload["model_instances"] == 1
    assert payload["model_triangles"] == 1
    assert payload["triangles"] == 2
    assert payload["missing"] == ["prop_1"]
    assert payload["models"][0]["model"] == "prop_0"


def test_place_model_primitive_counts_in_area() -> None:
    primitive = WorldPrimitive(
        kind="box",
        pose=(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0),
        radius=None,
        height=None,
        dimensions=(1.0, 2.0, 3.0),
    )
    collision = ModelCollision(
        model="prop_0",
        entry="prop_0.phy",
        pose=(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0),
        meshes=(),
        primitives=(primitive,),
        bounds_min=None,
        bounds_max=None,
    )
    area = AreaCollision(
        environment="env",
        area=None,
        static=None,
        static_path=None,
        models=(ModelInstance("room.rml", "prop_0", "prop_0.phy", "room.rim", collision),),
        missing=(),
        soup=merge_collision(None, ()),
    )
    assert area.primitive_count == 1
    assert area.vertices == 0
