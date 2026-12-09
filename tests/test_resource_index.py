from pathlib import Path

from dao_port.resource_index import (
    ResourceCandidate,
    build_index,
    detect_language,
    layer_for,
    resolve_candidates,
    select_for_language,
)


def make_candidate(
    container: str,
    layer: str = "addins",
    precedence: int = 300,
    language: str | None = None,
    enabled: bool | None = None,
    priority: int | None = None,
    content_module: str | None = None,
    extends_module: str | None = None,
) -> ResourceCandidate:
    return ResourceCandidate(
        name="x",
        container=container,
        version="V2.0",
        offset=0,
        stored_bytes=0,
        unpacked_bytes=None,
        layer=layer,
        precedence=precedence,
        content_uid=None,
        manifest_priority=priority,
        content_enabled=enabled,
        language=language,
        content_module=content_module,
        extends_module=extends_module,
    )


def test_language_detection_uses_observed_layout() -> None:
    assert detect_language(Path("Addins/x/module/audio/vo/en-us/a.erf")) == "en-us"
    assert detect_language(Path("packages/core/audio/vo/de-de/a.erf")) == "de-de"
    assert detect_language(Path("packages/core/data/a.erf")) is None


def test_select_for_language_keeps_neutral_and_keeps_requested() -> None:
    candidates = [
        make_candidate("a.erf", language=None),
        make_candidate("b.erf", language="en-us"),
        make_candidate("c.erf", language="de-de"),
    ]
    assert [item.language for item in select_for_language(candidates, "EN-US")] == [None, "en-us"]


def test_resolve_excludes_disabled_content_by_default() -> None:
    candidates = [
        make_candidate("disabled.erf", enabled=False),
        make_candidate("enabled.erf", enabled=True),
    ]
    assert [item.container for item in resolve_candidates(candidates)] == ["enabled.erf"]
    assert len(resolve_candidates(candidates, include_disabled=True)) == 2


def test_resolve_applies_language_and_layer_order() -> None:
    candidates = [
        make_candidate("packages/core/a.erf", layer="packages", precedence=100, language="en-us"),
        make_candidate("Addins/x/a.erf", layer="addins", precedence=300, language="de-de"),
        make_candidate("Addins/y/a.erf", layer="addins", precedence=300, language=None, priority=10),
    ]
    resolved = resolve_candidates(candidates, language="en-us")
    assert [item.container for item in resolved] == [
        "Addins/y/a.erf",
        "packages/core/a.erf",
    ]


def test_resolve_orders_addins_by_manifest_priority() -> None:
    candidates = [
        make_candidate("Addins/low/a.erf", priority=100),
        make_candidate("Addins/high/a.erf", priority=595),
    ]
    resolved = resolve_candidates(candidates)
    assert [item.container for item in resolved] == ["Addins/high/a.erf", "Addins/low/a.erf"]


def test_newest_patch_wins_between_patch_erfs() -> None:
    """Patches are cumulative: patch003 supersedes patch002 supersedes patch001."""

    candidates = [
        make_candidate("packages/core/patch/patch001.erf", layer="packages_patch", precedence=150),
        make_candidate("packages/core/patch/patch003.erf", layer="packages_patch", precedence=150),
        make_candidate("packages/core/patch/patch002.erf", layer="packages_patch", precedence=150),
    ]
    assert resolve_candidates(candidates)[0].container == "packages/core/patch/patch003.erf"


def test_patch_order_is_numeric_not_lexicographic() -> None:
    candidates = [
        make_candidate("modules/single player/patch/patch9.erf", layer="modules_patch", precedence=250),
        make_candidate("modules/single player/patch/patch10.erf", layer="modules_patch", precedence=250),
    ]
    assert resolve_candidates(candidates)[0].container.endswith("patch10.erf")


def test_patches_still_outrank_base_containers() -> None:
    candidates = [
        make_candidate("packages/core/data/2da.erf", layer="packages", precedence=100),
        make_candidate("packages/core/patch/patch000.erf", layer="packages_patch", precedence=150),
    ]
    assert resolve_candidates(candidates)[0].container.endswith("patch000.erf")


def test_layer_precedence_is_explicit() -> None:
    assert layer_for(Path("packages/core/data/a.erf")) == ("packages", 100)
    assert layer_for(Path("modules/single player/data/a.rim")) == ("modules", 200)
    assert layer_for(Path("modules/single player/patch/a.rim")) == ("modules_patch", 250)
    assert layer_for(Path("packages/core/patch/a.erf")) == ("packages_patch", 150)
    assert layer_for(Path("Addins/example/data/a.erf")) == ("addins", 300)
    assert layer_for(Path("override/a.rim")) == ("override", 400)


def test_index_maps_addin_containers_to_their_manifest(tmp_path: Path) -> None:
    manifest_dir = tmp_path / "Addins" / "example"
    manifest_dir.mkdir(parents=True)
    (manifest_dir / "manifest.xml").write_text(
        '<Manifest Type="AddIn"><AddInsList>'
        '<AddInItem UID="DAO_TEST" Name="DAO_TEST" ExtendedModuleUID="Single Player"'
        ' Priority="100" Enabled="1"/>'
        "</AddInsList></Manifest>",
        encoding="utf-8",
    )
    container = manifest_dir / "data" / "one.erf"
    container.parent.mkdir(parents=True)
    name = "only.gda".encode("utf-16le")
    entry = name + bytes(64 - len(name)) + (104).to_bytes(4, "little") + (4).to_bytes(4, "little")
    container.write_bytes(
        "ERF V2.0".encode("utf-16le") + (1).to_bytes(4, "little") + bytes(12) + entry + bytes(4)
    )

    index = build_index(tmp_path)

    (candidate,) = index["only.gda"]
    assert candidate.content_uid == "DAO_TEST"
    assert candidate.content_module == "DAO_TEST"
    assert candidate.extends_module == "Single Player"
    assert candidate.manifest_priority == 100
    assert candidate.content_enabled is True


def test_index_keeps_candidates_and_orders_higher_layer_first(tmp_path: Path) -> None:
    for directory in ("packages/core/data", "Addins/example/data"):
        path = tmp_path / directory / "one.erf"
        path.parent.mkdir(parents=True, exist_ok=True)
        name = "shared.gda".encode("utf-16le")
        entry = name + bytes(64 - len(name)) + (104).to_bytes(4, "little") + (4).to_bytes(4, "little")
        path.write_bytes("ERF V2.0".encode("utf-16le") + (1).to_bytes(4, "little") + bytes(12) + entry + bytes(4))

    index = build_index(tmp_path)

    assert len(index["shared.gda"]) == 2
    assert index["shared.gda"][0].layer == "addins"
    assert index["shared.gda"][0].content_uid is None
