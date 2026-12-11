"""ARL static physics: the PhysX ``NXUSTREAM`` object table.

The ARL keeps a serialized PhysX scene (Ageia/PhysX 2.x *NxuStream*) in
``3020 -> 3110 -> 3744 -> 3745``. The blob opens with

    u32 total size, u32 payload size, "NXUSTREAM\\0", u32 version, u32 count

and then a sequence of records built from two markers:

    ef cd ab 00   record marker
    u32 type      9 TriangleMesh, 38 Box/Capsule, 41 Actor, 95 Scene, 99 Physics
    u32 size      length of the whole record, header and name included
    67 45 23 01   0x01234567 header marker
    u32 nameLen
    name (ASCII, NUL-terminated)

Measured on ``lak401d``: 2,367 records — 1,873 ``Actor_#``, 246
``TriangleMesh_#``, 246 ``Box``/``Capsule``, one ``Scene_0`` and one ``Physics``.
Collision objects are named after the room meshes they belong to
(``ColNWBox_TVI_smwall_01_0_#``, ``ColNWCapsule_Tvi_pil_09_0_#``), so the physics
is keyed by the same names the level geometry uses.

The per-shape payloads are **not** decoded yet: the ``TriangleMesh`` payload does
not contain plain float coordinates at its start, so the vertex/index layout
still has to be worked out. This module only exposes the verified object table.
"""

from __future__ import annotations

import re
import struct
from dataclasses import dataclass

RECORD_MARKER = b"\xef\xcd\xab\x00"
HEADER_MARKER = 0x01234567
STREAM_MAGIC = b"NXUSTREAM"

TYPE_TRIANGLE_MESH = 9
TYPE_BOX_OR_CAPSULE = 38
TYPE_ACTOR = 41
TYPE_SCENE = 95
TYPE_PHYSICS = 99

#: Object names are ASCII identifiers; anything else is a false marker match in
#: the binary payload (random bytes can spell the marker too).
NAME_PATTERN = re.compile(r"^[A-Za-z0-9_.:\- ]{1,64}$")

TYPE_NAMES = {
    TYPE_TRIANGLE_MESH: "triangle-mesh",
    TYPE_BOX_OR_CAPSULE: "box/capsule",
    TYPE_ACTOR: "actor",
    TYPE_SCENE: "scene",
    TYPE_PHYSICS: "physics",
}


class PhysicsStreamError(ValueError):
    """Raised when the blob is not an NxuStream or its table is unreadable."""


@dataclass(frozen=True)
class PhysicsObject:
    """One record of the NxuStream object table."""

    offset: int
    type_id: int
    size: int
    name: str

    @property
    def type_name(self) -> str:
        return TYPE_NAMES.get(self.type_id, f"type-{self.type_id}")


def is_nxu_stream(blob: bytes) -> bool:
    return len(blob) > 18 and blob[8:17] == STREAM_MAGIC


def stream_header(blob: bytes) -> dict[str, int]:
    """Size/version/count words of the stream header."""
    if not is_nxu_stream(blob):
        raise PhysicsStreamError("not an NxuStream blob")
    return {
        "total_size": struct.unpack_from("<I", blob, 0)[0],
        "payload_size": struct.unpack_from("<I", blob, 4)[0],
        "version": struct.unpack_from("<I", blob, 18)[0],
        "count": struct.unpack_from("<I", blob, 22)[0],
    }


def parse_objects(blob: bytes) -> list[PhysicsObject]:
    """Walk the record table (marker + type + size + 0x01234567 + name)."""
    if not is_nxu_stream(blob):
        raise PhysicsStreamError("not an NxuStream blob")
    objects: list[PhysicsObject] = []
    position = 0
    limit = len(blob)
    while True:
        start = blob.find(RECORD_MARKER, position)
        if start < 0 or start + 20 > limit:
            break
        type_id, size = struct.unpack_from("<II", blob, start + 4)
        if struct.unpack_from("<I", blob, start + 12)[0] == HEADER_MARKER:
            name_length = struct.unpack_from("<I", blob, start + 16)[0]
            end = start + 20 + name_length
            if 0 < name_length <= 64 and end <= limit:
                raw = blob[start + 20 : end].split(b"\x00", 1)[0]
                name = raw.decode("latin-1")
                if NAME_PATTERN.match(name):
                    objects.append(PhysicsObject(start, type_id, size, name))
                    position = start + 4
                    continue
        position = start + 4
    return objects


def summarise(objects: list[PhysicsObject]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for entry in objects:
        counts[entry.type_name] = counts.get(entry.type_name, 0) + 1
    return counts
