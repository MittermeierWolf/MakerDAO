from pathlib import Path

from dao_port.module_config import CampaignConfig
from dao_port.talk_table import MISSING_STRING_REF, TalkEntry, TalkTable
from dao_port.talk_table_set import TalkTableSet, select_talk_table_paths


def _campaign(path: Path, packages: tuple[str, ...] = ()) -> CampaignConfig:
    return CampaignConfig(
        path=path,
        entry_area="",
        entry_area_list="",
        entry_script="",
        entry_client_script="",
        entry_position=None,
        entry_orientation=None,
        display_names={},
        descriptions={},
        packages=packages,
        variables=(),
        rim_root=None,
        document=None,  # type: ignore[arg-type]
    )


def test_resolution_merges_equal_text_and_exposes_f_variant() -> None:
    base = (
        TalkTable(Path("core_en-us.tlk"), (TalkEntry(1, "same"), TalkEntry(2, "base"))),
        TalkTable(Path("module_en-us.tlk"), (TalkEntry(1, "same"),)),
    )
    female = (TalkTable(Path("module_en-us_f.tlk"), (TalkEntry(2, "female"),)),)
    tables = TalkTableSet.from_tables(base, female, language="en-us")

    common = tables.resolve(1)
    variant = tables.resolve(2)

    assert common.status == "resolved"
    assert common.base_text == "same"
    assert common.base_sources == ("core_en-us.tlk", "module_en-us.tlk")
    assert common.f_variant_text is None
    assert variant.status == "f_variant_available"
    assert variant.base_text == "base"
    assert variant.f_variant_text == "female"


def test_resolution_reports_conflicts_missing_and_sentinel() -> None:
    base = (
        TalkTable(Path("a.tlk"), (TalkEntry(10, "first"), TalkEntry(20, ""))),
        TalkTable(Path("b.tlk"), (TalkEntry(10, "different"),)),
    )
    tables = TalkTableSet.from_tables(base, language="en-us")

    assert tables.resolve(10).status == "conflict"
    assert tables.resolve(10).base_text is None
    assert tables.resolve(20).status == "resolved"
    assert tables.resolve(20).base_text == ""
    assert tables.resolve(99).status == "not_found"
    assert tables.resolve(MISSING_STRING_REF).status == "no_string_ref"


def test_selects_module_packages_enabled_addins_and_explicit_offers(tmp_path: Path) -> None:
    folders = [
        tmp_path / "packages/core/data/talktables",
        tmp_path / "packages/core_ep1/data/talktables",
        tmp_path / "modules/selected/data/talktables",
        tmp_path / "Addins/enabled/core/data/talktables",
        tmp_path / "Addins/enabled/module/data/talktables",
        tmp_path / "Addins/disabled/core/data/talktables",
        tmp_path / "Addins/disabled/module/data/talktables",
        tmp_path / "Offers/bonus/module/data/talktables",
    ]
    for folder in folders:
        folder.mkdir(parents=True)
    for folder in folders:
        (folder / "table_en-us.tlk").write_bytes(b"")
        (folder / "table_en-us_f.tlk").write_bytes(b"")

    (tmp_path / "Addins/enabled/manifest.xml").write_text(
        '<Manifest><AddInItem UID="ENABLED" Enabled="1" /></Manifest>'
    )
    (tmp_path / "Addins/disabled/manifest.xml").write_text(
        '<Manifest><AddInItem UID="DISABLED" Enabled="0" /></Manifest>'
    )
    (tmp_path / "Offers/bonus/manifest.xml").write_text(
        '<Manifest Type="Offer"><OfferItem UID="BONUS" /></Manifest>'
    )
    campaign = _campaign(tmp_path / "modules/selected/module.cif", ("core_ep1",))

    selected = select_talk_table_paths(tmp_path, campaign, "EN-US")

    selected_dirs = {path.parent.parent.relative_to(tmp_path).as_posix() for path in selected.base}
    assert "packages/core/data" in selected_dirs
    assert "packages/core_ep1/data" in selected_dirs
    assert "modules/selected/data" in selected_dirs
    assert "Addins/enabled/core/data" in selected_dirs
    assert "Addins/enabled/module/data" in selected_dirs
    assert "Addins/disabled/core/data" not in selected_dirs
    assert not any("Offers/bonus" in path.as_posix() for path in selected.base)
    assert len(selected.base) == 5
    assert len(selected.f_variant) == 5

    with_offer = select_talk_table_paths(
        tmp_path, campaign, "en-us", active_offers=("bonus",)
    )
    assert any("Offers/bonus/module/data/talktables" in path.as_posix() for path in with_offer.base)

    with_disabled = select_talk_table_paths(
        tmp_path, campaign, "en-us", include_disabled=True
    )
    assert any("Addins/disabled/core/data/talktables" in path.as_posix() for path in with_disabled.base)
