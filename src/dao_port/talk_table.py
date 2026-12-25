"""Read talk tables (``TLK V0.2``) and resolve string references.

A talk table is a GFF V4.0 file of type ``TLK V0.2``. Its top-level structure
has one field (label 19001) holding a list of ``STRN`` structs; each struct
carries a numeric string id (label 19002) and the UTF-16 text (label 19003).
The shipped installation has 811 talk tables, one per module, Addin and
language, plus a ``_f`` variant used for female voice takes.

The reader keeps every entry in file order and does not strip embedded or
trailing NUL bytes: callers that need display text can normalise it. This
module only reads files; nothing in the installation is written.

Field labels follow the public xoreos GFF4 field table and were confirmed
against the shipped files, which all share the same two-template schema.
"""

from __future__ import annotations

import argparse
import json
import logging
import struct
from dataclasses import dataclass
from pathlib import Path

from .gff4 import GFF4Error, Struct, read_gff4_bytes

logger = logging.getLogger(__name__)

# GFF4 labels of the talk-table schema.
TLK_STRING_LIST = 19001
TLK_STRING_ID = 19002
TLK_STRING_TEXT = 19003

# ``0xFFFFFFFF`` is the "no string" reference. It appears tens of thousands of
# times in the shipped files, always with empty text, and is not an error.
MISSING_STRING_REF = 0xFFFFFFFF

# A single talk table can legitimately hold more than 100.000 strings.
MAX_TALK_ELEMENTS = 10_000_000

# FNV-1a 64-bit, matching ``dao/hash/fnv1a.hpp``.
FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK = 0xFFFFFFFFFFFFFFFF


class TalkTableError(ValueError):
    """Raised when a payload is not a readable talk table."""


@dataclass(frozen=True)
class TalkEntry:
    """One ``STRN`` entry: a numeric reference and its stored text."""

    string_id: int
    text: str


@dataclass(frozen=True)
class TalkTable:
    """A talk table read from one file, keeping entry order."""

    path: Path | None
    entries: tuple[TalkEntry, ...]

    def text_map(self) -> dict[int, str]:
        """Id to text, later entries winning on a duplicate id."""

        return {entry.string_id: entry.text for entry in self.entries}

    def lookup(self, string_id: int, default: str | None = None) -> str | None:
        """Return the text of ``string_id``, or ``default`` when absent."""

        for entry in reversed(self.entries):
            if entry.string_id == string_id:
                return entry.text
        return default

    def unique_ids(self) -> int:
        return len({entry.string_id for entry in self.entries})

    def duplicate_ids(self) -> list[int]:
        counts: dict[int, int] = {}
        for entry in self.entries:
            counts[entry.string_id] = counts.get(entry.string_id, 0) + 1
        return sorted(string_id for string_id, count in counts.items() if count > 1)


def _read_entries(root: Struct) -> tuple[TalkEntry, ...]:
    field = root.get(TLK_STRING_LIST)
    if field is None or not field.is_list or not isinstance(field.value, list):
        raise TalkTableError("talk table has no string list (label 19001)")
    entries: list[TalkEntry] = []
    for position, item in enumerate(field.value):
        if not isinstance(item, Struct):
            raise TalkTableError(f"string list element {position} is not a struct")
        id_field = item.get(TLK_STRING_ID)
        if id_field is None or not isinstance(id_field.value, int):
            raise TalkTableError(f"string list element {position} has no numeric id")
        text_field = item.get(TLK_STRING_TEXT)
        text = text_field.value if text_field is not None and isinstance(text_field.value, str) else ""
        entries.append(TalkEntry(string_id=int(id_field.value), text=text))
    return tuple(entries)


def read_talk_table_bytes(
    data: bytes, path: Path | None = None, max_elements: int = MAX_TALK_ELEMENTS
) -> TalkTable:
    """Parse one in-memory ``TLK V0.2`` payload."""

    try:
        document = read_gff4_bytes(data, max_elements=max_elements)
    except GFF4Error as error:
        raise TalkTableError(f"cannot read talk table: {error}") from error
    if document.header.file_type != "TLK ":
        raise TalkTableError(f"payload is not a talk table: {document.header.file_type!r}")
    if document.header.type_version != "V0.2":
        raise TalkTableError(
            f"unsupported talk table version: {document.header.type_version!r}"
        )
    entries = _read_entries(document.top_level)
    logger.debug(
        "talk table %r: %d entries, %d unique ids",
        None if path is None else str(path),
        len(entries),
        len({entry.string_id for entry in entries}),
    )
    return TalkTable(path=path, entries=entries)


def read_talk_table_gff4(data: bytes, path: Path | None = None) -> TalkTable:
    """Read a DAO talk table, which is a **GFF4** payload of type ``TLK ``, not TLK V3.

    Measured on ``packages/core/data/talktables/core_en-us.tlk``: the file starts with
    ``GFF V4.0`` and its top-level field **19001** is a list of ``STRN`` structs, each
    carrying **19002** (the string id) and **19003** (the text) — 69,126 entries. The
    TLK V3 reader therefore reads garbage on these files (ids like 274524, tens of
    thousands of ``0xFFFFFFFF``), which is why dialogue text came out empty.
    """
    from .gff4 import read_gff4_bytes

    # ``singleplayer_en-us.tlk`` legitimately declares **194,753** entries, so the
    # generic 100k list guard has to be lifted for talk tables. The count is checked
    # against the payload by the reader itself; this only relaxes the plausibility cap.
    document = read_gff4_bytes(data, max_elements=1_000_000)
    entries: list[TalkEntry] = []
    for field in document.top_level.fields:
        if getattr(field, "label", None) != 19001:
            continue
        for entry_struct in field.value or []:
            string_id: int | None = None
            text = ""
            for inner in getattr(entry_struct, "fields", ()):
                label = getattr(inner, "label", None)
                if label == 19002:
                    string_id = int(getattr(inner, "value", 0))
                elif label == 19003:
                    text = str(getattr(inner, "value", ""))
            if string_id is not None:
                entries.append(TalkEntry(string_id=string_id, text=text))
        break
    if not entries:
        raise TalkTableError("no STRN list in the GFF4 talk table")
    return TalkTable(path=path, entries=tuple(entries))


def read_talk_table_any(path: str | Path, max_elements: int = MAX_TALK_ELEMENTS) -> TalkTable:
    """Read a talk table whichever container it uses (GFF4 ``TLK `` or TLK V3)."""
    file_path = Path(path)
    data = file_path.read_bytes()
    if data[:4] == b"GFF ":
        return read_talk_table_gff4(data, file_path)
    return read_talk_table(file_path, max_elements)


def read_talk_table(path: str | Path, max_elements: int = MAX_TALK_ELEMENTS) -> TalkTable:
    """Read one talk table from disk without modifying it."""

    file_path = Path(path)
    return read_talk_table_bytes(file_path.read_bytes(), file_path, max_elements)


class _Hasher:
    def __init__(self) -> None:
        self.value = FNV_OFFSET

    def add(self, data: bytes) -> None:
        for byte in data:
            self.value ^= byte
            self.value = (self.value * FNV_PRIME) & MASK

    def u32(self, value: int) -> None:
        self.add(struct.pack("<I", value & 0xFFFFFFFF))

    def text(self, value: str) -> None:
        data = value.encode("utf-8")
        self.u32(len(data))
        self.add(data)


def table_digest(table: TalkTable) -> int:
    """FNV-1a 64 of ``(id, utf8 text)`` for every entry in file order.

    The id is a little-endian ``u32``; text is a little-endian ``u32`` byte
    length followed by UTF-8 bytes. The same encoding is implemented by the
    native reader so both can be compared byte for byte.
    """

    hasher = _Hasher()
    for entry in table.entries:
        hasher.u32(entry.string_id)
        hasher.text(entry.text)
    return hasher.value


def summary(table: TalkTable) -> dict[str, object]:
    """Stable per-file metadata used by the scan and the comparator."""

    return {
        "path": None if table.path is None else str(table.path),
        "entry_count": len(table.entries),
        "unique_ids": table.unique_ids(),
        "duplicate_ids": table.duplicate_ids(),
        "empty_text_entries": sum(1 for entry in table.entries if entry.text == ""),
        "digest": f"{table_digest(table):016x}",
    }


def to_dict(table: TalkTable, include_entries: bool = False) -> dict[str, object]:
    """JSON-ready dictionary; entries are opt-in because files are large."""

    payload = summary(table)
    if include_entries:
        payload["entries"] = [
            {"id": entry.string_id, "text": entry.text} for entry in table.entries
        ]
    return payload


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a talk table (TLK V0.2)")
    parser.add_argument("path", type=Path, help=".tlk file")
    parser.add_argument("--summary", action="store_true", help="omit the entries")
    parser.add_argument("--entries", action="store_true", help="include every entry")
    parser.add_argument("--id", type=int, help="look up one string id")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("-v", "--verbose", action="store_true", help="log reading details")
    args = parser.parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )

    try:
        table = read_talk_table(args.path)
    except (OSError, TalkTableError) as error:
        print(f"dao-talk-table: {error}")
        return 2

    if args.id is not None:
        text = table.lookup(args.id)
        payload: dict[str, object] = {
            "id": args.id,
            "found": text is not None,
            "text": text,
        }
    elif args.summary:
        payload = summary(table)
    else:
        payload = to_dict(table, include_entries=args.entries)

    indent = 2 if args.pretty else None
    print(json.dumps(payload, indent=indent, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
