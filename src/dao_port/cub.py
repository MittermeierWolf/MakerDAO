"""Reader for Dragon Age ``.cub`` blend trees (GFF V4.0, type ``ANBT`` V1.0).

A ``.cub`` is a flat list of tree nodes; each node names a transition and points
at an ``.ani`` clip, with four integer links into the node array. The cutscene
``.cut`` stage references one ``.cub`` (``0x138f``) to stitch several clips.

Observed layout (verified across 150 files):

* ``0xfb6`` ``str``  -- tree name (matches the file stem)
* ``0xfb5`` ``list`` -- tree nodes

Node: ``0xfb8`` name (e.g. ``transition_9_8``), ``0xfb9`` ``str`` clip file
(``*.ani`` or empty for the root), ``0xfba`` ``float`` weight, ``0xfbb``
``int`` playback flags (bit 0 = NoLoop; ``(flags & 1) == 0`` loops), ``0xfbc``
first child, ``0xfbd`` child count, ``0xfbe`` parent index.  ``links`` is the
legacy four-int view of ``0xfbb..0xfbe`` used by the canonical digest; the
named fields mirror Gff4 ``AnimationTreeNode*`` field ids.
"""

from __future__ import annotations

import struct as _struct
from dataclasses import dataclass
from pathlib import Path

from .gff4 import FieldValue, Struct, read_gff4_bytes

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

_L_NAME = 0xFB6
_L_NODES = 0xFB5

_N_NAME = 0xFB8
_N_CLIP = 0xFB9
_N_WEIGHT = 0xFBA
_N_LINKS = (0xFBB, 0xFBC, 0xFBD, 0xFBE)


@dataclass(frozen=True)
class CubNode:
    name: str
    clip: str
    weight: float
    links: tuple[int, int, int, int]
    playback_flags: int = 0


@dataclass(frozen=True)
class CubTree:
    name: str
    nodes: tuple[CubNode, ...]


def _elements(field: FieldValue | None) -> list[object]:
    if field is None:
        return []
    value = field.value
    if isinstance(value, Struct):
        return [item.value for item in value.fields]
    if isinstance(value, (tuple, list)):
        return list(value)
    return []


def _text(field: FieldValue | None) -> str:
    if field is None or not isinstance(field.value, str):
        return ""
    return field.value.rstrip("\x00")


def _int(field: FieldValue | None, default: int = 0) -> int:
    if field is None:
        return default
    return int(field.value) if isinstance(field.value, int) else default


def _float(field: FieldValue | None, default: float = 0.0) -> float:
    if field is None:
        return default
    value = field.value
    return float(value) if isinstance(value, (int, float)) else default


def _read_node(node: object) -> CubNode | None:
    if not isinstance(node, Struct):
        return None
    return CubNode(
        name=_text(node.get(_N_NAME)),
        clip=_text(node.get(_N_CLIP)),
        weight=_float(node.get(_N_WEIGHT)),
        links=(
            _int(node.get(_N_LINKS[0]), -1),
            _int(node.get(_N_LINKS[1]), -1),
            _int(node.get(_N_LINKS[2]), -1),
            _int(node.get(_N_LINKS[3]), -1),
        ),
        playback_flags=_int(node.get(_N_LINKS[0]), 0),
    )


def read_cub_bytes(data: bytes) -> CubTree:
    document = read_gff4_bytes(data)
    top = document.top_level
    nodes = [
        parsed
        for parsed in (_read_node(item) for item in _elements(top.get(_L_NODES)))
        if parsed is not None
    ]
    return CubTree(name=_text(top.get(_L_NAME)), nodes=tuple(nodes))


def read_cub_file(path: str | Path) -> CubTree:
    return read_cub_bytes(Path(path).read_bytes())


def canonical_bytes(tree: CubTree) -> bytes:
    buf = bytearray()

    def put_int(value: int) -> None:
        buf.extend(_struct.pack("<i", value))

    def put_float(value: float) -> None:
        buf.extend(_struct.pack("<d", value))

    def put_str(text: str) -> None:
        encoded = text.encode("utf-8")
        put_int(len(encoded))
        buf.extend(encoded)

    put_str(tree.name)
    put_int(len(tree.nodes))
    for node in tree.nodes:
        put_str(node.name)
        put_str(node.clip)
        put_float(node.weight)
        for link in node.links:
            put_int(link)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest(tree: CubTree) -> int:
    return fnv1a64(canonical_bytes(tree))
