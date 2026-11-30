from pathlib import Path

import pytest

from dao_port import runtime as runtime_module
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
