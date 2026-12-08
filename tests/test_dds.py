import struct

import pytest

from dao_port.dds import DDSError, decode_rgba8, read_dds_bytes


def _dds(
    *,
    width: int,
    height: int,
    fmt: str,  # "dxt1" | "dxt5" | "argb4444" | "argb8888"
    mipmap_count: int = 0,
    pixel_data: bytes = b"",
) -> bytes:
    """Build a minimal 128-byte DDS header followed by raw pixel data."""
    fourcc = {"dxt1": b"DXT1", "dxt5": b"DXT5"}.get(fmt, b"")
    pf_flags = 0x4 if fourcc else 0x41  # FOURCC or RGB|ALPHAPIXELS
    if fmt == "argb4444":
        bit_count, r, g, b, a = 16, 0x0F00, 0x00F0, 0x000F, 0xF000
    elif fmt == "argb8888":
        bit_count, r, g, b, a = 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000
    else:
        bit_count, r, g, b, a = 0, 0, 0, 0, 0

    out = bytearray(128)
    out[0:4] = b"DDS "
    struct.pack_into("<I", out, 4, 124)
    struct.pack_into("<I", out, 8, 0x1007)
    struct.pack_into("<I", out, 12, height)
    struct.pack_into("<I", out, 16, width)
    struct.pack_into("<I", out, 20, len(pixel_data))
    struct.pack_into("<I", out, 28, mipmap_count)
    struct.pack_into("<I", out, 76, 32)  # pixel format size
    struct.pack_into("<I", out, 80, pf_flags)
    if fourcc:
        out[84:88] = fourcc
    struct.pack_into("<I", out, 88, bit_count)
    struct.pack_into("<I", out, 92, r)
    struct.pack_into("<I", out, 96, g)
    struct.pack_into("<I", out, 100, b)
    struct.pack_into("<I", out, 104, a)
    return bytes(out) + pixel_data


def _dxt1_block(color0: int, color1: int, indices: int) -> bytes:
    return struct.pack("<HHI", color0, color1, indices)


def test_decodes_dxt1_opaque() -> None:
    # 4x4, color0=red(0xF800), color1=green(0x07E0), all index 0 -> all red.
    payload = _dds(width=4, height=4, fmt="dxt1", pixel_data=_dxt1_block(0xF800, 0x07E0, 0))
    texture = read_dds_bytes(payload)
    assert texture.header.format == "dxt1"
    assert texture.header.width == 4 and texture.header.height == 4
    rgba = decode_rgba8(texture)
    assert len(rgba) == 64
    # (0,0) is index 0 -> color0 = pure red, opaque.
    assert tuple(rgba[0:4]) == (255, 0, 0, 255)


def test_digest_false_skips_the_block_decode() -> None:
    payload = _dds(width=4, height=4, fmt="dxt1", pixel_data=_dxt1_block(0xF800, 0x07E0, 0))
    skipped = read_dds_bytes(payload, digest=False)
    assert skipped.digest == 0
    assert skipped.header.width == 4 and skipped.header.height == 4
    decoded = read_dds_bytes(payload)
    assert decoded.digest != 0
    # The pixels are still decodable from the payload kept by the fast path.
    assert decode_rgba8(skipped) == decode_rgba8(decoded)


def test_decodes_dxt1_transparent_punchthrough() -> None:
    # color0 <= color1 selects the transparent palette; index 3 is transparent.
    payload = _dds(width=4, height=4, fmt="dxt1", pixel_data=_dxt1_block(0, 0xFFFF, 3))
    rgba = decode_rgba8(read_dds_bytes(payload))
    assert tuple(rgba[0:4]) == (0, 0, 0, 0)


def test_decodes_dxt5_alpha() -> None:
    # alpha0=0, alpha1=255, indices all 0 -> alpha 0; color part red opaque.
    block = bytes([0, 255]) + b"\x00" * 6 + _dxt1_block(0xF800, 0x07E0, 0)
    payload = _dds(width=4, height=4, fmt="dxt5", pixel_data=block)
    rgba = decode_rgba8(read_dds_bytes(payload))
    assert tuple(rgba[0:4]) == (255, 0, 0, 0)


def test_decodes_uncompressed_argb4444() -> None:
    # 1x1, value 0x1234 -> A=1,R=2,G=3,B=4, each expanded to 0xNN.
    payload = _dds(width=1, height=1, fmt="argb4444", pixel_data=struct.pack("<H", 0x1234))
    rgba = decode_rgba8(read_dds_bytes(payload))
    assert tuple(rgba[0:4]) == (0x22, 0x33, 0x44, 0x11)


def test_decodes_uncompressed_argb8888() -> None:
    payload = _dds(width=1, height=1, fmt="argb8888", pixel_data=struct.pack("<I", 0xAABBCCDD))
    rgba = decode_rgba8(read_dds_bytes(payload))
    # R=0xBB, G=0xCC, B=0xDD, A=0xAA
    assert tuple(rgba[0:4]) == (0xBB, 0xCC, 0xDD, 0xAA)


def test_rejects_non_dds() -> None:
    with pytest.raises(DDSError, match="not a DDS payload"):
        read_dds_bytes(b"\x00" * 128)


def test_rejects_truncated() -> None:
    payload = _dds(width=4, height=4, fmt="dxt1", pixel_data=_dxt1_block(0xF800, 0x07E0, 0))
    with pytest.raises(DDSError, match="truncated"):
        read_dds_bytes(payload[:-4])  # header intact, block cut short


def test_digest_is_deterministic() -> None:
    payload = _dds(width=4, height=4, fmt="dxt1", pixel_data=_dxt1_block(0xF800, 0x07E0, 0))
    first = read_dds_bytes(payload)
    second = read_dds_bytes(payload)
    assert first.digest == second.digest
    assert isinstance(first.digest, int)
