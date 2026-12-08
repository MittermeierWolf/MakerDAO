from __future__ import annotations

import struct
import sys
import zlib
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "native" / "tools"))

from scan_gfx import (  # noqa: E402
    GfxError,
    decompress_cfx,
    exports,
    iter_tags,
    read_header,
    tag_name,
)


def _tag(code: int, payload: bytes) -> bytes:
    if len(payload) < 0x3F:
        return struct.pack("<H", (code << 6) | len(payload)) + payload
    return struct.pack("<H", (code << 6) | 0x3F) + struct.pack("<I", len(payload)) + payload


def _movie(tags: bytes, fps: float = 60.0, frames: int = 1) -> bytes:
    rect = b"\x00"  # nbits = 0 -> one byte
    return rect + struct.pack("<H", int(fps * 256)) + struct.pack("<H", frames) + tags


def _cfx(body: bytes) -> bytes:
    return b"CFX\x08" + struct.pack("<I", len(body)) + zlib.compress(body)


def test_decompress_cfx_roundtrip() -> None:
    body = _movie(b"")
    assert decompress_cfx(_cfx(body)) == body


def test_decompress_cfx_rejects_other_magic() -> None:
    with pytest.raises(GfxError):
        decompress_cfx(b"FWS\x08" + b"\x00" * 8)


def test_read_header() -> None:
    header = read_header(_cfx(_movie(b"", fps=60.0, frames=3)))
    assert header.fps == 60.0
    assert header.frames == 3
    assert header.tags_offset == 5
    assert header.decompressed_size == len(_movie(b""))


def test_iter_tags_short_and_end() -> None:
    body = _movie(_tag(2, b"\x01\x02\x03") + _tag(1, b"") + _tag(0, b""))
    tags = iter_tags(body, read_header(body).tags_offset)
    assert [code for code, _, _ in tags] == [2, 1, 0]
    assert tags[0][2] == 3


def test_iter_tags_long_form() -> None:
    payload = b"\xab" * 100
    body = _movie(_tag(83, payload) + _tag(0, b""))
    tags = iter_tags(body, read_header(body).tags_offset)
    assert tags[0][0] == 83 and tags[0][2] == 100


def test_exports_reads_id_then_name() -> None:
    payload = struct.pack("<H", 1) + struct.pack("<H", 7) + b"MainMenu\x00"
    body = _movie(_tag(56, payload) + _tag(0, b""))
    tags = iter_tags(body, read_header(body).tags_offset)
    assert exports(body, tags) == ["MainMenu"]


def test_exports_reads_symbol_class() -> None:
    payload = struct.pack("<H", 1) + struct.pack("<H", 9) + b"__Packages.MainMenu\x00"
    body = _movie(_tag(76, payload) + _tag(0, b""))
    tags = iter_tags(body, read_header(body).tags_offset)
    assert exports(body, tags) == ["__Packages.MainMenu"]


def test_tag_names() -> None:
    assert tag_name(39) == "DefineSprite"
    assert tag_name(1001) == "GfxExternalImage"
    assert tag_name(1234) == "gfx1234"
