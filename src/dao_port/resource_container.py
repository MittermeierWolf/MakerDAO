"""Read individual entries from ERF/RIM containers without writing them.

The inventory tools only inspect entry tables. This module adds the smallest
possible payload access needed by the port: locate one entry by name and return
its stored bytes in memory. Nothing is extracted to disk, decrypted or
executed. Compressed or protected V2.2 payloads are returned exactly as stored
and must be interpreted by a caller that understands them.
"""

from __future__ import annotations

from pathlib import Path

from .resource_inventory import ResourceEntry, ResourceTable, inspect_table

DEFAULT_MAX_BYTES = 64 * 1024 * 1024


class ResourcePayloadError(ValueError):
    """Raised when an entry cannot be read safely."""


def find_entry(table: ResourceTable, name: str) -> ResourceEntry | None:
    """Find one entry by case-insensitive name."""

    wanted = name.casefold()
    for entry in table.entries:
        if entry.name.casefold() == wanted:
            return entry
    return None


def read_entry(
    path: str | Path,
    name: str,
    max_bytes: int = DEFAULT_MAX_BYTES,
) -> bytes:
    """Return the stored bytes of one entry, without writing anything."""

    container = Path(path)
    table = inspect_table(container)
    if not table.supported:
        raise ResourcePayloadError(f"unsupported container table: {table.note}")
    entry = find_entry(table, name)
    if entry is None:
        raise ResourcePayloadError(f"entry not found: {name!r}")
    if entry.stored_bytes > max_bytes:
        raise ResourcePayloadError(
            f"entry {entry.name!r} has {entry.stored_bytes} bytes, above the limit"
        )
    if entry.offset < 0 or entry.offset + entry.stored_bytes > container.stat().st_size:
        raise ResourcePayloadError(f"entry {entry.name!r} is outside the container")
    with container.open("rb") as stream:
        stream.seek(entry.offset)
        data = stream.read(entry.stored_bytes)
    if len(data) != entry.stored_bytes:
        raise ResourcePayloadError(f"short read for entry {entry.name!r}")
    return data


def list_entries(path: str | Path, suffix: str | None = None) -> tuple[ResourceEntry, ...]:
    """Return entries in table order, optionally filtered by suffix."""

    table = inspect_table(Path(path))
    if not table.supported:
        raise ResourcePayloadError(f"unsupported container table: {table.note}")
    if suffix is None:
        return table.entries
    wanted = suffix.casefold()
    return tuple(entry for entry in table.entries if entry.name.casefold().endswith(wanted))
