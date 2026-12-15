"""Build small synthetic GFF V3.2 payloads for tests.

The writer mirrors the layout the reader expects: a 56-byte header, a struct
table, a field table, a 16-byte label table, a field-data blob, a field-index
    array and a list-index array. A one-field struct stores a field-table index
    directly; multi-field struct and list offsets are byte offsets, matching
    the Dragon Age files.
"""

from __future__ import annotations

import struct

HEADER_SIZE = 56
STRUCT_SIZE = 12
FIELD_SIZE = 12
LABEL_SIZE = 16

BYTE = 0
CHAR = 1
WORD = 2
SHORT = 3
DWORD = 4
INT = 5
FLOAT = 8
STRING = 10
RESREF = 11
LOCSTRING = 12
STRUCT = 14
LIST = 15

_INLINE = {
    BYTE: "<B",
    CHAR: "<b",
    WORD: "<H",
    SHORT: "<h",
    DWORD: "<I",
    INT: "<i",
    FLOAT: "<f",
}


class GFF3Writer:
    def __init__(self) -> None:
        self.structs: list[list[int]] = []
        self.fields: list[list[int]] = []
        self.labels: list[str] = []
        self._label_ids: dict[str, int] = {}
        self.field_data = bytearray()
        self.field_indices: list[int] = []
        self.list_indices: list[int] = []

    def _label(self, name: str) -> int:
        slot = self._label_ids.get(name)
        if slot is None:
            slot = len(self.labels)
            self._label_ids[name] = slot
            self.labels.append(name)
        return slot

    def _string(self, value: str) -> int:
        offset = len(self.field_data)
        encoded = value.encode("latin-1")
        self.field_data += struct.pack("<I", len(encoded)) + encoded
        return offset

    def _resref(self, value: str) -> int:
        offset = len(self.field_data)
        encoded = value.encode("latin-1")
        if len(encoded) > 0xFF:
            raise ValueError("resref is too long")
        self.field_data += bytes([len(encoded)]) + encoded
        return offset

    def _locstring(self, value: dict[str, object]) -> int:
        offset = len(self.field_data)
        strings = value.get("strings", {})
        entries = bytearray()
        if isinstance(strings, dict):
            for language, text in strings.items():
                encoded = str(text).encode("latin-1")
                entries += struct.pack("<II", int(language), len(encoded)) + encoded
        count = len(strings) if isinstance(strings, dict) else 0
        self.field_data += struct.pack(
            "<III", len(entries), int(value.get("string_ref", 0)), count
        )
        self.field_data += entries
        return offset

    def add_struct(self, spec: dict[str, object]) -> int:
        index = len(self.structs)
        self.structs.append([int(spec.get("type_id", 0)), 0, 0])
        pending: list[int] = []
        for name, type_id, value in spec.get("fields", []):  # type: ignore[union-attr]
            if type_id == LIST:
                children = [self.add_struct(child) for child in value]  # type: ignore[union-attr]
                # Nested lists append their own slots while recursing, so the outer
                # list's offset must be taken after the children are built.
                offset = len(self.list_indices) * 4
                self.list_indices.append(len(children))
                self.list_indices.extend(children)
                field_value = offset
            elif type_id == STRUCT:
                field_value = self.add_struct(value)  # type: ignore[arg-type]
            elif type_id == STRING:
                field_value = self._string(str(value))
            elif type_id == RESREF:
                field_value = self._resref(str(value))
            elif type_id == LOCSTRING:
                field_value = self._locstring(value)  # type: ignore[arg-type]
            else:
                packed = struct.pack(_INLINE[type_id], value)
                field_value = int.from_bytes(packed.ljust(4, b"\x00"), "little")
            pending.append(len(self.fields))
            self.fields.append([type_id, self._label(name), field_value])
        self.structs[index][2] = len(pending)
        if len(pending) == 1:
            self.structs[index][1] = pending[0]
        elif len(pending) > 1:
            self.structs[index][1] = len(self.field_indices) * 4
            self.field_indices.extend(pending)
        return index


def build_gff3(file_type: str, version: str, root: dict[str, object]) -> bytes:
    writer = GFF3Writer()
    writer.add_struct(root)

    struct_offset = HEADER_SIZE
    field_offset = struct_offset + STRUCT_SIZE * len(writer.structs)
    label_offset = field_offset + FIELD_SIZE * len(writer.fields)
    field_data_offset = label_offset + LABEL_SIZE * len(writer.labels)
    field_indices_offset = field_data_offset + len(writer.field_data)
    list_indices_offset = field_indices_offset + 4 * len(writer.field_indices)

    header = file_type.encode("latin-1").ljust(4, b"\x00")[:4]
    header += version.encode("latin-1").ljust(4, b"\x00")[:4]
    header += struct.pack(
        "<12I",
        struct_offset,
        len(writer.structs),
        field_offset,
        len(writer.fields),
        label_offset,
        len(writer.labels),
        field_data_offset,
        len(writer.field_data),
        field_indices_offset,
        len(writer.field_indices) * 4,
        list_indices_offset,
        len(writer.list_indices) * 4,
    )

    structs = b"".join(struct.pack("<3I", *entry) for entry in writer.structs)
    fields = b"".join(struct.pack("<3I", *entry) for entry in writer.fields)
    labels = b"".join(
        name.encode("latin-1").ljust(LABEL_SIZE, b"\x00")[:LABEL_SIZE] for name in writer.labels
    )
    field_indices = b"".join(struct.pack("<I", entry) for entry in writer.field_indices)
    list_indices = b"".join(struct.pack("<I", entry) for entry in writer.list_indices)

    return (
        header
        + structs
        + fields
        + labels
        + bytes(writer.field_data)
        + field_indices
        + list_indices
    )
