from pathlib import Path

import pytest

from dao_port.resource_index import ResourceCandidate
from dao_port.resource_manager import ResourceManager, ResourceManagerError, addin_of


def make_candidate(
    name: str,
    container: str,
    layer: str = "packages",
    precedence: int = 100,
    language: str | None = None,
    enabled: bool | None = None,
    priority: int | None = None,
    version: str = "V2.0",
) -> ResourceCandidate:
    return ResourceCandidate(
        name=name,
        container=container,
        version=version,
        offset=0,
        stored_bytes=0,
        unpacked_bytes=None,
        layer=layer,
        precedence=precedence,
        content_uid=None,
        manifest_priority=priority,
        content_enabled=enabled,
        language=language,
        content_module=None,
        extends_module=None,
    )


def _rim(path: Path, entries: dict[str, bytes]) -> None:
    names = list(entries)
    table_size = 0x20 + 72 * len(names)
    header = "ERF V2.0".encode("utf-16le")
    header += len(names).to_bytes(4, "little") + (0x20).to_bytes(4, "little") + bytes(8)
    table = b""
    payload = b""
    for name in names:
        data = entries[name]
        table += name.encode("utf-16le").ljust(64, b"\x00")
        table += (table_size + len(payload)).to_bytes(4, "little")
        table += len(data).to_bytes(4, "little")
        payload += data
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + table + payload)


def _manager(tmp_path: Path, candidates: list[ResourceCandidate], **kwargs: object) -> ResourceManager:
    index = {"sample.gda": candidates}
    return ResourceManager(tmp_path, index=index, **kwargs)  # type: ignore[arg-type]


def test_resolution_is_case_insensitive_and_prefers_higher_layer(tmp_path: Path) -> None:
    base = make_candidate("sample.gda", "packages/core/data/base.erf")
    patch = make_candidate(
        "SAMPLE.GDA", "packages/core/patch/data/patch.erf", layer="packages_patch", precedence=150
    )
    manager = _manager(tmp_path, [base, patch])

    resolution = manager.resolve("Sample.GDA")

    assert resolution.winner is not None
    assert resolution.winner.container == "packages/core/patch/data/patch.erf"
    assert [item.container for item in resolution.candidates] == [
        "packages/core/patch/data/patch.erf",
        "packages/core/data/base.erf",
    ]
    assert not resolution.missing


def test_higher_manifest_priority_wins_inside_the_same_layer(tmp_path: Path) -> None:
    low = make_candidate("sample.gda", "packages/a/a.erf", priority=1)
    high = make_candidate("sample.gda", "packages/b/b.erf", priority=9)
    manager = _manager(tmp_path, [low, high])

    assert manager.resolve("sample.gda").winner.container == "packages/b/b.erf"


def test_disabled_candidates_are_dropped_by_default(tmp_path: Path) -> None:
    disabled = make_candidate("sample.gda", "addins/off/data/off.erf", layer="addins", precedence=300, enabled=False)
    enabled = make_candidate("sample.gda", "packages/core/data/base.erf", enabled=True)
    manager = _manager(tmp_path, [disabled, enabled])

    resolution = manager.resolve("sample.gda")

    assert resolution.winner.container == "packages/core/data/base.erf"
    assert [item.container for item in resolution.candidates] == ["packages/core/data/base.erf"]


def test_include_disabled_restores_the_override(tmp_path: Path) -> None:
    disabled = make_candidate("sample.gda", "addins/off/data/off.erf", layer="addins", precedence=300, enabled=False)
    enabled = make_candidate("sample.gda", "packages/core/data/base.erf", enabled=True)
    manager = _manager(tmp_path, [disabled, enabled], include_disabled=True)

    assert manager.resolve("sample.gda").winner.container == "addins/off/data/off.erf"


def test_language_selection_keeps_neutral_and_requested(tmp_path: Path) -> None:
    neutral = make_candidate("sample.gda", "packages/core/data/base.erf")
    english = make_candidate("sample.gda", "packages/core/data/en-us/en.erf", language="en-us")
    german = make_candidate("sample.gda", "packages/core/data/de-de/de.erf", language="de-de")
    manager = _manager(tmp_path, [neutral, english, german], language="EN-US")

    resolution = manager.resolve("sample.gda")

    assert [item.language for item in resolution.candidates] == [None, "en-us"]
    assert resolution.winner is not None
    assert resolution.winner.language in (None, "en-us")


def test_missing_resource_reports_and_raises(tmp_path: Path) -> None:
    manager = _manager(tmp_path, [])

    resolution = manager.resolve("absent.gda")

    assert resolution.missing
    assert resolution.winner is None
    assert resolution.candidates == ()
    with pytest.raises(ResourceManagerError, match="not found"):
        manager.path("absent.gda")
    with pytest.raises(ResourceManagerError, match="not found"):
        manager.read("absent.gda")


def test_ambiguity_is_reported_but_still_resolved(tmp_path: Path) -> None:
    first = make_candidate("sample.gda", "packages/a/a.erf")
    second = make_candidate("sample.gda", "packages/b/b.erf")
    manager = _manager(tmp_path, [first, second])

    resolution = manager.resolve("sample.gda")

    assert resolution.ambiguous
    assert resolution.winner.container == "packages/a/a.erf"


def test_read_returns_the_winning_payload(tmp_path: Path) -> None:
    _rim(tmp_path / "packages/core/data/base.erf", {"sample.gda": b"base"})
    _rim(tmp_path / "packages/core/patch/data/patch.erf", {"sample.gda": b"patch!"})
    base = make_candidate("sample.gda", "packages/core/data/base.erf")
    patch = make_candidate(
        "sample.gda", "packages/core/patch/data/patch.erf", layer="packages_patch", precedence=150
    )
    manager = _manager(tmp_path, [base, patch])

    assert manager.path("sample.gda") == tmp_path / "packages/core/patch/data/patch.erf"
    assert manager.read("sample.gda") == b"patch!"


def test_list_extension_is_sorted_case_insensitive_and_unique(tmp_path: Path) -> None:
    index = {
        "b.rml": [make_candidate("b.rml", "packages/a/a.erf")],
        "A.RML": [make_candidate("A.RML", "packages/b/b.erf")],
        "c.msh": [make_candidate("c.msh", "packages/a/a.erf")],
    }
    manager = ResourceManager(tmp_path, index=index)  # type: ignore[arg-type]

    assert manager.list_extension("rml") == ["A.RML", "b.rml"]
    assert manager.list_extension(".MSH") == ["c.msh"]


def test_addin_of_parses_container_paths() -> None:
    assert addin_of("Addins/dao_prc_gib/module/data/2da.erf") == "dao_prc_gib"
    assert addin_of("Addins\\dao_prc_cp_1\\core\\data\\2da.erf") == "dao_prc_cp_1"
    assert addin_of("packages/core/data/2da.erf") is None
    assert addin_of("Addins") is None


def test_inactive_addins_are_ignored(tmp_path: Path) -> None:
    addin = make_candidate(
        "sample.gda",
        "Addins/dao_prc_gib/module/data/2da.erf",
        layer="addins",
        precedence=300,
        priority=595,
    )
    core = make_candidate("sample.gda", "packages/core/data/base.erf")
    manager = _manager(tmp_path, [addin, core], active_addins=["dao_prc_cp_1"])

    resolution = manager.resolve("sample.gda")

    assert resolution.winner.container == "packages/core/data/base.erf"
    assert resolution.candidates == (core,)
    assert not resolution.ambiguous


def test_active_addin_outranks_core(tmp_path: Path) -> None:
    addin = make_candidate(
        "sample.gda",
        "Addins/dao_prc_gib/module/data/2da.erf",
        layer="addins",
        precedence=300,
        priority=595,
    )
    core = make_candidate("sample.gda", "packages/core/data/base.erf")
    manager = _manager(tmp_path, [addin, core], active_addins=["DAO_PRC_GIB"])

    assert manager.resolve("sample.gda").winner.container == addin.container


def test_readable_candidate_wins_over_opaque_v22_copy(tmp_path: Path) -> None:
    protected = make_candidate(
        "sample.gda",
        "Addins/dao_prc_gib/module/data/2da.erf",
        layer="addins",
        precedence=300,
        version="V2.2",
    )
    readable = make_candidate("sample.gda", "packages/core/data/base.erf")
    manager = _manager(tmp_path, [protected, readable])

    resolution = manager.resolve("sample.gda")

    assert resolution.winner is not None
    assert resolution.winner.container == "packages/core/data/base.erf"
    assert resolution.winner.version == "V2.0"


def test_tie_is_reported_when_layer_and_priority_are_equal(tmp_path: Path) -> None:
    first = make_candidate(
        "sample.gda",
        "Addins/dao_prc_gib/module/data/2da.erf",
        layer="addins",
        precedence=300,
        priority=595,
    )
    second = make_candidate(
        "sample.gda",
        "Addins/dao_prc_str/module/data/2da.erf",
        layer="addins",
        precedence=300,
        priority=595,
    )
    manager = _manager(tmp_path, [first, second])

    resolution = manager.resolve("sample.gda")

    assert resolution.tied
    assert resolution.ambiguous
    assert resolution.winner.container == first.container


def test_no_tie_when_priority_differs(tmp_path: Path) -> None:
    low = make_candidate("sample.gda", "Addins/a/data/2da.erf", layer="addins", precedence=300, priority=100)
    high = make_candidate("sample.gda", "Addins/b/data/2da.erf", layer="addins", precedence=300, priority=595)
    manager = _manager(tmp_path, [low, high])

    resolution = manager.resolve("sample.gda")

    assert not resolution.tied
    assert resolution.ambiguous
    assert resolution.winner.container == high.container


def test_list_extension_respects_active_addins(tmp_path: Path) -> None:
    index = {
        "addin.gda": [make_candidate("addin.gda", "Addins/x/data/2da.erf", layer="addins")],
        "core.gda": [make_candidate("core.gda", "packages/core/data/base.erf")],
    }
    manager = ResourceManager(tmp_path, index=index, active_addins=[])  # type: ignore[arg-type]

    assert manager.list_extension("gda") == ["core.gda"]
