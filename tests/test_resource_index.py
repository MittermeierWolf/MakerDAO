from pathlib import Path

from dao_port.resource_index import (
    ResourceCandidate,
    build_index,
    detect_language,
    layer_for,
    select_for_language,
)


def test_language_detection_uses_observed_layout() -> None:
    assert detect_language(Path("Addins/x/module/audio/vo/en-us/a.erf")) == "en-us"
    assert detect_language(Path("packages/core/audio/vo/de-de/a.erf")) == "de-de"
    assert detect_language(Path("packages/core/data/a.erf")) is None


def test_select_for_language_keeps_neutral_and_keeps_requested() -> None:
    def candidate(name: str, language: str | None) -> ResourceCandidate:
        return ResourceCandidate(
            name=name,
            container=f"{language}/a.erf",
            version="V2.0",
            offset=0,
            stored_bytes=0,
            unpacked_bytes=None,
            layer="addins",
            precedence=300,
            content_uid=None,
            manifest_priority=None,
            content_enabled=None,
            language=language,
        )

    candidates = [candidate("x", None), candidate("x", "en-us"), candidate("x", "de-de")]
    assert [item.language for item in select_for_language(candidates, "EN-US")] == [None, "en-us"]


def test_layer_precedence_is_explicit() -> None:
    assert layer_for(Path("packages/core/data/a.erf")) == ("packages", 100)
    assert layer_for(Path("modules/single player/data/a.rim")) == ("modules", 200)
    assert layer_for(Path("modules/single player/patch/a.rim")) == ("modules_patch", 250)
    assert layer_for(Path("packages/core/patch/a.erf")) == ("packages_patch", 150)
    assert layer_for(Path("Addins/example/data/a.erf")) == ("addins", 300)
    assert layer_for(Path("override/a.rim")) == ("override", 400)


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
