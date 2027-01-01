"""Persist the metadata-only resource index outside the installation.

Building the index reads the entry table of every ERF/RIM: 10.506 containers
and 309.667 entries, about 22 seconds on the reference installation. The result
is a pure function of the container headers and of the content manifests, so it
can be cached on disk and invalidated by a fingerprint of the installation.

The cache lives in the user's cache directory (``$DAO_PORT_CACHE``,
``$XDG_CACHE_HOME/dao-port`` or ``~/.cache/dao-port``), never inside the game
installation. Writes are atomic: a temporary file is renamed into place.

The format is gzip-compressed JSON with an interned container table and one row
per candidate. It is data only; no executable content is stored.
"""

from __future__ import annotations

import gzip
import hashlib
import json
import logging
import os
import tempfile
from pathlib import Path
from time import perf_counter

from .resource_index import ResourceCandidate, build_index

logger = logging.getLogger(__name__)

CACHE_VERSION = 2
CACHE_PREFIX = "index-"
CACHE_SUFFIX = ".json.gz"
KEEP_CACHES = 3


class IndexCacheError(ValueError):
    """Raised when a cached index cannot be decoded."""


def default_cache_dir() -> Path:
    override = os.environ.get("DAO_PORT_CACHE")
    if override:
        return Path(override).expanduser()
    base = os.environ.get("XDG_CACHE_HOME")
    root = Path(base).expanduser() if base else Path.home() / ".cache"
    return root / "dao-port"


def installation_fingerprint(root: str | Path, max_entries: int = 100_000) -> str:
    """Hash every file name, size and modification time under ``root``.

    The index depends on the container headers and on the content manifests, so
    any added, removed or rewritten file invalidates the cache. Walking 18.448
    files takes a fraction of a second on the reference installation.
    """

    root_path = Path(root).expanduser().resolve()
    digest = hashlib.sha256()
    digest.update(f"v{CACHE_VERSION}:entries={max_entries}\0".encode())
    for directory, _, files in os.walk(root_path):
        for name in sorted(files):
            path = Path(directory) / name
            try:
                stat = path.stat()
            except OSError:
                continue
            relative = path.relative_to(root_path).as_posix()
            digest.update(f"{relative}\0{stat.st_size}\0{stat.st_mtime_ns}\n".encode())
    return digest.hexdigest()


def cache_path(cache_dir: Path, fingerprint: str) -> Path:
    return cache_dir / f"{CACHE_PREFIX}{fingerprint[:32]}{CACHE_SUFFIX}"


def _encode(index: dict[str, list[ResourceCandidate]]) -> dict[str, object]:
    containers: dict[str, int] = {}
    names: list[str] = []
    rows: list[list[object]] = []
    for name, candidates in index.items():
        for candidate in candidates:
            slot = containers.get(candidate.container)
            if slot is None:
                slot = len(names)
                containers[candidate.container] = slot
                names.append(candidate.container)
            rows.append(
                [
                    name,
                    slot,
                    candidate.version,
                    candidate.offset,
                    candidate.stored_bytes,
                    candidate.unpacked_bytes,
                    candidate.layer,
                    candidate.precedence,
                    candidate.content_uid,
                    candidate.manifest_priority,
                    candidate.content_enabled,
                    candidate.language,
                    candidate.content_module,
                    candidate.extends_module,
                    candidate.mod_priority,
                    candidate.loose,
                ]
            )
    return {"version": CACHE_VERSION, "containers": names, "rows": rows}


def _decode(payload: dict[str, object]) -> dict[str, list[ResourceCandidate]]:
    if payload.get("version") != CACHE_VERSION:
        raise IndexCacheError(f"unsupported cache version: {payload.get('version')!r}")
    containers = payload.get("containers")
    rows = payload.get("rows")
    if not isinstance(containers, list) or not isinstance(rows, list):
        raise IndexCacheError("cache is missing the container table or the rows")
    index: dict[str, list[ResourceCandidate]] = {}
    for row in rows:
        if not isinstance(row, list) or len(row) != 16:
            raise IndexCacheError("cache row has an unexpected shape")
        (
            name,
            slot,
            version,
            offset,
            stored_bytes,
            unpacked_bytes,
            layer,
            precedence,
            content_uid,
            manifest_priority,
            content_enabled,
            language,
            content_module,
            extends_module,
            mod_priority,
            loose,
        ) = row
        candidate = ResourceCandidate(
            name=str(name),
            container=containers[int(slot)],
            version=version,
            offset=int(offset),
            stored_bytes=int(stored_bytes),
            unpacked_bytes=unpacked_bytes,
            layer=str(layer),
            precedence=int(precedence),
            content_uid=content_uid,
            manifest_priority=manifest_priority,
            content_enabled=content_enabled,
            language=language,
            content_module=content_module,
            extends_module=extends_module,
            mod_priority=int(mod_priority),
            loose=bool(loose),
        )
        index.setdefault(candidate.name, []).append(candidate)
    return index


def read_cache(path: Path) -> dict[str, list[ResourceCandidate]]:
    with gzip.open(path, "rt", encoding="utf-8") as stream:
        payload = json.load(stream)
    if not isinstance(payload, dict):
        raise IndexCacheError("cache root is not an object")
    return _decode(payload)


def write_cache(path: Path, index: dict[str, list[ResourceCandidate]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = json.dumps(_encode(index), ensure_ascii=False, separators=(",", ":"))
    handle = tempfile.NamedTemporaryFile(
        mode="wb", dir=path.parent, prefix=path.name + ".", suffix=".tmp", delete=False
    )
    temporary = Path(handle.name)
    try:
        with handle:
            with gzip.GzipFile(fileobj=handle, mode="wb", compresslevel=6) as gzip_stream:
                gzip_stream.write(payload.encode("utf-8"))
        os.replace(temporary, path)
    except BaseException:
        temporary.unlink(missing_ok=True)
        raise


def _prune(cache_dir: Path) -> None:
    entries = sorted(
        (path for path in cache_dir.glob(f"{CACHE_PREFIX}*{CACHE_SUFFIX}")),
        key=lambda path: path.stat().st_mtime,
        reverse=True,
    )
    for stale in entries[KEEP_CACHES:]:
        try:
            stale.unlink()
        except OSError:
            pass


def load_index(
    root: str | Path,
    max_entries: int = 100_000,
    use_cache: bool = True,
    cache_dir: Path | None = None,
) -> tuple[dict[str, list[ResourceCandidate]], str]:
    """Return ``(index, source)`` where source is ``"cache"`` or ``"built"``."""

    root_path = Path(root).expanduser().resolve()
    if not use_cache:
        started = perf_counter()
        index = build_index(root_path, max_entries)
        logger.info(
            "resource index built in %.2f s (%d names)", perf_counter() - started, len(index)
        )
        return index, "built"

    directory = Path(cache_dir).expanduser() if cache_dir else default_cache_dir()
    started = perf_counter()
    fingerprint = installation_fingerprint(root_path, max_entries)
    path = cache_path(directory, fingerprint)
    logger.debug("index cache candidate %s (fingerprint %s)", path, fingerprint[:12])
    if path.is_file():
        try:
            index = read_cache(path)
        except (OSError, ValueError, IndexCacheError, KeyError, TypeError) as error:
            logger.warning("ignoring unreadable index cache %s: %s", path, error)
        else:
            logger.info(
                "resource index loaded from cache in %.2f s (%d names)",
                perf_counter() - started,
                len(index),
            )
            return index, "cache"

    index = build_index(root_path, max_entries)
    logger.info("resource index built in %.2f s (%d names)", perf_counter() - started, len(index))
    try:
        write_cache(path, index)
    except OSError as error:
        logger.warning("could not write index cache %s: %s", path, error)
    else:
        logger.debug("index cache written to %s", path)
        _prune(directory)
    return index, "built"
