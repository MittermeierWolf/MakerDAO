#!/usr/bin/env python3
"""Scan Dragon Age Scaleform ``.gfx`` UI movies.

A ``.gfx`` is a ``CFX`` container: an 8-byte header (``CFX``, version byte,
32-bit decompressed size) followed by a zlib stream. The payload is a *headerless
SWF*: the frame RECT starts at byte 0, followed by frame rate (8.8 fixed), frame
count, and a normal SWF tag stream (standard tags plus GFx extensions >= 1000).

Usage:

    PYTHONPATH=src .venv/bin/python native/tools/scan_gfx.py "<root>"
    PYTHONPATH=src .venv/bin/python native/tools/scan_gfx.py "<root>" --gfx mainmenu.gfx
"""

from __future__ import annotations

import argparse
import struct
import zlib
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

from dao_port.resource_manager import ResourceManager

TAG_NAMES = {
    0: "End",
    1: "ShowFrame",
    2: "DefineShape",
    4: "PlaceObject",
    5: "RemoveObject",
    6: "DefineBits",
    7: "DefineButton",
    9: "SetBackgroundColor",
    12: "DoAction",
    20: "DefineBitsLossless",
    21: "DefineBitsJPEG2",
    22: "DefineShape2",
    24: "Protect",
    26: "PlaceObject2",
    28: "RemoveObject2",
    32: "DefineShape3",
    33: "DefineText2",
    35: "DefineBitsJPEG3",
    36: "DefineBitsLossless2",
    37: "DefineEditText",
    39: "DefineSprite",
    43: "FrameLabel",
    48: "DefineFont2",
    56: "ExportAssets",
    59: "DoInitAction",
    69: "FileAttributes",
    70: "PlaceObject3",
    71: "ImportAssets2",
    73: "DefineFontAlignZones",
    74: "CSMTextSettings",
    75: "DefineFont3",
    76: "SymbolClass",
    77: "Metadata",
    83: "DefineShape4",
    84: "DefineMorphShape2",
    86: "DefineSceneAndFrameLabelData",
    87: "DefineBinaryData",
    88: "DefineFontName",
    1000: "GfxExporterInfo",
    1001: "GfxExternalImage",
    1002: "GfxFontTexture",
    1003: "GfxGradient",
    1004: "GfxImage",
    1005: "GfxVideo",
}

# Tags that matter for a static UI frame.
SUMMARY_TAGS = {
    "DefineShape": 2,
    "DefineShape2": 22,
    "DefineShape3": 32,
    "DefineShape4": 83,
    "DefineSprite": 39,
    "PlaceObject2": 26,
    "PlaceObject3": 70,
    "DefineEditText": 37,
    "DefineFont2": 48,
    "DefineFont3": 75,
    "GfxExternalImage": 1001,
}


class GfxError(ValueError):
    """Raised when a ``.gfx`` payload cannot be decoded."""


@dataclass(frozen=True)
class MovieHeader:
    version: int
    fps: float
    frames: int
    tags_offset: int
    decompressed_size: int


def decompress_cfx(data: bytes) -> bytes:
    """Unwrap the ``CFX`` container into the headerless SWF body."""
    if len(data) < 8 or data[:3] != b"CFX":
        raise GfxError("not a CFX payload")
    try:
        return zlib.decompress(data[8:])
    except zlib.error as error:
        raise GfxError(f"zlib payload: {error}") from error


def read_header(data: bytes, version: int = 0) -> MovieHeader:
    body = decompress_cfx(data) if data[:3] == b"CFX" else data
    if not body:
        raise GfxError("empty movie payload")
    nbits = body[0] >> 3
    rect_bytes = (5 + 4 * nbits + 7) // 8
    pos = rect_bytes
    if pos + 4 > len(body):
        raise GfxError("truncated frame header")
    fps_raw = struct.unpack_from("<H", body, pos)[0]
    frames = struct.unpack_from("<H", body, pos + 2)[0]
    return MovieHeader(
        version=version,
        fps=fps_raw / 256.0,
        frames=frames,
        tags_offset=pos + 4,
        decompressed_size=len(body),
    )


def body_of(data: bytes) -> bytes:
    return decompress_cfx(data) if data[:3] == b"CFX" else data


def iter_tags(body: bytes, start: int) -> list[tuple[int, int, int]]:
    """Return ``(code, payload_offset, length)`` for each tag."""
    tags: list[tuple[int, int, int]] = []
    pos = start
    while pos + 2 <= len(body):
        header = struct.unpack_from("<H", body, pos)[0]
        pos += 2
        code = header >> 6
        length = header & 0x3F
        if length == 0x3F:
            if pos + 4 > len(body):
                break
            length = struct.unpack_from("<I", body, pos)[0]
            pos += 4
        if pos + length > len(body):
            break
        tags.append((code, pos, length))
        pos += length
        if code == 0:
            break
    return tags


def _cstring(body: bytes, pos: int, end: int) -> tuple[str, int]:
    stop = body.find(b"\x00", pos, end)
    if stop < 0:
        return body[pos:end].decode("utf-8", "replace"), end
    return body[pos:stop].decode("utf-8", "replace"), stop + 1


def exports(body: bytes, tags: list[tuple[int, int, int]]) -> list[str]:
    """Symbol names from ExportAssets (56) and SymbolClass (76)."""
    names: list[str] = []
    for code, start, length in tags:
        end = start + length
        if code == 56:
            if start + 2 > end:
                continue
            count = struct.unpack_from("<H", body, start)[0]
            pos = start + 2
            for _ in range(count):
                if pos + 2 > end:
                    break
                pos += 2  # character id
                name, pos = _cstring(body, pos, end)
                if name:
                    names.append(name)
        elif code == 76:
            if start + 2 > end:
                continue
            count = struct.unpack_from("<H", body, start)[0]
            pos = start + 2
            for _ in range(count):
                if pos + 2 > end:
                    break
                pos += 2  # tag id
                name, pos = _cstring(body, pos, end)
                if name:
                    names.append(name)
    return names


def tag_name(code: int) -> str:
    return TAG_NAMES.get(code, f"gfx{code}" if code >= 1000 else str(code))


def summary_line(codes: Counter[int]) -> str:
    parts = []
    for name, code in SUMMARY_TAGS.items():
        if codes.get(code):
            parts.append(f"{name}={codes[code]}")
    return " ".join(parts)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--gfx", default=None, help="detail one movie (e.g. mainmenu.gfx)")
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    if args.gfx:
        resolution = manager.resolve(args.gfx)
        if not resolution.winner:
            raise SystemExit(f"not found: {args.gfx}")
        data = manager.read_resolution(resolution)
        body = body_of(data)
        header = read_header(data)
        tags = iter_tags(body, header.tags_offset)
        codes = Counter(code for code, _, _ in tags)
        print(f"{args.gfx}\tfps={header.fps:g}\tframes={header.frames}"
              f"\tdecompressed={header.decompressed_size}\ttags={len(tags)}")
        print("  " + summary_line(codes))
        unknown = sorted({c for c in codes if c not in TAG_NAMES})
        if unknown:
            print("  unknown codes:", [f"{c} x{codes[c]}" for c in unknown])
        names = exports(body, tags)
        if names:
            print(f"  exports ({len(names)}):", ", ".join(names[:24]))
        return 0

    names = list(manager.list_extension(".gfx"))
    if args.limit:
        names = names[: args.limit]
    files = errors = total_tags = 0
    totals: Counter[int] = Counter()
    for name in names:
        resolution = manager.resolve(name)
        if not resolution.winner:
            continue
        try:
            data = manager.read_resolution(resolution)
            body = body_of(data)
            header = read_header(data)
            tags = iter_tags(body, header.tags_offset)
        except Exception as error:  # noqa: BLE001 - reported per file
            errors += 1
            print(f"error {name}: {error}")
            continue
        files += 1
        total_tags += len(tags)
        totals.update(code for code, _, _ in tags)
    print(f"files {files}  errors {errors}  tags {total_tags}")
    print("codes:", " ".join(f"{tag_name(c)}={n}" for c, n in totals.most_common(14)))
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
