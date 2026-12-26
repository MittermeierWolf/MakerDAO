from pathlib import Path

from dao_port.content_catalog import load_catalog


def write_manifest(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


def test_catalog_reads_addins_and_offers(tmp_path: Path) -> None:
    write_manifest(
        tmp_path / "Addins" / "base" / "manifest.xml",
        """<?xml version="1.0"?>
        <Manifest Type="AddIn"><AddInsList>
          <AddInItem UID="BASE" Name="Base" Priority="100" Enabled="1" State="2" BioWare="1">
            <Title DefaultText="Base content" />
            <Description DefaultText="Fallback"><en-us><![CDATA[English description]]></en-us></Description>
            <Publisher DefaultText="Electronic Arts" />
            <ReleaseDate>03/11/2009</ReleaseDate>
            <Size>330</Size>
            <Version>1.0</Version>
            <GameVersion>1.03</GameVersion>
            <Image>example_module</Image>
          </AddInItem>
        </AddInsList></Manifest>""",
    )
    write_manifest(
        tmp_path / "Offers" / "dlc" / "manifest.xml",
        """<?xml version="1.0"?>
        <Manifest Type="Offer"><OfferList>
          <OfferItem UID="DLC" Name="DLC" ExtendedModuleUID="BASE" Priority="200" Presentation="4" />
        </OfferList></Manifest>""",
    )

    catalog = load_catalog(tmp_path)

    assert len(catalog.items) == 2
    assert {item.kind for item in catalog.items} == {"addin", "offer"}
    assert [item.uid for item in catalog.dependency_order()] == ["BASE", "DLC"]
    assert catalog.items[0].title == "Base content"
    assert catalog.items[0].description == "English description"
    assert catalog.items[0].publisher == "Electronic Arts"
    assert catalog.items[0].release_date == "03/11/2009"
    assert catalog.items[0].file_size == "330"
    assert catalog.items[0].version == "1.0"
    assert catalog.items[0].game_version == "1.03"
    assert catalog.items[0].image == "example_module"
    assert [item.uid for item in catalog.dependency_order(enabled_only=True)] == ["BASE"]


def test_unknown_dependency_is_diagnostic(tmp_path: Path) -> None:
    write_manifest(
        tmp_path / "Addins" / "dlc" / "manifest.xml",
        "<Manifest Type='AddIn'><AddInItem UID='DLC' ExtendedModuleUID='MISSING' Enabled='1' /></Manifest>",
    )

    catalog = load_catalog(tmp_path)

    assert any("unknown module dependency" in item.message for item in catalog.diagnostics)


def test_disabled_item_is_not_in_default_order(tmp_path: Path) -> None:
    write_manifest(
        tmp_path / "Addins" / "disabled" / "manifest.xml",
        "<Manifest Type='AddIn'><AddInItem UID='DISABLED' Enabled='0' /></Manifest>",
    )

    catalog = load_catalog(tmp_path)

    assert catalog.enabled_items() == []
    assert [item.uid for item in catalog.dependency_order()] == ["DISABLED"]
    assert catalog.dependency_order(enabled_only=True) == []
