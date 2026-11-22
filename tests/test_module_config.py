from pathlib import Path

from dao_port.gff4 import FieldValue, Struct
from dao_port.module_config import (
    CampaignConfig,
    CampaignVariable,
    RimNode,
    _read_rim_node,
    _read_variable,
    resolve_path_ci,
    summary,
    validate_areas,
    VAR_TYPE_INT,
    VAR_TYPE_STRING,
)


def _field(label: int, value: object) -> FieldValue:
    return FieldValue(label=label, label_tag=None, type=0, type_name="test", is_list=False, value=value)


def _struct(*fields: FieldValue) -> Struct:
    return Struct(template_index=0, label=0, label_tag=None, fields=tuple(fields))


def test_reads_rim_node_tree() -> None:
    leaf = _struct(
        _field(3293, "lak100d\x00"),
        _field(3294, "lak100ar_test\x00"),
        _field(3291, ["lak100d\x00", "al_lak100ar_test\x00"]),
    )
    root = _struct(
        _field(3293, "Single Player\x00"),
        _field(3292, [leaf]),
    )

    node = _read_rim_node(root)

    assert node.tag == "Single Player"
    assert node.area == ""
    assert node.environment is None
    assert node.children[0].area == "lak100ar_test"
    assert node.children[0].environment == "lak100d"
    assert node.children[0].rim == "al_lak100ar_test"
    assert node.children[0].is_area is True


def test_reads_script_variables() -> None:
    integer = _struct(
        _field(17001, "LOG_ACTIVE\x00"),
        _field(17002, 1),
        _field(17003, _struct(_field(0, 1))),
    )
    text = _struct(
        _field(17001, "PARTY_BANTER_DIALOG_FILE\x00"),
        _field(17002, 3),
        _field(17003, _struct(_field(0, "party_ran_banter.dlg\x00"))),
    )

    first = _read_variable(integer)
    second = _read_variable(text)

    assert first == CampaignVariable(name="LOG_ACTIVE", type=VAR_TYPE_INT, value=1)
    assert first.kind == "int"
    assert second == CampaignVariable(
        name="PARTY_BANTER_DIALOG_FILE",
        type=VAR_TYPE_STRING,
        value="party_ran_banter.dlg",
    )
    assert second.kind == "string"


def _config(tmp_path: Path, root: RimNode) -> CampaignConfig:
    return CampaignConfig(
        path=tmp_path / "modules" / "single player" / "singleplayer.cif",
        entry_area="default_start_area",
        entry_area_list="default_start_area",
        entry_script="sp_module",
        entry_client_script="",
        entry_position=None,
        entry_orientation=None,
        display_names={},
        descriptions={},
        packages=(),
        variables=(),
        rim_root=root,
        document=None,  # type: ignore[arg-type]
    )


def test_summary_counts_areas_and_environments(tmp_path: Path) -> None:
    leaf_a = RimNode("a", "area_a", "env_a", "al_area_a", ())
    leaf_b = RimNode("b", "area_b", "env_a", "al_area_b", ())
    group = RimNode("group", "", None, None, (leaf_a, leaf_b))
    config = _config(tmp_path, group)

    result = summary(config)

    assert result["areas"] == 2
    assert result["environments"] == 1
    assert result["layout_rims"] == 2
    assert set(config.area_map()) == {"area_a", "area_b"}


def test_validate_areas_accepts_case_insensitive_paths(tmp_path: Path) -> None:
    env_dir = tmp_path / "packages" / "core" / "env" / "den201d"
    env_dir.mkdir(parents=True)
    (env_dir / "den201d.rim").write_bytes(b"")
    data_dir = tmp_path / "modules" / "single player" / "data"
    data_dir.mkdir(parents=True)
    (data_dir / "al_area.rim").write_bytes(b"")

    node = RimNode("area", "area", "Den201d", "al_area", ())
    config = _config(tmp_path, node)

    result = validate_areas(tmp_path, config)

    assert result["missing_environment"] == []
    assert result["missing_layout"] == []
    assert len(result["case_matches"]) == 1
    assert result["case_matches"][0]["reference"] == "Den201d"


def test_validate_areas_reports_missing_files(tmp_path: Path) -> None:
    node = RimNode("area", "area", "env_missing", "al_missing", ())
    config = _config(tmp_path, node)

    result = validate_areas(tmp_path, config)

    assert result["missing_environment"] == ["env_missing"]
    assert result["missing_layout"] == ["al_missing"]


def test_resolve_path_ci_uses_exact_component_when_present(tmp_path: Path) -> None:
    target = tmp_path / "Exact" / "File.rim"
    target.parent.mkdir()

    assert resolve_path_ci(tmp_path, ["Exact", "File.rim"]) is None
    target.write_bytes(b"")
    assert resolve_path_ci(tmp_path, ["exact", "file.rim"]) == target
