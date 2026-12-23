"""Read the structural layout of BioWare GFF V4.0 files.

This reader is intentionally metadata oriented: it decodes headers, struct
templates, field declarations and scalar values, but it never writes to the
input file and never extracts bundled game content. It is used first for the
``CIF`` module configuration discovered in ``modules/<module>/``.

GFF V4.1 declares a shared string table and stores string values as indexes
into it. That variant is recognised but rejected explicitly until the shared
table is implemented, so callers never receive silently wrong strings.

Format facts implemented here come from the public BioWare GFF V4 description
and the xoreos ``gff4file`` reader. Facts about a specific shipped file are
recorded in ``docs/reverse-engineering/`` as observations, not as format rules.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass
from pathlib import Path

GFF4_SIGNATURES = {b"V4.0", b"V4.1"}

# Field type identifiers used by GFF V4.
TYPE_NAMES = {
    0: "uint8",
    1: "sint8",
    2: "uint16",
    3: "sint16",
    4: "uint32",
    5: "sint32",
    6: "uint64",
    7: "sint64",
    8: "float32",
    9: "float64",
    10: "vector3f",
    12: "vector4f",
    13: "quaternionf",
    14: "string",
    15: "color4f",
    16: "matrix4x4f",
    17: "tlkstring",
    18: "nds_fixed",
    20: "ascii_string",
    65534: "struct",
    65535: "generic",
}

TYPE_SIZES = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4, 9: 8, 10: 12, 12: 16, 13: 16, 15: 16, 16: 64, 18: 4}

FLAG_LIST = 0x8000
FLAG_STRUCT = 0x4000
FLAG_REFERENCE = 0x2000

# Numeric field labels used by the campaign ``CIF``. The identifiers are a
# format fact documented by the public xoreos GFF4 field table; only the
# labels needed to describe the module configuration are listed here.
KNOWN_FIELD_LABELS = {
    3290: "RimTreeRootNode",
    3291: "RimTreeRimList",
    3292: "RimTreeChildList",
    3293: "RimTreeNodeTag",
    3294: "RimTreeNodeResRef",
    17000: "ScriptVarTable",
    17001: "ScriptVarTableName",
    17002: "ScriptVarTableType",
    17003: "ScriptVarTableValue",
    17100: "CampaignCIFEntryAreaList",
    17101: "CampaignCIFEntryArea",
    17102: "CampaignCIFEntryPosition",
    17103: "CampaignCIFEntryOrientation",
    17104: "CampaignCIFEntryScript",
    17105: "CampaignCIFEntryClientScript",
    17106: "CampaignCIFDisplayNameENUS",
    17107: "CampaignCIFDisplayNameFRFR",
    17108: "CampaignCIFDisplayNameDEDE",
    17109: "CampaignCIFDisplayNamePLPL",
    17110: "CampaignCIFDisplayNameRURU",
    17111: "CampaignCIFDisplayNameITIT",
    17112: "CampaignCIFDisplayNameESES",
    17113: "CampaignCIFDisplayNameHUHU",
    17114: "CampaignCIFDisplayNameCSCZ",
    17115: "CampaignCIFDescriptionENUS",
    17116: "CampaignCIFDescriptionFRFR",
    17117: "CampaignCIFDescriptionDEDE",
    17118: "CampaignCIFDescriptionPLPL",
    17119: "CampaignCIFDescriptionRURU",
    17120: "CampaignCIFDescriptionITIT",
    17121: "CampaignCIFDescriptionESES",
    17122: "CampaignCIFDescriptionHUHU",
    17123: "CampaignCIFDescriptionCSCZ",
    17124: "CampaignCIFPackagesList",
}

STRUCT_TEMPLATE_SIZE = 16
FIELD_DECLARATION_SIZE = 12
GENERIC_SIZE = 8  # one generic element: typeAndFlags word followed by payload
# A struct field adds one level and a generic element adds two, so this is
# about 32 nested structs. The deepest value in the retail installation is 37
# (``c_mtenclea_0.phy`` in ``packages/core/data/modelhierarchies.erf``); the
# limit stays a guard against cyclic references, not a format limit.
MAX_DEPTH = 64
MAX_ELEMENTS = 100_000


class GFF4Error(ValueError):
    """Raised when a GFF V4 file violates the documented structure."""


@dataclass(frozen=True)
class FieldDeclaration:
    label: int
    type: int
    flags: int
    offset: int

    @property
    def type_name(self) -> str:
        if self.is_struct:
            return "struct"
        return TYPE_NAMES.get(self.type, f"unknown_{self.type}")

    @property
    def label_tag(self) -> str | None:
        return _tag(self.label)

    @property
    def is_list(self) -> bool:
        return bool(self.flags & FLAG_LIST)

    @property
    def is_struct(self) -> bool:
        return bool(self.flags & FLAG_STRUCT)

    @property
    def is_reference(self) -> bool:
        return bool(self.flags & FLAG_REFERENCE)


@dataclass(frozen=True)
class StructTemplate:
    index: int
    label: int
    label_tag: str | None
    size: int
    fields: tuple[FieldDeclaration, ...]


@dataclass(frozen=True)
class GFF4Header:
    signature: str
    platform: str
    file_type: str
    type_version: str
    struct_count: int
    data_offset: int


@dataclass(frozen=True)
class GFF4File:
    header: GFF4Header
    templates: tuple[StructTemplate, ...]
    top_level: "Struct"

    def template_by_index(self, index: int) -> StructTemplate:
        if not 0 <= index < len(self.templates):
            raise GFF4Error(f"struct template index out of range: {index}")
        return self.templates[index]


@dataclass(frozen=True)
class Struct:
    template_index: int
    label: int
    label_tag: str | None
    fields: tuple["FieldValue", ...]
    position: int = 0

    def get(self, label: int) -> "FieldValue | None":
        for field in self.fields:
            if field.label == label:
                return field
        return None


@dataclass(frozen=True)
class RawList:
    """Location of a homogeneous list block inside a GFF4 payload."""

    label: int
    element_type: int
    element_size: int
    count: int
    offset: int
    is_struct: bool
    is_reference: bool


@dataclass(frozen=True)
class FieldValue:
    label: int
    label_tag: str | None
    type: int
    type_name: str
    is_list: bool
    value: object
    label_name: str | None = None


def _tag(value: int) -> str | None:
    raw = struct.pack(">I", value)
    if all(32 <= byte < 127 for byte in raw):
        return raw.decode("ascii")
    return None


def _label_name(label: int) -> str | None:
    return KNOWN_FIELD_LABELS.get(label)


class _Reader:
    def __init__(self, data: bytes, max_elements: int = MAX_ELEMENTS) -> None:
        self.data = data
        self.max_elements = max_elements
        self.header: GFF4Header | None = None
        self.templates: list[StructTemplate] = []

    def uint32(self, offset: int) -> int:
        if offset < 0 or offset + 4 > len(self.data):
            raise GFF4Error(f"uint32 read out of bounds at 0x{offset:X}")
        return struct.unpack_from("<I", self.data, offset)[0]

    def int32(self, offset: int) -> int:
        if offset < 0 or offset + 4 > len(self.data):
            raise GFF4Error(f"int32 read out of bounds at 0x{offset:X}")
        return struct.unpack_from("<i", self.data, offset)[0]

    def tag(self, offset: int) -> str:
        if offset < 0 or offset + 4 > len(self.data):
            raise GFF4Error(f"tag read out of bounds at 0x{offset:X}")
        return self.data[offset : offset + 4].decode("ascii", "replace")

    def read_header(self) -> GFF4Header:
        if len(self.data) < 0x1C:
            raise GFF4Error("file is shorter than a GFF4 header")
        if self.data[:4] != b"GFF ":
            raise GFF4Error("missing GFF signature")
        version = self.data[4:8]
        if version not in GFF4_SIGNATURES:
            raise GFF4Error(f"unsupported GFF version: {version!r}")
        if version == b"V4.1":
            raise GFF4Error("GFF V4.1 shared strings are not supported yet")
        platform = self.data[8:12].decode("ascii", "replace")
        file_type = self.data[12:16].decode("ascii", "replace")
        type_version = self.data[16:20].decode("ascii", "replace")
        struct_count = self.uint32(0x14)
        data_offset = self.uint32(0x18)
        self.header_size = 0x1C
        if struct_count == 0:
            raise GFF4Error("GFF4 declares no struct templates")
        if not self.header_size <= data_offset <= len(self.data):
            raise GFF4Error(f"data offset 0x{data_offset:X} is outside the file")
        self.header = GFF4Header(
            signature=version.decode("ascii"),
            platform=platform,
            file_type=file_type,
            type_version=type_version,
            struct_count=struct_count,
            data_offset=data_offset,
        )
        return self.header

    def read_templates(self) -> list[StructTemplate]:
        if self.header is None:
            raise GFF4Error("header must be read first")
        start = self.header_size
        end = start + self.header.struct_count * STRUCT_TEMPLATE_SIZE
        if end > len(self.data):
            raise GFF4Error("struct template array exceeds file size")
        for index in range(self.header.struct_count):
            base = start + index * STRUCT_TEMPLATE_SIZE
            label = struct.unpack_from(">I", self.data, base)[0]
            field_count = self.uint32(base + 4)
            field_offset = self.uint32(base + 8)
            size = self.uint32(base + 12)
            if field_count and field_offset == 0xFFFFFFFF:
                raise GFF4Error(f"template {index} has fields but no field offset")
            fields: list[FieldDeclaration] = []
            if field_count:
                if field_offset + field_count * FIELD_DECLARATION_SIZE > len(self.data):
                    raise GFF4Error(f"field declarations of template {index} exceed file size")
                for position in range(field_count):
                    field_base = field_offset + position * FIELD_DECLARATION_SIZE
                    label_id = self.uint32(field_base)
                    type_and_flags = self.uint32(field_base + 4)
                    fields.append(
                        FieldDeclaration(
                            label=label_id,
                            type=type_and_flags & 0xFFFF,
                            flags=(type_and_flags >> 16) & 0xFFFF,
                            offset=self.uint32(field_base + 8),
                        )
                    )
            self.templates.append(
                StructTemplate(
                    index=index,
                    label=label,
                    label_tag=_tag(label),
                    size=size,
                    fields=tuple(fields),
                )
            )
        return self.templates

    def template_by_index(self, index: int) -> StructTemplate:
        if not 0 <= index < len(self.templates):
            raise GFF4Error(f"struct template index out of range: {index}")
        return self.templates[index]

    def _resolve(self, position: int, is_reference: bool) -> int | None:
        if not is_reference:
            return position
        relative = self.uint32(position)
        if relative == 0xFFFFFFFF:
            return None
        return self.header.data_offset + relative

    def _string(self, position: int) -> str:
        length = self.uint32(position)
        start = position + 4
        end = start + length * 2
        if end > len(self.data):
            raise GFF4Error(f"string at 0x{position:X} exceeds file size")
        return self.data[start:end].decode("utf-16-le", "replace")

    def _ascii_string(self, position: int) -> str:
        length = self.uint32(position)
        start = position + 4
        end = start + length
        if end > len(self.data):
            raise GFF4Error(f"ASCII string at 0x{position:X} exceeds file size")
        return self.data[start:end].decode("ascii", "replace")

    def _scalar(self, field: FieldDeclaration, position: int) -> object:
        if field.type == 14:
            relative = self.uint32(position)
            if relative == 0xFFFFFFFF:
                return ""
            return self._string(self.header.data_offset + relative)
        if field.type == 20:
            return self._ascii_string(position)
        if field.type == 17:
            strref = self.uint32(position)
            text_relative = self.uint32(position + 4)
            if text_relative in (0, 0xFFFFFFFF):
                return {"strref": strref, "text": ""}
            # GFF4 fixed tlkString fields are 8 bytes: talk-table id followed by
            # a data-relative pointer to the UTF-16 string (same as string
            # fields, where a 0xFFFFFFFF pointer means no text).  The string is
            # not inline: the struct template size is fixed.
            return {"strref": strref, "text": self._string(self.header.data_offset + text_relative)}
        size = TYPE_SIZES.get(field.type)
        if size is None:
            raise GFF4Error(f"unsupported scalar type {field.type} ({field.type_name})")
        if position + size > len(self.data):
            raise GFF4Error(f"scalar at 0x{position:X} exceeds file size")
        if field.type in (0, 2, 4, 6):
            return int.from_bytes(self.data[position : position + size], "little", signed=False)
        if field.type in (1, 3, 5, 7):
            return int.from_bytes(self.data[position : position + size], "little", signed=True)
        if field.type == 18:
            return int.from_bytes(self.data[position : position + size], "little", signed=True) / 65536.0
        if field.type == 8:
            return struct.unpack_from("<f", self.data, position)[0]
        if field.type == 9:
            return struct.unpack_from("<d", self.data, position)[0]
        if field.type == 10:
            return list(struct.unpack_from("<3f", self.data, position))
        if field.type in (12, 13, 15):
            return list(struct.unpack_from("<4f", self.data, position))
        if field.type == 16:
            return list(struct.unpack_from("<16f", self.data, position))
        raise GFF4Error(f"unsupported scalar type {field.type}")

    def _direct_scalar(self, field: FieldDeclaration, position: int) -> object:
        """Decode a scalar whose data position is already resolved.

        Generic values store the payload position directly instead of a
        relative string pointer, so string and talk-string payloads are read
        in place here.
        """

        if field.type == 14:
            return self._string(position)
        if field.type == 20:
            return self._ascii_string(position)
        if field.type == 17:
            strref = self.uint32(position)
            return {"strref": strref, "text": self._string(position + 4)}
        size = TYPE_SIZES.get(field.type)
        if size is None:
            raise GFF4Error(f"unsupported generic scalar type {field.type} ({field.type_name})")
        if position + size > len(self.data):
            raise GFF4Error(f"generic scalar at 0x{position:X} exceeds file size")
        if field.type in (0, 2, 4, 6):
            return int.from_bytes(self.data[position : position + size], "little", signed=False)
        if field.type in (1, 3, 5, 7):
            return int.from_bytes(self.data[position : position + size], "little", signed=True)
        if field.type == 18:
            return int.from_bytes(self.data[position : position + size], "little", signed=True) / 65536.0
        if field.type == 8:
            return struct.unpack_from("<f", self.data, position)[0]
        if field.type == 9:
            return struct.unpack_from("<d", self.data, position)[0]
        if field.type == 10:
            return list(struct.unpack_from("<3f", self.data, position))
        if field.type in (12, 13, 15):
            return list(struct.unpack_from("<4f", self.data, position))
        if field.type == 16:
            return list(struct.unpack_from("<16f", self.data, position))
        raise GFF4Error(f"unsupported generic scalar type {field.type}")

    def _generic_struct(
        self,
        field: FieldDeclaration,
        absolute: int,
        depth: int,
        skip_labels: frozenset[int] = frozenset(),
    ) -> Struct:
        """Decode a ``generic`` field into a synthetic struct.

        Each generic element is a ``(typeAndFlags, payload)`` pair. When the
        parent field is a reference, the payload word is a relative pointer to
        the decoded data; otherwise the payload follows the type word inline.
        Labels are the element indices, matching the public reader behaviour.
        """

        if depth > MAX_DEPTH:
            raise GFF4Error("generic nesting exceeds the depth limit")
        if field.is_list:
            position = self._resolve(absolute, True)
            if position is None:
                return Struct(template_index=-1, label=0, label_tag=None, fields=())
            count = self.uint32(position)
            if count > self.max_elements:
                raise GFF4Error(f"generic list with {count} elements exceeds the element limit")
            start = position + 4
        else:
            # A non-list generic keeps the field position itself; the
            # reference flag applies to each element payload, not to the
            # containing field.
            count = 1
            start = absolute
        fields: list[FieldValue] = []
        for index in range(count):
            element = start + index * GENERIC_SIZE
            type_and_flags = self.uint32(element)
            element_type = type_and_flags & 0xFFFF
            element_flags = (type_and_flags >> 16) & 0xFFFF
            data_position = element + 4
            if field.is_reference:
                relative = self.uint32(data_position)
                if relative == 0xFFFFFFFF:
                    fields.append(
                        FieldValue(
                            label=index,
                            label_tag=None,
                            type=element_type,
                            type_name=TYPE_NAMES.get(element_type, f"unknown_{element_type}"),
                            is_list=bool(element_flags & FLAG_LIST),
                            value=None,
                        )
                    )
                    continue
                data_position = self.header.data_offset + relative
            declaration = FieldDeclaration(
                label=index,
                type=element_type,
                flags=element_flags,
                offset=0,
            )
            if declaration.is_struct:
                value = self._struct_field(declaration, data_position, depth + 1, skip_labels)
                type_name = "struct"
            else:
                value = self._direct_scalar(declaration, data_position)
                type_name = declaration.type_name
            fields.append(
                FieldValue(
                    label=index,
                    label_tag=None,
                    type=element_type,
                    type_name=type_name,
                    is_list=declaration.is_list,
                    value=value,
                )
            )
        return Struct(template_index=-1, label=0, label_tag=None, fields=tuple(fields))

    def _struct_at(
        self,
        template_index: int,
        position: int,
        depth: int,
        *,
        include_labels: set[int] | None = None,
        skip_labels: frozenset[int] = frozenset(),
    ) -> Struct:
        if depth > MAX_DEPTH:
            raise GFF4Error("struct nesting exceeds the depth limit")
        template = self.templates[template_index]
        fields: list[FieldValue] = []
        for field in template.fields:
            if include_labels is not None and field.label not in include_labels:
                continue
            if field.label in skip_labels:
                continue
            absolute = position + field.offset
            if field.type == 65535:
                value = self._generic_struct(field, absolute, depth + 1, skip_labels)
                type_name = "generic"
                is_list = field.is_list
            elif field.is_struct:
                value = self._struct_field(field, absolute, depth + 1, skip_labels)
                type_name = "struct"
                is_list = field.is_list
            else:
                value, is_list = self._scalar_field(field, absolute)
                type_name = field.type_name
            fields.append(
                FieldValue(
                    label=field.label,
                    label_tag=_tag(field.label),
                    type=field.type,
                    type_name=type_name,
                    is_list=is_list,
                    value=value,
                    label_name=_label_name(field.label),
                )
            )
        return Struct(
            template_index=template_index,
            label=template.label,
            label_tag=template.label_tag,
            fields=tuple(fields),
            position=position,
        )

    def _struct_field(
        self,
        field: FieldDeclaration,
        absolute: int,
        depth: int,
        skip_labels: frozenset[int] = frozenset(),
    ) -> object:
        template_index = field.type
        if field.is_list:
            position = self._resolve(absolute, field.is_reference)
            if position is None:
                return []
            if field.is_reference:
                # A reference list points directly at the count-prefixed
                # block; each element is itself a relative pointer. Generic
                # reference lists use the same single indirection.
                block = position
            else:
                # An inline list stores a relative pointer to the
                # count-prefixed block, whose elements follow in place.
                relative = self.uint32(position)
                if relative == 0xFFFFFFFF:
                    return []
                block = self.header.data_offset + relative
            count = self.uint32(block)
            if count > self.max_elements:
                raise GFF4Error(f"list with {count} elements exceeds the element limit")
            start = block + 4
            template = self.template_by_index(template_index)
            element_size = 4 if field.is_reference else template.size
            items = []
            for index in range(count):
                element = start + index * element_size
                target = self._resolve(element, field.is_reference)
                items.append(
                    None
                    if target is None
                    else self._struct_at(template_index, target, depth, skip_labels=skip_labels)
                )
            return items
        target = self._resolve(absolute, field.is_reference)
        if target is None:
            return None
        return self._struct_at(template_index, target, depth, skip_labels=skip_labels)

    def _scalar_field(self, field: FieldDeclaration, absolute: int) -> tuple[object, bool]:
        if field.is_list:
            position = self._resolve(absolute, field.is_reference)
            if position is None:
                return [], True
            relative = self.uint32(position)
            if relative == 0xFFFFFFFF:
                return [], True
            block = self.header.data_offset + relative
            count = self.uint32(block)
            if count > self.max_elements:
                raise GFF4Error(f"list with {count} elements exceeds the element limit")
            # Lists of strings store one u32 relative offset per element; the
            # element itself is not a struct, so it has no fixed template size.
            if field.type == 14:
                size = 4
            elif field.type in (17, 20):
                raise GFF4Error(f"unsupported list element type {field.type} ({field.type_name})")
            else:
                size = TYPE_SIZES.get(field.type)
            if size is None:
                raise GFF4Error(f"unsupported list element type {field.type} ({field.type_name})")
            start = block + 4
            if start + count * size > len(self.data):
                raise GFF4Error("list data exceeds file size")
            items = []
            for index in range(count):
                items.append(self._scalar(field, start + index * size))
            return items, True
        position = self._resolve(absolute, field.is_reference)
        if position is None:
            return None, False
        return self._scalar(field, position), False


def read_gff4_structure_bytes(data: bytes) -> tuple[GFF4Header, tuple[StructTemplate, ...]]:
    """Read header and templates from an in-memory GFF V4.0 payload."""

    reader = _Reader(data)
    header = reader.read_header()
    templates = reader.read_templates()
    return header, tuple(templates)


def read_gff4_structure(path: str | Path) -> tuple[GFF4Header, tuple[StructTemplate, ...]]:
    """Read only the header and struct templates of a GFF V4.0 file.

    Large files (for example area layouts) can contain lists with hundreds of
    thousands of elements. This entry point exposes their schema without
    decoding any value.
    """

    return read_gff4_structure_bytes(Path(path).read_bytes())


def read_gff4_selected_bytes(
    data: bytes,
    include: set[int] | None = None,
    skip: frozenset[int] = frozenset(),
) -> GFF4File:
    """Read selected top-level fields from an in-memory GFF V4.0 payload."""

    reader = _Reader(data)
    header = reader.read_header()
    templates = reader.read_templates()
    top_level = reader._struct_at(
        0,
        header.data_offset,
        0,
        include_labels=include,
        skip_labels=skip,
    )
    return GFF4File(header=header, templates=tuple(templates), top_level=top_level)


def read_gff4_selected(
    path: str | Path,
    include: set[int] | None = None,
    skip: frozenset[int] = frozenset(),
) -> GFF4File:
    """Read only selected top-level fields, skipping expensive nested lists.

    ``include`` limits the top-level struct to the given field labels; nested
    structs keep all their fields. ``skip`` removes field labels at any depth,
    which lets callers read area metadata without decoding navigation grids
    that can contain hundreds of thousands of cells.
    """

    return read_gff4_selected_bytes(Path(path).read_bytes(), include, skip)


def read_gff4_bytes(data: bytes, max_elements: int = MAX_ELEMENTS) -> GFF4File:
    """Read the structure of one in-memory GFF V4 payload.

    ``max_elements`` raises the safety limit for legitimate very large lists
    such as the string list of a talk table (194.753 entries in the shipped
    ``singleplayer_en-us.tlk``).
    """

    reader = _Reader(data, max_elements)
    header = reader.read_header()
    templates = reader.read_templates()
    top_level = reader._struct_at(0, header.data_offset, 0)
    return GFF4File(header=header, templates=tuple(templates), top_level=top_level)


def read_gff4(path: str | Path, max_elements: int = MAX_ELEMENTS) -> GFF4File:
    """Read the structure of one GFF V4 file without modifying it."""

    return read_gff4_bytes(Path(path).read_bytes(), max_elements)


def locate_list(
    data: bytes,
    document: GFF4File,
    struct: Struct,
    label: int,
    max_elements: int = 10_000_000,
) -> RawList | None:
    """Locate one list block without decoding its elements.

    This is used for navigation grids, where decoding millions of Python
    integers would be wasteful. The caller can read the block in bulk from the
    returned offset and element size.
    """

    if struct.template_index < 0:
        return None
    template = document.template_by_index(struct.template_index)
    field = next((item for item in template.fields if item.label == label), None)
    if field is None or not field.is_list:
        return None

    absolute = struct.position + field.offset
    # Both inline and reference lists store a relative pointer to a
    # count-prefixed block at the field position. They differ only in how the
    # elements inside the block are encoded (inline vs relative pointers).
    relative = int.from_bytes(data[absolute : absolute + 4], "little")
    if relative == 0xFFFFFFFF:
        return None
    block = document.header.data_offset + relative
    count = int.from_bytes(data[block : block + 4], "little")
    if count > max_elements:
        raise GFF4Error(f"list with {count} elements exceeds the caller limit")

    if field.type == 65535:
        element_size = GENERIC_SIZE
    elif field.is_struct:
        element_size = 4 if field.is_reference else document.template_by_index(field.type).size
    elif field.type == 14:
        element_size = 4
    else:
        element_size = TYPE_SIZES.get(field.type)
        if element_size is None:
            raise GFF4Error(f"unsupported list element type {field.type} ({field.type_name})")

    start = block + 4
    if start + count * element_size > len(data):
        raise GFF4Error("list data exceeds file size")
    return RawList(
        label=label,
        element_type=field.type,
        element_size=element_size,
        count=count,
        offset=start,
        is_struct=field.is_struct,
        is_reference=field.is_reference,
    )


def _field_to_dict(field: FieldValue) -> dict[str, object]:
    payload: dict[str, object] = {
        "label": field.label,
        "type": field.type_name,
        "is_list": field.is_list,
    }
    if field.label_tag:
        payload["label_tag"] = field.label_tag
    if field.label_name:
        payload["name"] = field.label_name
    if isinstance(field.value, Struct):
        payload["struct"] = _struct_to_dict(field.value)
    elif isinstance(field.value, list) and field.value and isinstance(field.value[0], (Struct, type(None))):
        payload["structs"] = [None if item is None else _struct_to_dict(item) for item in field.value]
    elif isinstance(field.value, (str, int, float)) or field.value is None:
        payload["value"] = field.value
    elif isinstance(field.value, list):
        payload["values"] = field.value
    else:
        payload["value"] = field.value
    return payload


def _struct_to_dict(value: Struct) -> dict[str, object]:
    payload: dict[str, object] = {"template": value.template_index, "label": value.label}
    if value.label_tag:
        payload["label_tag"] = value.label_tag
    payload["fields"] = [_field_to_dict(field) for field in value.fields]
    return payload


def to_dict(document: GFF4File) -> dict[str, object]:
    header = document.header
    return {
        "header": {
            "signature": header.signature,
            "platform": header.platform,
            "file_type": header.file_type,
            "type_version": header.type_version,
            "struct_templates": header.struct_count,
            "data_offset": header.data_offset,
        },
        "templates": [
            {
                "index": template.index,
                "label": template.label,
                "label_tag": template.label_tag,
                "size": template.size,
                "field_count": len(template.fields),
                "fields": [
                    {
                        "label": field.label,
                        "label_tag": _tag(field.label),
                        "type": field.type,
                        "type_name": field.type_name,
                        "is_list": field.is_list,
                        "is_struct": field.is_struct,
                        "is_reference": field.is_reference,
                        "offset": field.offset,
                    }
                    for field in template.fields
                ],
            }
            for template in document.templates
        ],
        "top_level": _struct_to_dict(document.top_level),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inspect GFF V4.0/V4.1 structure without modifying it")
    parser.add_argument("path", type=Path)
    parser.add_argument("--pretty", action="store_true")
    args = parser.parse_args(argv)
    document = read_gff4(args.path)
    print(json.dumps(to_dict(document), ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
