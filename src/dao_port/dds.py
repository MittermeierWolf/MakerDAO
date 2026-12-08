"""Read DirectDraw Surface (``.dds``) textures used by Dragon Age: Origins PC.

The shipped textures are standard DDS files: DXT1/DXT3/DXT5 (BC1/BC2/BC3)
block-compressed, plus a few uncompressed 16-bit and 32-bit variants used by
lightmaps and atlases. This module parses the header and decodes the top mipmap
level to 8-bit RGBA in memory; it never writes to the installation and never
touches any payload beyond the level it is asked to decode.

The digest is an FNV-1a 64 over the header fields and the decoded top-level
RGBA8 pixels, so Python and the native core can be compared byte-for-byte.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass
from pathlib import Path

MAGIC = b"DDS "
HEADER_SIZE = 128  # 4-byte magic + 124-byte DDS_HEADER

# DDS_PIXELFORMAT dwFlags bits.
DDPF_ALPHAPIXELS = 0x1
DDPF_ALPHA = 0x2
DDPF_FOURCC = 0x4
DDPF_RGB = 0x40
DDPF_LUMINANCE = 0x20000

# DXT formats encoded in dwFourCC.
FOURCC_DXT1 = b"DXT1"
FOURCC_DXT3 = b"DXT3"
FOURCC_DXT5 = b"DXT5"

# DDS_HEADER dwCaps/dwCaps2 bits.
DDSCAPS_MIPMAP = 0x400000
DDSCAPS_COMPLEX = 0x8


class DDSError(ValueError):
    """Raised when a ``.dds`` payload is not a readable texture."""


@dataclass(frozen=True)
class DDSHeader:
    width: int
    height: int
    mipmap_count: int
    format: str  # "dxt1" | "dxt3" | "dxt5" | "uncompressed"
    fourcc: str  # "DXT1" etc., empty for uncompressed
    bit_count: int
    red_mask: int
    green_mask: int
    blue_mask: int
    alpha_mask: int
    pitch_or_linear_size: int

    def to_dict(self) -> dict[str, object]:
        return {
            "width": self.width,
            "height": self.height,
            "mipmap_count": self.mipmap_count,
            "format": self.format,
            "fourcc": self.fourcc,
            "bit_count": self.bit_count,
            "red_mask": self.red_mask,
            "green_mask": self.green_mask,
            "blue_mask": self.blue_mask,
            "alpha_mask": self.alpha_mask,
            "pitch_or_linear_size": self.pitch_or_linear_size,
        }


@dataclass(frozen=True)
class DDS:
    header: DDSHeader
    data: bytes  # pixel bytes after the 128-byte header
    digest: int

    @property
    def width(self) -> int:
        return self.header.width

    @property
    def height(self) -> int:
        return self.header.height

    def to_dict(self) -> dict[str, object]:
        return {
            "header": self.header.to_dict(),
            "digest": f"{self.digest:016x}",
        }


def _u32le(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def _parse_header(data: bytes) -> DDSHeader:
    if len(data) < HEADER_SIZE or data[:4] != MAGIC:
        raise DDSError("not a DDS payload (missing 'DDS ' magic)")
    width = _u32le(data, 16)
    height = _u32le(data, 12)
    mipmap_count = _u32le(data, 28)
    pf_flags = _u32le(data, 80)
    bit_count = _u32le(data, 88)
    red_mask = _u32le(data, 92)
    green_mask = _u32le(data, 96)
    blue_mask = _u32le(data, 100)
    alpha_mask = _u32le(data, 104)
    pitch_or_linear_size = _u32le(data, 20)
    if width == 0 or height == 0:
        raise DDSError("DDS payload has a zero dimension")

    if pf_flags & DDPF_FOURCC:
        fourcc = data[84:88]
        if fourcc == FOURCC_DXT1:
            fmt = "dxt1"
        elif fourcc == FOURCC_DXT3:
            fmt = "dxt3"
        elif fourcc == FOURCC_DXT5:
            fmt = "dxt5"
        else:
            raise DDSError(f"unsupported DDS fourcc {fourcc!r}")
        return DDSHeader(
            width=width,
            height=height,
            mipmap_count=mipmap_count,
            format=fmt,
            fourcc=fourcc.decode("ascii"),
            bit_count=bit_count,
            red_mask=0,
            green_mask=0,
            blue_mask=0,
            alpha_mask=0,
            pitch_or_linear_size=pitch_or_linear_size,
        )
    if pf_flags & (DDPF_RGB | DDPF_LUMINANCE | DDPF_ALPHA | DDPF_ALPHAPIXELS):
        return DDSHeader(
            width=width,
            height=height,
            mipmap_count=mipmap_count,
            format="uncompressed",
            fourcc="",
            bit_count=bit_count,
            red_mask=red_mask,
            green_mask=green_mask,
            blue_mask=blue_mask,
            alpha_mask=alpha_mask,
            pitch_or_linear_size=pitch_or_linear_size,
        )
    raise DDSError("DDS payload has no readable pixel format")


def _surface_size(header: DDSHeader) -> int:
    """Byte length of the top-level mip surface for a block or linear format."""
    if header.format in ("dxt1", "dxt3", "dxt5"):
        block_bytes = 8 if header.format == "dxt1" else 16
        blocks_x = (header.width + 3) // 4
        blocks_y = (header.height + 3) // 4
        return blocks_x * blocks_y * block_bytes
    return header.width * header.height * (header.bit_count // 8)


def _rgb565(value: int) -> tuple[int, int, int]:
    r5 = (value >> 11) & 0x1F
    g6 = (value >> 5) & 0x3F
    b5 = value & 0x1F
    r8 = (r5 << 3) | (r5 >> 2)
    g8 = (g6 << 2) | (g6 >> 4)
    b8 = (b5 << 3) | (b5 >> 2)
    return r8, g8, b8


def _decode_dxt1_color_block(block: bytes, width: int, height: int) -> list[tuple[int, int, int, int]]:
    """Return ``width*height`` RGBA tuples for one DXT1 colour block region."""
    color0 = struct.unpack_from("<H", block, 0)[0]
    color1 = struct.unpack_from("<H", block, 2)[0]
    c0 = _rgb565(color0)
    c1 = _rgb565(color1)
    if color0 > color1:
        palette = [
            (c0[0], c0[1], c0[2], 255),
            (c1[0], c1[1], c1[2], 255),
            ((2 * c0[0] + c1[0]) // 3, (2 * c0[1] + c1[1]) // 3, (2 * c0[2] + c1[2]) // 3, 255),
            ((c0[0] + 2 * c1[0]) // 3, (c0[1] + 2 * c1[1]) // 3, (c0[2] + 2 * c1[2]) // 3, 255),
        ]
    else:
        palette = [
            (c0[0], c0[1], c0[2], 255),
            (c1[0], c1[1], c1[2], 255),
            ((c0[0] + c1[0]) // 2, (c0[1] + c1[1]) // 2, (c0[2] + c1[2]) // 2, 255),
            (0, 0, 0, 0),
        ]
    bits = struct.unpack_from("<I", block, 4)[0]
    pixels: list[tuple[int, int, int, int]] = []
    for index in range(width * height):
        selector = (bits >> (2 * index)) & 0x3
        pixels.append(palette[selector])
    return pixels


def _decode_dxt1(header: DDSHeader, data: bytes) -> bytes:
    out = bytearray(header.width * header.height * 4)
    blocks_x = (header.width + 3) // 4
    for by in range((header.height + 3) // 4):
        for bx in range(blocks_x):
            block = data[(by * blocks_x + bx) * 8 : (by * blocks_x + bx) * 8 + 8]
            pixels = _decode_dxt1_color_block(block, 4, 4)
            for py in range(4):
                for px in range(4):
                    x = bx * 4 + px
                    y = by * 4 + py
                    if x >= header.width or y >= header.height:
                        continue
                    r, g, b, a = pixels[py * 4 + px]
                    offset = (y * header.width + x) * 4
                    out[offset : offset + 4] = bytes((r, g, b, a))
    return bytes(out)


def _decode_dxt3_alpha(block: bytes) -> list[int]:
    """Explicit 4-bit alpha for a 4x4 block (8 bytes at the block start)."""
    alphas: list[int] = []
    for row in range(4):
        value = struct.unpack_from("<H", block, row * 2)[0]
        for col in range(4):
            nibble = (value >> (4 * col)) & 0xF
            alphas.append((nibble << 4) | nibble)
    return alphas


def _decode_dxt5_alpha(block: bytes) -> list[int]:
    alpha0 = block[0]
    alpha1 = block[1]
    if alpha0 > alpha1:
        table = [
            alpha0,
            alpha1,
            (6 * alpha0 + alpha1) // 7,
            (5 * alpha0 + 2 * alpha1) // 7,
            (4 * alpha0 + 3 * alpha1) // 7,
            (3 * alpha0 + 4 * alpha1) // 7,
            (2 * alpha0 + 5 * alpha1) // 7,
            (alpha0 + 6 * alpha1) // 7,
        ]
    else:
        table = [
            alpha0,
            alpha1,
            (4 * alpha0 + alpha1) // 5,
            (3 * alpha0 + 2 * alpha1) // 5,
            (2 * alpha0 + 3 * alpha1) // 5,
            (alpha0 + 4 * alpha1) // 5,
            0,
            255,
        ]
    indices = struct.unpack_from("<Q", block, 2)[0]
    alphas: list[int] = []
    for index in range(16):
        selector = (indices >> (3 * index)) & 0x7
        alphas.append(table[selector])
    return alphas


def _decode_blocked(header: DDSHeader, data: bytes) -> bytes:
    out = bytearray(header.width * header.height * 4)
    blocks_x = (header.width + 3) // 4
    blocks_y = (header.height + 3) // 4
    block_bytes = 16 if header.format in ("dxt3", "dxt5") else 8
    for by in range(blocks_y):
        for bx in range(blocks_x):
            base = (by * blocks_x + bx) * block_bytes
            block = data[base : base + block_bytes]
            if header.format == "dxt1":
                pixels = _decode_dxt1_color_block(block, 4, 4)
                alphas = [255] * 16
            else:
                if header.format == "dxt3":
                    alphas = _decode_dxt3_alpha(block)
                    colors = _decode_dxt1_color_block(block[8:], 4, 4)
                else:  # dxt5
                    alphas = _decode_dxt5_alpha(block)
                    colors = _decode_dxt1_color_block(block[8:], 4, 4)
                pixels = [(c[0], c[1], c[2], alphas[i]) for i, c in enumerate(colors)]
            for py in range(4):
                for px in range(4):
                    x = bx * 4 + px
                    y = by * 4 + py
                    if x >= header.width or y >= header.height:
                        continue
                    r, g, b, a = pixels[py * 4 + px]
                    offset = (y * header.width + x) * 4
                    out[offset : offset + 4] = bytes((r, g, b, a))
    return bytes(out)


def _channel_shift(mask: int) -> int:
    shift = 0
    value = mask
    while value and (value & 1) == 0:
        value >>= 1
        shift += 1
    return shift


def _channel_width(mask: int) -> int:
    if mask == 0:
        return 0
    return mask.bit_length() - _channel_shift(mask)


def _expand(value: int, width: int) -> int:
    """Expand a ``width``-bit channel value to 8 bits, replicating bits."""
    if width >= 8:
        return value >> (width - 8) if width > 8 else value
    return (value << (8 - width)) | (value >> max(0, 2 * width - 8))


def _decode_uncompressed(header: DDSHeader, data: bytes) -> bytes:
    bytes_per_pixel = header.bit_count // 8
    if bytes_per_pixel == 0:
        raise DDSError("DDS payload has a zero bit count")
    if len(data) < header.width * header.height * bytes_per_pixel:
        raise DDSError("DDS payload is truncated")
    out = bytearray(header.width * header.height * 4)
    r_shift = _channel_shift(header.red_mask)
    g_shift = _channel_shift(header.green_mask)
    b_shift = _channel_shift(header.blue_mask)
    a_shift = _channel_shift(header.alpha_mask)
    r_width = _channel_width(header.red_mask)
    g_width = _channel_width(header.green_mask)
    b_width = _channel_width(header.blue_mask)
    a_width = _channel_width(header.alpha_mask)
    for index in range(header.width * header.height):
        base = index * bytes_per_pixel
        packed = int.from_bytes(data[base : base + bytes_per_pixel], "little")
        if header.red_mask or header.green_mask or header.blue_mask:
            r = _expand((packed >> r_shift) & (header.red_mask >> r_shift), r_width) if r_width else 0
            g = _expand((packed >> g_shift) & (header.green_mask >> g_shift), g_width) if g_width else 0
            b = _expand((packed >> b_shift) & (header.blue_mask >> b_shift), b_width) if b_width else 0
        else:
            # Luminance (no colour masks): replicate the single channel.
            lum = _expand(packed & ((1 << header.bit_count) - 1), header.bit_count)
            r = g = b = lum
        a = _expand((packed >> a_shift) & (header.alpha_mask >> a_shift), a_width) if a_width else 255
        offset = index * 4
        out[offset : offset + 4] = bytes((r, g, b, a))
    return bytes(out)


def decode_rgba8(dds: DDS, level: int = 0) -> bytes:
    """Decode one mip level to tightly packed RGBA8. Only level 0 is guaranteed
    to be contiguous at the start of the payload; higher levels are not needed
    by the renderer and are not decoded here."""
    if level != 0:
        raise DDSError("only the top mip level (0) is decoded")
    header = dds.header
    size = _surface_size(header)
    if len(dds.data) < size:
        raise DDSError("DDS payload is truncated")
    if header.format == "dxt1":
        return _decode_dxt1(header, dds.data[:size])
    if header.format in ("dxt3", "dxt5"):
        return _decode_blocked(header, dds.data[:size])
    return _decode_uncompressed(header, dds.data[:size])


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest ^= byte
        digest = (digest * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _digest_text(digest: int, text: str) -> int:
    encoded = text.encode("utf-8")
    digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
    return _fnv1a64_update(digest, encoded)


def _compute_digest(header: DDSHeader, rgba: bytes) -> int:
    digest = 0xCBF29CE484222325
    digest = _fnv1a64_update(digest, struct.pack("<II", header.width, header.height))
    digest = _digest_text(digest, header.format)
    digest = _fnv1a64_update(
        digest,
        struct.pack(
            "<IIIIII",
            header.mipmap_count,
            header.bit_count,
            header.red_mask,
            header.green_mask,
            header.blue_mask,
            header.alpha_mask,
        ),
    )
    digest = _fnv1a64_update(digest, struct.pack("<I", len(rgba)))
    return _fnv1a64_update(digest, rgba)


def read_dds_bytes(data: bytes, digest: bool = True) -> DDS:
    """Read one in-memory ``.dds`` payload.

    ``digest=False`` skips decoding and the FNV-1a64 digest, for callers that
    decode the pixels themselves (the renderer): the digest costs a full
    block-decode per texture on top of the pixels.
    """
    header = _parse_header(data)
    if len(data) < HEADER_SIZE + _surface_size(header):
        raise DDSError("DDS payload is truncated")
    payload = data[HEADER_SIZE:]
    if not digest:
        return DDS(header=header, data=payload, digest=0)
    dds = DDS(header=header, data=payload, digest=0)
    rgba = decode_rgba8(dds)
    computed = _compute_digest(header, rgba)
    return DDS(header=header, data=payload, digest=computed)


def read_dds(path: str | Path) -> DDS:
    return read_dds_bytes(Path(path).read_bytes())


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a DDS texture payload")
    parser.add_argument("path", type=Path, help="path to a .dds file")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)
    texture = read_dds(args.path)
    indent = 2 if args.pretty else None
    print(json.dumps(texture.to_dict(), indent=indent, sort_keys=False))
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
