"""Safe inventory of Dragon Age Origins resource container headers.

This tool reads only bounded headers. It does not extract, decode, execute, or
copy resource payloads.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import asdict, dataclass
from pathlib import Path


KNOWN_SUFFIXES = {".erf", ".rim"}
HEADER_SIZE = 32


@dataclass(frozen=True)
class ResourceHeader:
    path: str
    bytes: int
    suffix: str
    signature: str | None
    version: str | None
    signature_bytes: str
    header_words_le: tuple[int, ...]
    recognized: bool
    note: str


@dataclass(frozen=True)
class ResourceEntry:
    name: str
    offset: int
    stored_bytes: int
    unpacked_bytes: int | None


@dataclass(frozen=True)
class ResourceTable:
    header: ResourceHeader
    entry_count: int | None
    entry_size: int | None
    table_end: int | None
    entries: tuple[ResourceEntry, ...]
    supported: bool
    note: str
    flags: int | None = None
    module_id: int | None = None
    password_digest: str | None = None


@dataclass(frozen=True)
class TableValidation:
    path: str
    version: str | None
    supported: bool
    entry_count: int | None
    valid_entries: int
    issues: tuple[str, ...]


def inspect_header(path: Path, root: Path | None = None) -> ResourceHeader:
    data = path.read_bytes()[:HEADER_SIZE]
    signature = None
    version = None
    if data.startswith(b"ERF V2.") and len(data) >= 8:
        signature = data[:8].decode("ascii")
        version = signature[4:]
    if len(data) >= 16:
        if signature is None:
            try:
                signature = data[:16].decode("utf-16le").rstrip("\x00")
            except UnicodeDecodeError:
                signature = None
    words = tuple(struct.unpack("<I", data[offset : offset + 4])[0] for offset in range(16, len(data) - 3, 4))
    relative = str(path.relative_to(root)) if root else str(path)
    recognized = version is not None or (signature is not None and signature.startswith("ERF V2."))
    if version is None and recognized:
        version = signature.removeprefix("ERF ")
    return ResourceHeader(
        path=relative,
        bytes=path.stat().st_size,
        suffix=path.suffix.lower(),
        signature=signature,
        version=version,
        signature_bytes=data[:16].hex(" "),
        header_words_le=words,
        recognized=recognized,
        note="ERF V2.x header observed; field semantics remain under investigation."
        if recognized
        else "Unknown header; payload was not inspected.",
    )


def inventory(root: str | Path) -> list[ResourceHeader]:
    root_path = Path(root).expanduser().resolve()
    results: list[ResourceHeader] = []
    if not root_path.is_dir():
        return results
    for path in sorted(root_path.rglob("*")):
        if path.is_file() and (path.suffix.lower() in KNOWN_SUFFIXES or path.name.lower().endswith(".gpu.rim")):
            results.append(inspect_header(path, root_path))
    return results


def _decode_name(data: bytes, encoding: str) -> str:
    try:
        decoded = data.decode(encoding)
        return decoded.split("\x00", 1)[0].strip()
    except UnicodeDecodeError:
        return ""


def inspect_table(path: Path, root: Path | None = None, max_entries: int = 100_000) -> ResourceTable:
    """Parse the confirmed V2.0/V2.1 entry tables without reading payloads."""

    header = inspect_header(path, root)
    file_size = path.stat().st_size
    with path.open("rb") as stream:
        data = stream.read(0x38)
    count = int.from_bytes(data[0x10:0x14], "little") if len(data) >= 0x14 else None
    flags = module_id = None
    password_digest = None
    if header.version == "V2.0":
        entry_size, name_size, encoding, fields = 72, 64, "utf-16le", 2
        start = 0x20
    elif header.version == "V2.1":
        entry_size, name_size, encoding, fields = 44, 32, "ascii", 3
        start = 0x20
    elif header.version == "V2.2":
        entry_size, name_size, encoding, fields = 76, 64, "utf-16le", 3
        start = 0x38
        if len(data) >= 0x38:
            flags = int.from_bytes(data[0x20:0x24], "little")
            module_id = int.from_bytes(data[0x24:0x28], "little")
            password_digest = data[0x28:0x38].hex()
    else:
        return ResourceTable(header, count, None, None, (), False, "entry layout not yet established for this version")

    if count is None or count > max_entries:
        return ResourceTable(header, count, entry_size, None, (), False, "entry count exceeds inspection limit", flags, module_id, password_digest)
    table_end = start + count * entry_size
    if table_end > file_size:
        return ResourceTable(header, count, entry_size, table_end, (), False, "entry table exceeds file size", flags, module_id, password_digest)

    with path.open("rb") as stream:
        data = stream.read(table_end)

    entries: list[ResourceEntry] = []
    for index in range(count):
        entry_start = start + index * entry_size
        name = _decode_name(data[entry_start : entry_start + name_size], encoding)
        field_start = entry_start + name_size
        offset = int.from_bytes(data[field_start : field_start + 4], "little")
        stored = int.from_bytes(data[field_start + 4 : field_start + 8], "little")
        unpacked = None
        if fields == 3:
            unpacked = int.from_bytes(data[field_start + 8 : field_start + 12], "little")
        entries.append(ResourceEntry(name, offset, stored, unpacked))
    note = "confirmed bounded entry layout"
    if header.version == "V2.2":
        note += "; payload protection is not interpreted"
    return ResourceTable(header, count, entry_size, table_end, tuple(entries), True, note, flags, module_id, password_digest)


def validate_table(path: Path, root: Path | None = None, max_entries: int = 100_000) -> TableValidation:
    table = inspect_table(path, root, max_entries)
    if not table.supported:
        return TableValidation(table.header.path, table.header.version, False, table.entry_count, 0, (table.note,))

    issues: list[str] = []
    names: set[str] = set()
    valid = 0
    file_size = path.stat().st_size
    table_end = table.table_end or 0
    for index, entry in enumerate(table.entries):
        if not entry.name:
            issues.append(f"entry {index}: empty name")
        elif entry.name in names:
            issues.append(f"entry {index}: duplicate name {entry.name!r}")
        names.add(entry.name)
        if entry.offset < table_end:
            issues.append(f"entry {index}: payload offset precedes table end")
        if entry.offset + entry.stored_bytes > file_size:
            issues.append(f"entry {index}: payload exceeds file size")
        if entry.unpacked_bytes is not None and entry.unpacked_bytes < 0:
            issues.append(f"entry {index}: negative unpacked size")
        if not issues or not issues[-1].startswith(f"entry {index}:"):
            valid += 1
    return TableValidation(table.header.path, table.header.version, True, table.entry_count, valid, tuple(issues))


def validate_inventory(root: str | Path, max_entries: int = 100_000) -> list[TableValidation]:
    root_path = Path(root).expanduser().resolve()
    results: list[TableValidation] = []
    for header in inventory(root_path):
        if header.recognized:
            results.append(validate_table(root_path / header.path, root_path, max_entries))
    return results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inventory ERF/RIM resource headers")
    parser.add_argument("root", type=Path, nargs="?", help="installation root")
    parser.add_argument("--pretty", action="store_true", help="pretty-print JSON")
    parser.add_argument("--entries", type=Path, help="inspect one ERF/RIM table instead of the full inventory")
    parser.add_argument("--validate", action="store_true", help="validate confirmed entry tables")
    parser.add_argument("--max-entries", type=int, default=100_000)
    args = parser.parse_args(argv)
    if args.entries:
        table = inspect_table(args.entries, args.entries.parent, args.max_entries)
        print(json.dumps(asdict(table), ensure_ascii=False, indent=2 if args.pretty else None))
        return 0 if table.supported else 2
    if args.root is None:
        parser.error("root is required unless --entries is supplied")
    if args.validate:
        results = validate_inventory(args.root, args.max_entries)
        payload = {
            "root": str(args.root.expanduser().resolve()),
            "counts": {
                "recognized_tables": len(results),
                "supported_tables": sum(result.supported for result in results),
                "unsupported_tables": sum(not result.supported for result in results),
                "tables_with_issues": sum(result.supported and bool(result.issues) for result in results),
                "valid_entries": sum(result.valid_entries for result in results),
                "issues": sum(len(result.issues) for result in results if result.supported),
            },
            "tables": [asdict(result) for result in results],
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
        return 1 if payload["counts"]["tables_with_issues"] else 0
    rows = inventory(args.root)
    payload = {
        "root": str(args.root.expanduser().resolve()),
        "counts": {
            "files": len(rows),
            "recognized_erf_v2": sum(row.recognized for row in rows),
            "unknown_headers": sum(not row.recognized for row in rows),
        },
        "resources": [asdict(row) for row in rows],
    }
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
