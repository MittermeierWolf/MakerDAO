from pathlib import Path

import pytest

from dao_port import runtime as runtime_module
from dao_port.area_objects import AreaObject, AreaObjects
from dao_port.area_layout import AreaLayout
from dao_port.area_scene import AreaScene
from dao_port.resource_index import ResourceCandidate
from dao_port.runtime import Runtime, RuntimeConfig, RuntimeSetupError
from dao_port.room_layout import RoomLayout


def _layout() -> AreaLayout:
    return AreaLayout(
        path=Path("lak100d.arl"),
        area_id=1,
        area_name="RedCliffe",
        layout_name="Lak100d",
        start_point_name="",
        skydome_model="sb_day",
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


def _scene(environment: str = "lak100d") -> AreaScene:
    return AreaScene(
        environment=environment,
        directory=Path(environment),
        arl_path=Path(f"{environment}.arl"),
        layout=_layout(),
        navigation=None,
        rooms=(),
        collision=None,
    )


def _candidate(name: str, container: str) -> ResourceCandidate:
    return ResourceCandidate(
        name=name,
        container=container,
        version="V2.0",
        offset=0,
        stored_bytes=0,
        unpacked_bytes=None,
        layer="packages",
        precedence=100,
        content_uid=None,
        manifest_priority=None,
        content_enabled=None,
        language=None,
        content_module=None,
        extends_module=None,
    )


def test_missing_root_is_rejected(tmp_path: Path) -> None:
    with pytest.raises(RuntimeSetupError, match="not found"):
        Runtime(RuntimeConfig(root=tmp_path / "absent"))


def test_root_is_resolved_and_config_is_kept(tmp_path: Path) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path, language="EN-US", addins=("dao_prc_cp_1",)))

    assert runtime.config.root == tmp_path.resolve()
    assert runtime.config.language == "EN-US"
    assert runtime.config.addins == ("dao_prc_cp_1",)
    assert runtime.describe()["index_names"] is None


def test_index_is_built_lazily_and_reused(tmp_path: Path) -> None:
    index = {"sample.gda": [_candidate("sample.gda", "packages/core/data/base.erf")]}
    runtime = Runtime(RuntimeConfig(root=tmp_path), _index=index)

    resources = runtime.resources

    assert resources.index["sample.gda"]
    assert runtime.describe()["index_names"] == 1
    assert "index" in runtime.timings
    assert runtime.resources is resources


def test_load_area_without_collision_skips_the_index(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    captured: dict[str, object] = {}

    def fake_load_area_scene(target: str, **kwargs: object) -> AreaScene:
        captured.update(kwargs)
        captured["target"] = target
        return _scene()

    monkeypatch.setattr(runtime_module, "load_area_scene", fake_load_area_scene)
    runtime = Runtime(RuntimeConfig(root=tmp_path))

    scene = runtime.load_area("lak100d", include_collision=False)

    assert scene.environment == "lak100d"
    assert captured["index"] is None
    assert runtime.describe()["index_names"] is None
    assert "area" in runtime.timings


def test_load_area_with_collision_passes_the_index(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    index = {"sample.gda": [_candidate("sample.gda", "packages/core/data/base.erf")]}
    captured: dict[str, object] = {}

    def fake_load_area_scene(target: str, **kwargs: object) -> AreaScene:
        captured.update(kwargs)
        return _scene()

    monkeypatch.setattr(runtime_module, "load_area_scene", fake_load_area_scene)
    runtime = Runtime(RuntimeConfig(root=tmp_path), _index=index)

    runtime.load_area("lak100d")

    assert captured["index"] is runtime.resources.index
    assert captured["root"] == tmp_path.resolve()
    assert captured["max_triangles"] == 4_000_000


def test_load_area_logs_a_summary(tmp_path: Path, monkeypatch: pytest.MonkeyPatch, caplog: pytest.LogCaptureFixture) -> None:
    def fake_load_area_scene(target: str, **kwargs: object) -> AreaScene:
        return _scene("den510c")

    monkeypatch.setattr(runtime_module, "load_area_scene", fake_load_area_scene)
    runtime = Runtime(RuntimeConfig(root=tmp_path))

    with caplog.at_level("INFO", logger="dao_port.runtime"):
        runtime.load_area("den510c", include_collision=False)

    messages = [record.getMessage() for record in caplog.records]
    assert any("area den510c ready" in message for message in messages)
    assert any("no navigation" in message and "no collision" in message for message in messages)


def _campaign(tmp_path: Path) -> object:
    from dao_port.module_config import CampaignConfig, RimNode

    leaf = RimNode(
        tag="Area",
        area="arl100ar_redcliffe_village",
        environment="lak100d",
        rim="al_arl01al_redcliffe_villag",
        children=(),
    )
    root = RimNode(tag="Root", area="", environment=None, rim=None, children=(leaf,))
    return CampaignConfig(
        path=tmp_path / "singleplayer.cif",
        entry_area="arl100ar_redcliffe_village",
        entry_area_list="",
        entry_script="",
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


def _environment(tmp_path: Path, name: str = "lak100d") -> Path:
    directory = tmp_path / "packages" / "core" / "env" / name
    directory.mkdir(parents=True)
    (directory / f"{name}.rim").write_bytes(b"")
    (directory.parent / f"{name}.arl").write_bytes(b"")
    return directory


def test_load_campaign_records_timings(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(runtime_module, "read_campaign", lambda path: _campaign(tmp_path))
    config = tmp_path / "modules" / "single player" / "singleplayer.cif"
    config.parent.mkdir(parents=True)
    config.write_bytes(b"")
    runtime = Runtime(RuntimeConfig(root=tmp_path))

    campaign = runtime.load_campaign()

    assert campaign is runtime.campaign
    assert runtime.describe()["campaign"]["areas"] == 1
    assert "campaign" in runtime.timings


def test_load_campaign_rejects_a_missing_config(tmp_path: Path) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path))

    with pytest.raises(RuntimeSetupError, match="campaign config not found"):
        runtime.load_campaign()


def test_area_environment_resolves_the_environment_directory(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    directory = _environment(tmp_path)
    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)

    assert runtime.area_environment("arl100ar_redcliffe_village") == directory


def test_area_environment_requires_a_campaign(tmp_path: Path) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path))

    with pytest.raises(RuntimeSetupError, match="load a campaign"):
        runtime.area_environment("arl100ar_redcliffe_village")


def test_area_environment_rejects_an_unknown_area(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)

    with pytest.raises(RuntimeSetupError, match="not present in the campaign"):
        runtime.area_environment("unknown_area")


def test_area_environment_rejects_a_missing_environment(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)

    with pytest.raises(RuntimeSetupError, match="environment not found"):
        runtime.area_environment("arl100ar_redcliffe_village")


def test_load_area_by_name_uses_the_mapped_directory(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    directory = _environment(tmp_path)
    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)
    captured: dict[str, object] = {}

    def fake_load_area(target: object, **kwargs: object) -> AreaScene:
        captured["target"] = target
        return _scene()

    monkeypatch.setattr(runtime, "load_area", fake_load_area)

    scene = runtime.load_area_by_name("arl100ar_redcliffe_village")

    assert captured["target"] == directory
    assert scene.environment == "lak100d"


def test_load_area_objects_reads_the_layout_rim(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    from types import SimpleNamespace

    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)
    layout = tmp_path / "data" / "al_arl01al_redcliffe_villag.rim"
    layout.parent.mkdir(parents=True)
    layout.write_bytes(b"")
    captured: dict[str, object] = {}

    def fake_read(container: object, entry: str) -> object:
        captured["container"] = container
        captured["entry"] = entry
        return SimpleNamespace(objects=(), counts={"creature": 0})

    monkeypatch.setattr(runtime_module, "read_area_objects_from_rim", fake_read)

    runtime.load_area_objects("arl100ar_redcliffe_village")

    assert captured["container"] == layout
    assert captured["entry"] == "arl100ar_redcliffe_village.are"
    assert "objects" in runtime.timings


def test_runtime_resolves_templates_with_the_shared_resource_manager(tmp_path: Path) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path), _index={})
    area = AreaObjects(
        path=None,
        tag=None,
        layout=None,
        music_preset=None,
        reverb_preset=None,
        no_teleport=None,
        north=None,
        objects=(
            AreaObject("waypoint", "not_supported_here", None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)),
        ),
    )

    result = runtime.load_area_object_templates(area)

    assert result.bindings[0].status == "unsupported_kind"
    assert runtime.describe()["index_names"] == 0
    assert "templates" in runtime.timings


def test_load_area_objects_rejects_a_missing_layout_rim(tmp_path: Path) -> None:
    runtime = Runtime(RuntimeConfig(root=tmp_path))
    runtime.campaign = _campaign(tmp_path)

    with pytest.raises(RuntimeSetupError, match="no layout RIM"):
        runtime.load_area_objects("arl100ar_redcliffe_village")


def test_objects_flag_requires_a_campaign() -> None:
    with pytest.raises(SystemExit):
        runtime_module.main(["root", "--objects"])
