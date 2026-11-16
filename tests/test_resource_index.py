from pathlib import Path

from dao_port.resource_index import build_index, layer_for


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
