from pathlib import Path

from dao_port.area_resources import (
    classify_environment,
    summarize_campaign,
)
from dao_port.module_config import CampaignConfig, RimNode


def _rim(path: Path, names: list[str]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    entries = b""
    for name in names:
        encoded = name.encode("utf-16le")
        entries += encoded.ljust(64, b"\x00")
        entries += (0).to_bytes(4, "little") + (0).to_bytes(4, "little")
    header = "ERF V2.0".encode("utf-16le")
    header += (len(names)).to_bytes(4, "little") + (0x20).to_bytes(4, "little") + bytes(8)
    path.write_bytes(header + entries)


def _config(tmp_path: Path, root: RimNode) -> CampaignConfig:
    return CampaignConfig(
        path=tmp_path / "modules" / "single player" / "singleplayer.cif",
        entry_area="",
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


def test_classify_environment_separates_rooms_gpu_and_orphans(tmp_path: Path) -> None:
    directory = tmp_path / "env"
    directory.mkdir()
    for name in (
        "env.rim",
        "env.gpu.rim",
        "env_0_1_0.rim",
        "env_0_1_0.gpu.rim",
        "env_0_2_0.gpu.rim",
        "env_1_1_0.rim",
        "env.arl",
        "env.opf",
    ):
        (directory / name).write_bytes(b"")

    result = classify_environment(directory, "env")

    assert result.main_rim == "env.rim"
    assert result.main_gpu_rim == "env.gpu.rim"
    assert result.room_rims == ("env_0_1_0.rim", "env_1_1_0.rim")
    assert result.room_gpu_rims == ("env_0_1_0.gpu.rim", "env_0_2_0.gpu.rim")
    assert result.orphan_gpu_rims == ("env_0_2_0.gpu.rim",)
    assert set(result.other) == {"env.arl", "env.opf"}


def test_summarize_campaign_caches_shared_environment(tmp_path: Path) -> None:
    env_dir = tmp_path / "packages" / "core" / "env" / "env_a"
    _rim(env_dir / "env_a.rim", ["env.utc", "env.utp"])
    (env_dir / "env_a_0_1_0.rim").write_bytes(b"")
    (env_dir / "env_a_0_1_0.gpu.rim").write_bytes(b"")
    data_dir = tmp_path / "modules" / "single player" / "data"
    _rim(data_dir / "al_a.rim", ["layout.utc"])
    _rim(data_dir / "al_b.rim", ["layout.utc", "extra.dlg"])

    leaf_a = RimNode("a", "area_a", "env_a", "al_a", ())
    leaf_b = RimNode("b", "area_b", "env_a", "al_b", ())
    config = _config(tmp_path, RimNode("root", "", None, None, (leaf_a, leaf_b)))

    result = summarize_campaign(tmp_path, config)

    assert result.areas == 2
    assert result.environments == 1
    assert result.layouts == 2
    assert result.environment_entries == 2
    assert result.layout_entries == 3
    assert result.unique_resources == 4
    assert result.missing_environment == ()
    assert result.missing_layout == ()
    assert result.room_variants == 1
    assert result.gpu_variants == 1
    assert result.orphan_gpu_variants == 0
    assert dict(result.environment_suffixes) == {"utc": 1, "utp": 1}
    assert dict(result.layout_suffixes) == {"dlg": 1, "utc": 2}


def test_summarize_campaign_reports_missing_files(tmp_path: Path) -> None:
    leaf = RimNode("a", "area_a", "env_missing", "al_missing", ())
    config = _config(tmp_path, leaf)

    result = summarize_campaign(tmp_path, config)

    assert result.missing_environment == ("env_missing",)
    assert result.missing_layout == ("al_missing",)
