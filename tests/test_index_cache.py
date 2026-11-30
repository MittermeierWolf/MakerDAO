import os
from pathlib import Path

import pytest

from dao_port import index_cache
from dao_port.index_cache import (
    cache_path,
    default_cache_dir,
    installation_fingerprint,
    load_index,
    read_cache,
    write_cache,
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


def _installation(tmp_path: Path) -> Path:
    root = tmp_path / "game"
    _rim(root / "packages/core/data/base.erf", {"sample.gda": b"base", "other.gda": b"other"})
    return root


def _shape(index: dict) -> list[tuple[str, str, int]]:
    return sorted(
        (name, candidate.container, candidate.stored_bytes)
        for name, candidates in index.items()
        for candidate in candidates
    )


def test_default_cache_dir_honours_environment(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("DAO_PORT_CACHE", str(tmp_path / "explicit"))
    assert default_cache_dir() == tmp_path / "explicit"

    monkeypatch.delenv("DAO_PORT_CACHE")
    monkeypatch.setenv("XDG_CACHE_HOME", str(tmp_path / "xdg"))
    assert default_cache_dir() == tmp_path / "xdg" / "dao-port"

    monkeypatch.delenv("XDG_CACHE_HOME")
    assert default_cache_dir() == Path.home() / ".cache" / "dao-port"


def test_fingerprint_changes_when_a_container_changes(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    first = installation_fingerprint(root)

    assert installation_fingerprint(root) == first

    container = root / "packages/core/data/base.erf"
    stat = container.stat()
    container.write_bytes(container.read_bytes() + b"\x00")
    os.utime(container, ns=(stat.st_atime_ns, stat.st_mtime_ns + 1))

    assert installation_fingerprint(root) != first


def test_fingerprint_depends_on_entry_limit(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    assert installation_fingerprint(root, 10_000) != installation_fingerprint(root, 20_000)


def test_load_index_builds_then_reuses_the_cache(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    cache = tmp_path / "cache"

    first, first_source = load_index(root, cache_dir=cache)
    second, second_source = load_index(root, cache_dir=cache)

    assert first_source == "built"
    assert second_source == "cache"
    assert _shape(second) == _shape(first)
    assert list(cache.glob("index-*.json.gz"))


def test_changed_installation_invalidates_the_cache(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    cache = tmp_path / "cache"
    load_index(root, cache_dir=cache)

    _rim(root / "packages/core/patch/data/patch.erf", {"sample.gda": b"patched"})
    index, source = load_index(root, cache_dir=cache)

    assert source == "built"
    containers = {candidate.container for candidate in index["sample.gda"]}
    assert "packages/core/patch/data/patch.erf" in containers


def test_corrupt_cache_falls_back_to_a_rebuild(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    cache = tmp_path / "cache"
    index, _ = load_index(root, cache_dir=cache)
    path = cache_path(cache, installation_fingerprint(root))
    path.write_bytes(b"not a gzip file")

    rebuilt, source = load_index(root, cache_dir=cache)

    assert source == "built"
    assert _shape(rebuilt) == _shape(index)


def test_cache_is_written_outside_the_installation(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    cache = tmp_path / "cache"
    load_index(root, cache_dir=cache)

    written = list(cache.glob("index-*.json.gz"))
    assert len(written) == 1
    assert root not in written[0].parents


def test_use_cache_false_never_writes(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    cache = tmp_path / "cache"

    index, source = load_index(root, use_cache=False, cache_dir=cache)

    assert source == "built"
    assert index
    assert not cache.exists()


def test_write_and_read_roundtrip_preserves_fields(tmp_path: Path) -> None:
    root = _installation(tmp_path)
    index, _ = load_index(root, use_cache=False)
    path = tmp_path / "cache" / "roundtrip.json.gz"

    write_cache(path, index)
    restored = read_cache(path)

    assert _shape(restored) == _shape(index)
    candidate = restored["sample.gda"][0]
    assert candidate.layer == "packages"
    assert candidate.precedence == 100
    assert candidate.version == "V2.0"


def test_prune_keeps_the_newest_caches(tmp_path: Path) -> None:
    cache = tmp_path / "cache"
    cache.mkdir()
    paths = []
    for index in range(5):
        path = cache / f"index-{index:032d}.json.gz"
        path.write_bytes(b"x")
        os.utime(path, ns=(1_000_000_000 + index, 1_000_000_000 + index))
        paths.append(path)

    index_cache._prune(cache)

    remaining = sorted(cache.glob("index-*.json.gz"))
    assert remaining == paths[2:]
    assert all(path.exists() for path in paths[2:])
    assert not any(path.exists() for path in paths[:2])
