"""Read BioWare GFF V3.2 files such as ``ARE``, ``UTP`` and ``UTC``.

Dragon Age stores gameplay objects in the older GFF3 container: a 56-byte
header, a struct table, a field table, a 16-byte label table, a field-data blob,
a field-index array and a list-index array. Unlike the GFF V4.0 files
(``ARL``/``RML``/``PHY``) the labels are names, not numeric ids, so the reader
exposes them directly.

The whole file is small (tens of kilobytes to a few hundred), so it is parsed
eagerly into plain Python objects. Reading is done from bytes in memory; the
installation is never written.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass, field
from pathlib import Path

HEADER_SIZE = 56
STRUCT_SIZE = 12
FIELD_SIZE = 12
LABEL_SIZE = 16

TYPE_NAMES = {
    0: "byte",
    1: "char",
    2: "word",
    3: "short",
    4: "dword",
    5: "int",
    6: "dword64",
    7: "int64",
    8: "float",
    9: "double",
    10: "string",
    11: "resref",
    12: "locstring",
    13: "void",
    14: "struct",
    15: "list",
}

# Types whose value is stored inline in the field entry.
_INLINE_FORMATS = {
    0: "<B",
    1: "<b",
    2: "<H",
    3: "<h",
    4: "<I",
    5: "<i",
    8: "<f",
}

# Types stored in the field-data blob.
_BLOB_FORMATS = {
    6: "<Q",
    7: "<q",
    9: "<d",
}


class GFF3Error(ValueError):
    """Raised when a GFF3 payload is malformed or unsupported."""


@dataclass(frozen=True)
class GFF3Header:
    file_type: str
    version: str
    struct_offset: int
    struct_count: int
    field_offset: int
    field_count: int
    label_offset: int
    label_count: int
    field_data_offset: int
    field_data_count: int
    field_indices_offset: int
    field_indices_count: int
    list_indices_offset: int
    list_indices_count: int


@dataclass(frozen=True)
class Field3:
    type: int
    type_name: str
    label: str
    value: object


@dataclass
class Struct3:
    type_id: int
    index: int
    fields: dict[str, Field3] = field(default_factory=dict)

    def get(self, label: str, default: object = None) -> object:
        entry = self.fields.get(label)
        return default if entry is None else entry.value

    def has(self, label: str) -> bool:
        return label in self.fields


@dataclass(frozen=True)
class GFF3File:
    path: Path | None
    header: GFF3Header
    root: Struct3
    struct_count: int

    @property
    def file_type(self) -> str:
        return self.header.file_type


def _decode_fixed(data: bytes, offset: int, size: int) -> str:
    chunk = data[offset : offset + size]
    return chunk.split(b"\x00", 1)[0].decode("latin-1")


def read_header(data: bytes) -> GFF3Header:
    if len(data) < HEADER_SIZE:
        raise GFF3Error("payload is smaller than the GFF3 header")
    file_type = _decode_fixed(data, 0, 4).rstrip()
    version = _decode_fixed(data, 4, 4).rstrip()
    values = struct.unpack_from("<12I", data, 8)
    header = GFF3Header(
        file_type=file_type,
        version=version,
        struct_offset=values[0],
        struct_count=values[1],
        field_offset=values[2],
        field_count=values[3],
        label_offset=values[4],
        label_count=values[5],
        field_data_offset=values[6],
        field_data_count=values[7],
        field_indices_offset=values[8],
        field_indices_count=values[9],
        list_indices_offset=values[10],
        list_indices_count=values[11],
    )
    if not version.startswith("V3."):
        raise GFF3Error(f"unsupported GFF3 version: {version!r}")
    offsets = [
        header.struct_offset,
        header.field_offset,
        header.label_offset,
        header.field_data_offset,
        header.field_indices_offset,
        header.list_indices_offset,
    ]
    for name, offset in zip(
        ("struct", "field", "label", "field data", "field index", "list index"), offsets
    ):
        if offset < HEADER_SIZE or offset > len(data):
            raise GFF3Error(f"{name} table offset is outside the payload")
    if offsets != sorted(offsets):
        raise GFF3Error("GFF3 tables are not in the expected order")
    return header


class _Reader:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.header = read_header(data)
        self.structs: list[tuple[int, int, int]] = []
        self.fields: list[tuple[int, int, int]] = []
        self.labels: list[str] = []
        self.field_indices: list[int] = []
        self.list_indices: list[int] = []
        self.cache: dict[int, Struct3] = {}
        self._load_tables()

    def _load_tables(self) -> None:
        """Derive every table length from the offsets.

        Dragon Age writes the field-index and list-index counts as byte counts,
        while the struct, field and label counts are entry counts. Deriving the
        lengths from the gaps between tables avoids depending on that quirk.
        """

        data = self.data
        header = self.header
        for name, gap, size in (
            ("struct", header.field_offset - header.struct_offset, STRUCT_SIZE),
            ("field", header.label_offset - header.field_offset, FIELD_SIZE),
            ("label", header.field_data_offset - header.label_offset, LABEL_SIZE),
            ("field index", header.list_indices_offset - header.field_indices_offset, 4),
            ("list index", len(data) - header.list_indices_offset, 4),
        ):
            if gap % size:
                raise GFF3Error(f"{name} table has a partial entry")
        struct_entries = (header.field_offset - header.struct_offset) // STRUCT_SIZE
        field_entries = (header.label_offset - header.field_offset) // FIELD_SIZE
        label_entries = (header.field_data_offset - header.label_offset) // LABEL_SIZE
        field_index_entries = (header.list_indices_offset - header.field_indices_offset) // 4
        list_index_entries = (len(data) - header.list_indices_offset) // 4
        self.field_data_end = header.field_indices_offset

        if header.struct_count != struct_entries:
            raise GFF3Error(
                f"struct count {header.struct_count} does not match the table layout ({struct_entries})"
            )
        if header.field_count != field_entries:
            raise GFF3Error(
                f"field count {header.field_count} does not match the table layout ({field_entries})"
            )
        if header.label_count != label_entries:
            raise GFF3Error(
                f"label count {header.label_count} does not match the table layout ({label_entries})"
            )

        for index in range(struct_entries):
            self.structs.append(struct.unpack_from("<3I", data, header.struct_offset + STRUCT_SIZE * index))
        for index in range(field_entries):
            self.fields.append(struct.unpack_from("<3I", data, header.field_offset + FIELD_SIZE * index))
        for index in range(label_entries):
            self.labels.append(_decode_fixed(data, header.label_offset + LABEL_SIZE * index, LABEL_SIZE))
        self.field_indices = list(
            struct.unpack_from(f"<{field_index_entries}I", data, header.field_indices_offset)
        )
        self.list_indices = list(
            struct.unpack_from(f"<{list_index_entries}I", data, header.list_indices_offset)
        )

    def _field_data(self, offset: int) -> bytes:
        start = self.header.field_data_offset + offset
        if start >= self.field_data_end:
            raise GFF3Error(f"field data offset {offset} is outside the blob")
        return self.data[start : self.field_data_end]

    def _string(self, offset: int) -> str:
        """Decode a ``CEXOSTRING``: ``u32`` byte length followed by the bytes.

        Dragon Age does not NUL-terminate these strings; the length prefix is
        the only boundary. Reading until a NUL byte runs into the next field.
        """

        chunk = self._field_data(offset)
        if len(chunk) < 4:
            raise GFF3Error("string length prefix is truncated")
        length = struct.unpack_from("<I", chunk, 0)[0]
        if 4 + length > len(chunk):
            raise GFF3Error("string text is truncated")
        return chunk[4 : 4 + length].decode("latin-1")

    def _resref(self, offset: int) -> str:
        """Decode a ``RESREF``: ``u8`` byte length followed by the bytes."""

        chunk = self._field_data(offset)
        if not chunk:
            raise GFF3Error("resref length prefix is truncated")
        length = chunk[0]
        if 1 + length > len(chunk):
            raise GFF3Error("resref text is truncated")
        return chunk[1 : 1 + length].decode("latin-1")

    def _locstring(self, offset: int) -> dict[str, object]:
        """Decode a ``CEXOLOCSTRING``: total size, string ref, then entries."""

        chunk = self._field_data(offset)
        total_size, string_ref, count = struct.unpack_from("<3I", chunk, 0)
        position = 12
        strings: dict[int, str] = {}
        for _ in range(count):
            if position + 8 > len(chunk):
                raise GFF3Error("locstring entry is truncated")
            language, length = struct.unpack_from("<2I", chunk, position)
            position += 8
            if position + length > len(chunk):
                raise GFF3Error("locstring text is truncated")
            strings[language] = chunk[position : position + length].decode("latin-1")
            position += length
        return {"total_size": total_size, "string_ref": string_ref, "strings": strings}

    def _struct(self, index: int) -> Struct3:
        cached = self.cache.get(index)
        if cached is not None:
            return cached
        if index >= len(self.structs):
            raise GFF3Error(f"struct index {index} is out of range")
        type_id, data_offset, field_count = self.structs[index]
        result = Struct3(type_id=type_id, index=index)
        self.cache[index] = result

        # GFF3 overloads Struct.DataOrDataOffset: a single-field struct stores
        # the field-table index directly; multi-field structs store a byte
        # offset into the field-indices array. Empty structs have no fields to
        # resolve, so their data value is unused.
        if field_count == 1:
            field_indexes = (data_offset,)
        elif field_count > 1:
            if data_offset % 4 != 0:
                raise GFF3Error(f"struct {index} field offset {data_offset} is not aligned")
            start = data_offset // 4
            end = start + field_count
            if end > len(self.field_indices):
                raise GFF3Error("field index is out of range")
            field_indexes = self.field_indices[start:end]
        else:
            field_indexes = ()

        for field_index in field_indexes:
            if field_index >= len(self.fields):
                raise GFF3Error(f"field {field_index} is out of range")
            entry = self._read_field(field_index)
            result.fields[entry.label] = entry
        return result

    def _read_field(self, index: int) -> Field3:
        type_id, label_id, value = self.fields[index]
        if label_id >= len(self.labels):
            raise GFF3Error(f"label {label_id} is out of range")
        label = self.labels[label_id]
        type_name = TYPE_NAMES.get(type_id, f"unknown_{type_id}")
        if type_id in _INLINE_FORMATS:
            decoded: object = struct.unpack_from(
                _INLINE_FORMATS[type_id], value.to_bytes(4, "little"), 0
            )[0]
        elif type_id in _BLOB_FORMATS:
            chunk = self._field_data(value)
            decoded = struct.unpack_from(_BLOB_FORMATS[type_id], chunk, 0)[0]
        elif type_id == 10:
            decoded = self._string(value)
        elif type_id == 11:
            decoded = self._resref(value)
        elif type_id == 12:
            decoded = self._locstring(value)
        elif type_id == 13:
            decoded = {"offset": value, "bytes": None}
        elif type_id == 14:
            decoded = self._struct(value)
        elif type_id == 15:
            decoded = self._list(value)
        else:
            raise GFF3Error(f"unsupported field type {type_id} at field {index}")
        return Field3(type=type_id, type_name=type_name, label=label, value=decoded)

    def _list(self, offset: int) -> list[Struct3]:
        """Decode a ``LIST`` field; the stored offset is in bytes."""

        if offset % 4 != 0:
            raise GFF3Error(f"list offset {offset} is not aligned")
        start = offset // 4
        if start >= len(self.list_indices):
            raise GFF3Error(f"list offset {offset} is out of range")
        count = self.list_indices[start]
        entries = self.list_indices[start + 1 : start + 1 + count]
        if len(entries) != count:
            raise GFF3Error("list is truncated")
        return [self._struct(index) for index in entries]

    def root(self) -> Struct3:
        if not self.structs:
            raise GFF3Error("payload has no structs")
        return self._struct(0)


def read_gff3_bytes(data: bytes, path: Path | None = None) -> GFF3File:
    reader = _Reader(data)
    root = reader.root()
    return GFF3File(path=path, header=reader.header, root=root, struct_count=len(reader.structs))


def read_gff3(path: str | Path) -> GFF3File:
    file_path = Path(path)
    return read_gff3_bytes(file_path.read_bytes(), file_path)


def _value_to_json(value: object) -> object:
    if isinstance(value, Struct3):
        return _struct_to_json(value)
    if isinstance(value, list):
        return [_value_to_json(item) for item in value]
    return value


def _struct_to_json(value: Struct3) -> dict[str, object]:
    payload: dict[str, object] = {"__type": value.type_id}
    for label, entry in value.fields.items():
        payload[label] = _value_to_json(entry.value)
    return payload


def to_dict(file: GFF3File) -> dict[str, object]:
    return {
        "path": None if file.path is None else str(file.path),
        "file_type": file.header.file_type,
        "version": file.header.version,
        "structs": file.struct_count,
        "fields": file.header.field_count,
        "labels": file.header.label_count,
        "root": _struct_to_json(file.root),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a GFF V3.2 file")
    parser.add_argument("path", type=Path, help="GFF3 file")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    parser.add_argument("--summary", action="store_true", help="only report header counts")
    args = parser.parse_args(argv)

    file = read_gff3(args.path)
    if args.summary:
        payload: dict[str, object] = {
            "file_type": file.header.file_type,
            "version": file.header.version,
            "structs": file.struct_count,
            "fields": file.header.field_count,
            "labels": file.header.label_count,
            "root_fields": sorted(file.root.fields),
        }
    else:
        payload = to_dict(file)
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None, default=str))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
