"""Render a first frame of a Dragon Age Scaleform ``.gfx`` movie to PNG.

Pipeline: ``CFX`` -> zlib -> headerless SWF -> tag stream. Shapes
(``DefineShape``/``2``/``3``) are decoded into filled polygons (solid fills),
sprites (``DefineSprite``) expand recursively, and ``PlaceObject2`` placements
are composed into a display list per frame. Rendering is a software even-odd
scanline fill with alpha blending; gradients, bitmap fills, strokes, text and
external images are not drawn yet (they are counted but skipped).

This is the first visible-UI milestone; it is deliberately a subset.
"""

from __future__ import annotations

import math
import re
import struct
import zlib
from dataclasses import dataclass, field, replace

CFX_MAGIC = b"CFX"

TAG_END = 0
TAG_SHOW_FRAME = 1
TAG_DEFINE_SHAPE = 2
TAG_SET_BACKGROUND = 9
TAG_DEFINE_SHAPE2 = 22
TAG_PLACE_OBJECT2 = 26
TAG_REMOVE_OBJECT2 = 28
TAG_DEFINE_SHAPE3 = 32
TAG_DEFINE_SPRITE = 39
TAG_PLACE_OBJECT3 = 70
TAG_DEFINE_SHAPE4 = 83
TAG_DEFINE_MORPH_SHAPE = 46
TAG_DEFINE_SCALE9_GRID = 78


class GfxError(ValueError):
    """Raised when a movie cannot be decoded."""


@dataclass(frozen=True)
class Matrix:
    a: float = 1.0
    b: float = 0.0
    c: float = 0.0
    d: float = 1.0
    tx: float = 0.0
    ty: float = 0.0

    def apply(self, x: float, y: float) -> tuple[float, float]:
        return (self.a * x + self.c * y + self.tx, self.b * x + self.d * y + self.ty)

    def then(self, parent: "Matrix") -> "Matrix":
        """Compose so child points are transformed first, then by ``parent``."""
        return Matrix(
            a=parent.a * self.a + parent.c * self.b,
            b=parent.b * self.a + parent.d * self.b,
            c=parent.a * self.c + parent.c * self.d,
            d=parent.b * self.c + parent.d * self.d,
            tx=parent.a * self.tx + parent.c * self.ty + parent.tx,
            ty=parent.b * self.tx + parent.d * self.ty + parent.ty,
        )


@dataclass
class FillStyle:
    color: tuple[int, int, int, int] | None  # None for gradients/bitmaps
    bitmap: int | None = None
    matrix: Matrix = field(default_factory=Matrix)
    repeat: bool = True
    gradient_kind: int = 0  # 0x10 linear, 0x12 radial, 0x13 focal
    gradient_stops: list[tuple[int, int, int, int, int]] = field(default_factory=list)
    # (ratio 0..255, r, g, b, a)


@dataclass
class Shape:
    bounds: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    complete: bool = False
    fills: list[FillStyle] = field(default_factory=list)
    # (fill style, colour, flattened polygon in twips); the style travels with
    # the polygon so a later StateNewStyles cannot re-point it at another fill.
    polygons: list[tuple[FillStyle, tuple[int, int, int, int] | None, list[tuple[float, float]]]] = field(
        default_factory=list
    )


@dataclass
class MorphShape:
    """DefineMorphShape (tag 46): start/end silhouettes and fill colours."""

    # Each entry is a list of sub-paths (points in twips), matching by index
    # between start and end.
    start_paths: list[list[tuple[float, float]]] = field(default_factory=list)
    end_paths: list[list[tuple[float, float]]] = field(default_factory=list)
    start_color: tuple[int, int, int, int] = (0, 0, 0, 255)
    end_color: tuple[int, int, int, int] = (0, 0, 0, 255)
    bounds_start: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    bounds_end: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)


@dataclass
class Placement:
    character: int = 0
    matrix: Matrix = field(default_factory=Matrix)
    ratio: int = 0
    name: str = ""
    has_character: bool = False
    has_matrix: bool = False
    has_ratio: bool = False
    has_color: bool = False
    mult_alpha: float = 1.0
    add_alpha: float = 0.0
    mult_rgb: tuple[float, float, float] = (1.0, 1.0, 1.0)
    add_rgb: tuple[float, float, float] = (0.0, 0.0, 0.0)
    clip_depth: int = 0
    blend: str = ""


@dataclass
class Sprite:
    frames: list[dict[int, Placement]] = field(default_factory=list)


class BitReader:
    def __init__(self, data: bytes, bit: int = 0) -> None:
        self.data = data
        self.bit = bit

    def read(self, count: int) -> int:
        value = 0
        for _ in range(count):
            byte_index = self.bit >> 3
            if byte_index >= len(self.data):
                raise GfxError("shape bitstream overrun")
            bit_index = 7 - (self.bit & 7)
            value = (value << 1) | ((self.data[byte_index] >> bit_index) & 1)
            self.bit += 1
        return value

    def signed(self, count: int) -> int:
        value = self.read(count)
        if count and value & (1 << (count - 1)):
            value -= 1 << count
        return value

    def align(self) -> None:
        self.bit = (self.bit + 7) & ~7

    def byte_pos(self) -> int:
        return self.bit >> 3


def _read_rect(body: bytes, pos: int) -> tuple[float, float, float, float, int]:
    nbits = body[pos] >> 3
    reader = BitReader(body, pos * 8)
    reader.read(5)
    values = [reader.signed(nbits) for _ in range(4)]
    end_bit = 5 + 4 * nbits
    byte_len = (end_bit + 7) // 8
    return values[0], values[1], values[2], values[3], pos + byte_len


def _read_matrix(body: bytes, pos: int) -> tuple[Matrix, int]:
    reader = BitReader(body, pos * 8)
    has_scale = reader.read(1)
    a = d = 1.0
    if has_scale:
        bits = reader.read(5)
        a = reader.signed(bits) / 65536.0
        d = reader.signed(bits) / 65536.0
    has_rotate = reader.read(1)
    b = c = 0.0
    if has_rotate:
        bits = reader.read(5)
        b = reader.signed(bits) / 65536.0
        c = reader.signed(bits) / 65536.0
    bits = reader.read(5)
    tx = reader.signed(bits) if bits else 0
    ty = reader.signed(bits) if bits else 0
    reader.align()
    return Matrix(a=a, b=b, c=c, d=d, tx=float(tx), ty=float(ty)), reader.byte_pos()


def _read_rgba(body: bytes, pos: int, has_alpha: bool) -> tuple[tuple[int, int, int, int], int]:
    if has_alpha:
        return (body[pos], body[pos + 1], body[pos + 2], body[pos + 3]), pos + 4
    return (body[pos], body[pos + 1], body[pos + 2], 255), pos + 3


def _read_color_transform(
    body: bytes, pos: int
) -> tuple[float, float, tuple[float, float, float], tuple[float, float, float], int]:
    """Return (alpha multiplier, alpha add, rgb multipliers, rgb adds, position)."""
    reader = BitReader(body, pos * 8)
    has_add = reader.read(1)
    has_mult = reader.read(1)
    bits = reader.read(4)
    mult_r = mult_g = mult_b = mult_a = 256
    add_r = add_g = add_b = add_a = 0
    if has_mult:
        mult_r = reader.signed(bits)
        mult_g = reader.signed(bits)
        mult_b = reader.signed(bits)
        mult_a = reader.signed(bits)
    if has_add:
        add_r = reader.signed(bits)
        add_g = reader.signed(bits)
        add_b = reader.signed(bits)
        add_a = reader.signed(bits)
    reader.align()
    return (
        mult_a / 256.0,
        add_a / 255.0,
        (mult_r / 256.0, mult_g / 256.0, mult_b / 256.0),
        (add_r / 255.0, add_g / 255.0, add_b / 255.0),
        reader.byte_pos(),
    )


def _skip_fill(body: bytes, pos: int, shape_version: int) -> int:
    kind = body[pos]
    pos += 1
    if kind == 0x00:
        _, pos = _read_rgba(body, pos, shape_version >= 3)
        return pos
    if kind in (0x10, 0x12, 0x13):
        _, pos = _read_matrix(body, pos)
        count = body[pos]
        pos += 1
        if count == 0xF0:
            (count,) = struct.unpack_from("<H", body, pos)
            pos += 2
        for _ in range(count):
            pos += 1  # ratio
            _, pos = _read_rgba(body, pos, shape_version >= 3)
        return pos
    if kind in (0x40, 0x41, 0x42, 0x43):
        pos += 2  # bitmap id
        _, pos = _read_matrix(body, pos)
        return pos
    return pos


def _skip_line(body: bytes, pos: int, shape_version: int) -> int:
    pos += 2  # width
    if shape_version >= 4:
        flags = body[pos]
        pos += 1
        if flags & 0x10:
            count = body[pos]
            pos += 1
            pos += 2 * count
        if flags & 0x08:
            pos += 4
        if flags & 0x04:
            pos += 2
        if flags & 0x20:
            pos += 3
        if flags & 0x40:
            count = body[pos]
            pos += 1
            pos += 2 * count
    elif shape_version == 3:
        _, pos = _read_rgba(body, pos, True)
    else:
        _, pos = _read_rgba(body, pos, False)
    return pos


def _read_styles(body: bytes, pos: int, version: int) -> tuple[list[FillStyle], int]:
    fill_count = body[pos]
    pos += 1
    if fill_count == 0xFF:
        (fill_count,) = struct.unpack_from("<H", body, pos)
        pos += 2
    fills: list[FillStyle] = []
    for _ in range(fill_count):
        kind = body[pos]
        if kind == 0x00:
            color, pos = _read_rgba(body, pos + 1, version >= 3)
            fills.append(FillStyle(color=color))
        else:
            fills.append(FillStyle(color=None))
            pos = _skip_fill(body, pos, version)
    line_count = body[pos]
    pos += 1
    if line_count == 0xFF:
        (line_count,) = struct.unpack_from("<H", body, pos)
        pos += 2
    for _ in range(line_count):
        pos = _skip_line(body, pos, version)
    return fills, pos


def _flatten_quad(
    out: list[tuple[float, float]],
    start: tuple[float, float],
    control: tuple[float, float],
    end: tuple[float, float],
    steps: int = 8,
) -> None:
    for step in range(1, steps + 1):
        t = step / steps
        inv = 1.0 - t
        x = inv * inv * start[0] + 2 * inv * t * control[0] + t * t * end[0]
        y = inv * inv * start[1] + 2 * inv * t * control[1] + t * t * end[1]
        out.append((x, y))


def _read_matrix_bits(reader: BitReader) -> Matrix:
    """Read a MATRIX from the bit stream (8.8 scale/rotate, twip translate)."""
    a = d = 1.0
    b = c = 0.0
    if reader.read(1):
        bits = reader.read(5)
        a = reader.signed(bits) / 65536.0
        d = reader.signed(bits) / 65536.0
    if reader.read(1):
        bits = reader.read(5)
        b = reader.signed(bits) / 65536.0
        c = reader.signed(bits) / 65536.0
    bits = reader.read(5)
    tx = float(reader.signed(bits)) if bits else 0.0
    ty = float(reader.signed(bits)) if bits else 0.0
    return Matrix(a=a, b=b, c=c, d=d, tx=tx, ty=ty)


def _read_u16_le(reader: BitReader) -> int:
    low = reader.read(8)
    high = reader.read(8)
    return low | (high << 8)


def _read_u32_le(reader: BitReader) -> int:
    b0 = reader.read(8)
    b1 = reader.read(8)
    b2 = reader.read(8)
    b3 = reader.read(8)
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24)


def _read_s16_le(reader: BitReader) -> int:
    value = _read_u16_le(reader)
    return value - 0x10000 if value & 0x8000 else value


def _read_cstring(reader: BitReader) -> str:
    chars = bytearray()
    while True:
        byte = reader.read(8)
        if byte == 0:
            break
        chars.append(byte)
    return chars.decode("utf-8", "replace")


def _parse_glyph_records(reader: BitReader, fill_bits: int, line_bits: int) -> list[list[tuple[float, float]]]:
    polygons: list[list[tuple[float, float]]] = []
    current = (0.0, 0.0)
    points: list[tuple[float, float]] = []
    fill0 = fill1 = 0

    def close() -> None:
        nonlocal points
        if len(points) >= 3:
            polygons.append(points)
        points = []

    for _ in range(20000):
        if reader.read(1) == 0:
            flags = 0
            for _bit in range(5):
                flags = (flags << 1) | reader.read(1)
            if flags == 0:
                break
            if flags & 0x01:
                bits = reader.read(5)
                current = (float(reader.signed(bits)), float(reader.signed(bits)))
                close()
            if flags & 0x02:
                fill0 = reader.read(fill_bits) if fill_bits else 0
            if flags & 0x04:
                fill1 = reader.read(fill_bits) if fill_bits else 0
            if flags & 0x08 and line_bits:
                reader.read(line_bits)
            if flags & 0x10:
                return polygons
        else:
            straight = reader.read(1)
            bits = reader.read(4)
            if straight:
                general = reader.read(1)
                vertical = 0
                if not general:
                    vertical = reader.read(1)
                dx = dy = 0
                if general or not vertical:
                    dx = reader.signed(bits + 2)
                if general or vertical:
                    dy = reader.signed(bits + 2)
                end = (current[0] + dx, current[1] + dy)
                if fill0 or fill1:
                    if not points:
                        points.append(current)
                    points.append(end)
                current = end
            else:
                cdx = reader.signed(bits + 2)
                cdy = reader.signed(bits + 2)
                adx = reader.signed(bits + 2)
                ady = reader.signed(bits + 2)
                control = (current[0] + cdx, current[1] + cdy)
                end = (control[0] + adx, control[1] + ady)
                if fill0 or fill1:
                    if not points:
                        points.append(current)
                    _flatten_quad(points, current, control, end)
                current = end
    close()
    return polygons


def parse_font(payload: bytes, version: int) -> Font | None:
    reader = BitReader(payload)
    try:
        font_id = _read_u16_le(reader)
        flags = reader.read(8)
        wide_offsets = bool(flags & 0x08)
        wide_codes = bool(flags & 0x04)
        has_layout = bool(flags & 0x80)
        reader.read(8)  # language code
        name_len = reader.read(8)
        for _ in range(name_len):
            reader.read(8)
        num_glyphs = _read_u16_le(reader)
        offsets = []
        for _ in range(num_glyphs):
            offsets.append(_read_u32_le(reader) if wide_offsets else _read_u16_le(reader))
        code_table_offset = _read_u32_le(reader) if wide_offsets else _read_u16_le(reader)
        entry = 4 if wide_offsets else 2
        base = reader.bit // 8 - (num_glyphs * entry + entry)  # start of the offset table
        font = Font(font_id=font_id, units=20480 if version >= 3 else 1024)
        for index in range(num_glyphs):
            start = base + offsets[index]
            if start >= len(payload):
                continue
            glyph_reader = BitReader(payload, start * 8)
            fill_bits = glyph_reader.read(4)
            line_bits = glyph_reader.read(4)
            font.glyphs[index] = FontGlyph(polygons=_parse_glyph_records(glyph_reader, fill_bits, line_bits))
        reader = BitReader(payload, (base + code_table_offset) * 8)
        codes = [reader.read(8) if not wide_codes else _read_u16_le(reader) for _ in range(num_glyphs)]
        if has_layout:
            font.ascent = _read_u16_le(reader)
            font.descent = _read_u16_le(reader)
            reader.read(16)  # leading
            advances = [_read_s16_le(reader) for _ in range(num_glyphs)]
            for index, advance in enumerate(advances):
                if index in font.glyphs:
                    font.glyphs[index].advance = advance
        # Re-key glyphs by character code.
        remapped: dict[int, FontGlyph] = {}
        for index, code in enumerate(codes):
            if code in remapped:
                continue
            glyph = font.glyphs.get(index)
            if glyph is not None:
                remapped[code] = glyph
        font.glyphs = remapped
        return font
    except (GfxError, IndexError):
        return None


def parse_edit_text(payload: bytes) -> EditText | None:
    reader = BitReader(payload)
    try:
        char_id = _read_u16_le(reader)
        xmin, xmax, ymin, ymax, _ = 0.0, 0.0, 0.0, 0.0, 0
        # bounds RECT is bit-packed right after the character id
        nbits = payload[2] >> 3
        rect_bytes = (5 + 4 * nbits + 7) // 8
        xmin, xmax, ymin, ymax, _ = _read_rect(payload, 2)
        reader = BitReader(payload, (2 + rect_bytes) * 8)
        flags = 0
        for _ in range(16):
            flags = (flags << 1) | reader.read(1)
        has_text = bool(flags & 0x8000)
        has_text_color = bool(flags & 0x0400)
        has_max_length = bool(flags & 0x0200)
        has_font = bool(flags & 0x0100)
        has_font_class = bool(flags & 0x0080)
        has_layout = bool(flags & 0x0020)
        text = EditText(char_id=char_id, bounds=(xmin, ymin, xmax, ymax))
        if has_font:
            text.font_id = _read_u16_le(reader)
        if has_font_class:
            _read_cstring(reader)
        if has_font or has_font_class:
            text.font_height = _read_u16_le(reader)
        if has_text_color:
            text.color = (reader.read(8), reader.read(8), reader.read(8), reader.read(8))
        if has_max_length:
            _read_u16_le(reader)
        if has_layout:
            text.align = reader.read(8)
            _read_u16_le(reader)
            _read_u16_le(reader)
            _read_u16_le(reader)
            reader.read(16)
        _read_cstring(reader)  # variable name
        if has_text:
            text.text = _read_cstring(reader)
        return text
    except (GfxError, IndexError):
        return None


def _read_fill_style(reader: BitReader, version: int) -> FillStyle:
    kind = reader.read(8)
    if kind == 0x00:
        red = reader.read(8)
        green = reader.read(8)
        blue = reader.read(8)
        alpha = reader.read(8) if version >= 3 else 255
        return FillStyle(color=(red, green, blue, alpha))
    if kind in (0x10, 0x12, 0x13):
        matrix = _read_matrix_bits(reader)
        # GFx aligns the gradient record array to the next byte after MATRIX.
        if kind == 0x13:
            raise GfxError("focal gradients are not supported")
        reader.align()
        count = reader.read(8)
        if count == 0xF0:
            count = _read_u16_le(reader)
        stops: list[tuple[int, int, int, int, int]] = []
        for _ in range(count):
            ratio = reader.read(8)
            red = reader.read(8)
            green = reader.read(8)
            blue = reader.read(8)
            alpha = reader.read(8) if version >= 3 else 255
            stops.append((ratio, red, green, blue, alpha))
        return FillStyle(color=None, matrix=matrix, gradient_kind=kind, gradient_stops=stops)
    if kind in (0x40, 0x41, 0x42, 0x43):
        bitmap_id = _read_u16_le(reader)
        matrix = _read_matrix_bits(reader)
        return FillStyle(color=None, bitmap=bitmap_id, matrix=matrix,
                         repeat=kind in (0x40, 0x42))
    raise GfxError(f"unknown fill style {kind:#x}")


def _read_styles_stream(reader: BitReader, version: int) -> list[FillStyle]:
    """Read FILLSTYLEARRAY + LINESTYLEARRAY from the bit stream."""
    count = reader.read(8)
    if count == 0xFF:
        count = _read_u16_le(reader)
    fills: list[FillStyle] = [_read_fill_style(reader, version) for _ in range(count)]
    reader.align()  # the line-style array starts on a byte boundary
    line_count = reader.read(8)
    if line_count == 0xFF:
        line_count = _read_u16_le(reader)
    for _ in range(line_count):
        reader.read(16)  # width
        reader.read(32 if version >= 3 else 24)  # colour
    reader.align()
    return fills


NEW_STYLE_MODE = "bit"  # "bit" | "align_bit" | "align_byte"


def parse_shape(body: bytes, version: int, forced_fill_bits: int | None = None,
                forced_line_bits: int | None = None, strict: bool = False) -> Shape:
    pos = 2  # shape id
    xmin, xmax, ymin, ymax, pos = _read_rect(body, pos)
    reader = BitReader(body, pos * 8)
    fills = _read_styles_stream(reader, version)
    fill_bits = reader.read(4)
    line_bits = reader.read(4)
    if forced_fill_bits is not None:
        fill_bits = forced_fill_bits
    if forced_line_bits is not None:
        line_bits = forced_line_bits

    shape = Shape(bounds=(xmin, ymin, xmax, ymax), fills=fills)
    current = (0.0, 0.0)
    fill0 = 0
    fill1 = 0
    lists: dict[int, list[tuple[float, float]]] = {}

    def close_all() -> None:
        for index, points in lists.items():
            if len(points) < 3:
                continue
            style = fills[index - 1] if 0 < index <= len(fills) else None
            if style is None:
                continue
            polygon = points if index == fill1 else list(reversed(points))
            shape.polygons.append((style, style.color, polygon))
        lists.clear()

    while True:
        try:
            move_to = False
            new_styles = False
            if reader.read(1) == 0:
                flags = reader.read(5)
                if flags == 0:
                    shape.complete = True
                    break
                if flags & 0x01:
                    bits = reader.read(5)
                    current = (float(reader.signed(bits)), float(reader.signed(bits)))
                    move_to = True
                if flags & 0x02:
                    bits = reader.read(fill_bits)
                    fill0 = bits
                    move_to = True
                if flags & 0x04:
                    bits = reader.read(fill_bits)
                    fill1 = bits
                    move_to = True
                if flags & 0x08:
                    reader.read(line_bits)
                if flags & 0x10:
                    new_styles = True
            else:
                straight = reader.read(1)
                bits = reader.read(4)
                if straight:
                    general = reader.read(1)
                    vertical = 0
                    if not general:
                        vertical = reader.read(1)
                    dx = 0
                    dy = 0
                    if general or not vertical:
                        dx = reader.signed(bits + 2)
                    if general or vertical:
                        dy = reader.signed(bits + 2)
                    end = (current[0] + dx, current[1] + dy)
                    for index in (fill0, fill1):
                        if index:
                            lists.setdefault(index, []).append(current)
                            lists[index].append(end)
                else:
                    cdx = reader.signed(bits + 2)
                    cdy = reader.signed(bits + 2)
                    adx = reader.signed(bits + 2)
                    ady = reader.signed(bits + 2)
                    control = (current[0] + cdx, current[1] + cdy)
                    end = (control[0] + adx, control[1] + ady)
                    for index in (fill0, fill1):
                        if index:
                            points = lists.setdefault(index, [])
                            if not points:
                                points.append(current)
                            _flatten_quad(points, current, control, end)
                current = end
                continue

            if new_styles:
                close_all()
                if NEW_STYLE_MODE == "align_byte":
                    reader.align()
                    fills, byte_pos = _read_styles(body, reader.byte_pos(), version)
                    reader = BitReader(body, byte_pos * 8)
                else:
                    # Style arrays inside StateNewStyles are byte-aligned too.
                    reader.align()
                    fills = _read_styles_stream(reader, version)
                fill_bits = reader.read(4)
                line_bits = reader.read(4)
            if move_to:
                close_all()
        except (GfxError, IndexError):
            if strict:
                raise
            # Keep the bounds/fills parsed so far (bitmap fills still composite).
            break
    close_all()
    return shape


def _parse_morph_edges(payload: bytes, bitpos: int, fill_bits: int, line_bits: int,
                       initial_fill: int) -> tuple[list[list[tuple[float, float]]], int]:
    """Parse one SHAPE edge stream of a DefineMorphShape record.

    Morph tags carry a single fill style in this movie; every edge is assigned
    to the active path regardless of the (inherited) style-index flags.
    """
    reader = BitReader(payload, bitpos)
    current = (0.0, 0.0)
    fill0 = initial_fill
    fill1 = 0
    paths: list[list[tuple[float, float]]] = []
    points: list[tuple[float, float]] = []
    open_path = False

    def close_path() -> None:
        nonlocal points, open_path
        if open_path and len(points) >= 3:
            paths.append(points)
        points = []
        open_path = False

    while True:
        if reader.bit + 6 > len(payload) * 8:
            raise GfxError("morph shape bitstream overrun")
        is_edge = reader.read(1)
        if is_edge == 0:
            flags = reader.read(5)
            if flags == 0:
                break
            move = False
            if flags & 0x01:
                bits = reader.read(5)
                current = (float(reader.signed(bits)), float(reader.signed(bits)))
                move = True
            if flags & 0x02:
                fill0 = reader.read(fill_bits)
                move = True
            if flags & 0x04:
                fill1 = reader.read(fill_bits)
                move = True
            if flags & 0x08:
                reader.read(line_bits)
            if move:
                close_path()
            continue
        straight = reader.read(1)
        bits = reader.read(4)
        if straight:
            general = reader.read(1)
            vertical = 0 if general else reader.read(1)
            dx = reader.signed(bits + 2) if (general or not vertical) else 0
            dy = reader.signed(bits + 2) if (general or vertical) else 0
            end = (current[0] + dx, current[1] + dy)
            if fill0 or fill1:
                if not open_path:
                    points.append(current)
                    open_path = True
                for step in range(1, 9):
                    t = step / 8.0
                    points.append((
                        current[0] + (end[0] - current[0]) * t,
                        current[1] + (end[1] - current[1]) * t,
                    ))
            current = end
        else:
            cdx = reader.signed(bits + 2)
            cdy = reader.signed(bits + 2)
            adx = reader.signed(bits + 2)
            ady = reader.signed(bits + 2)
            control = (current[0] + cdx, current[1] + cdy)
            end = (control[0] + adx, control[1] + ady)
            if fill0 or fill1:
                if not open_path:
                    points.append(current)
                    open_path = True
                for step in range(1, 9):
                    t = step / 8.0
                    inv = 1.0 - t
                    points.append((
                        inv * inv * current[0] + 2 * inv * t * control[0] + t * t * end[0],
                        inv * inv * current[1] + 2 * inv * t * control[1] + t * t * end[1],
                    ))
            current = end
    close_path()
    return paths, reader.bit


def parse_morph_shape(payload: bytes) -> MorphShape:
    pos = 2
    xmin, xmax, ymin, ymax, pos = _read_rect(payload, pos)
    start_bounds = (xmin, ymin, xmax, ymax)
    exmin, exmax, eymin, eymax, pos = _read_rect(payload, pos)
    end_bounds = (exmin, eymin, exmax, eymax)
    pos += 4  # offset to EndEdges (the decoder locates it from the start stream)
    fill_count = payload[pos]
    pos += 1
    if fill_count == 0xFF:
        fill_count = _read_u16_le(BitReader(payload, pos * 8))
        pos += 2
    start_color = (0, 0, 0, 255)
    end_color = (0, 0, 0, 255)
    for index in range(max(1, fill_count)):
        kind = payload[pos]
        pos += 1
        if kind != 0x00:
            raise GfxError(f"unsupported morph fill style {kind:#x}")
        if index == 0:
            start_color = tuple(payload[pos:pos + 4])  # type: ignore[assignment]
            pos += 4
            end_color = tuple(payload[pos:pos + 4])  # type: ignore[assignment]
            pos += 4
        else:
            pos += 8
    line_count = payload[pos]
    pos += 1
    if line_count == 0xFF:
        line_count = _read_u16_le(BitReader(payload, pos * 8))
        pos += 2
    for _ in range(line_count):
        pos += 12
    style_byte = payload[pos]
    fill_bits = style_byte >> 4
    line_bits = style_byte & 0x0F
    start_paths, start_bit = _parse_morph_edges(payload, (pos + 1) * 8, fill_bits,
                                                line_bits, 0)
    # The end-edge stream begins at the byte after the start stream's padded
    # byte (verified against the tag's own offset field for all seven shapes).
    end_byte = (start_bit + 7) // 8 + 1
    end_paths, _ = _parse_morph_edges(payload, end_byte * 8, fill_bits, line_bits, 1)
    if len(start_paths) != len(end_paths) or any(
        len(a) != len(b) for a, b in zip(start_paths, end_paths)
    ):
        raise GfxError("morph shape start/end topology mismatch")
    return MorphShape(
        start_paths=start_paths,
        end_paths=end_paths,
        start_color=start_color,
        end_color=end_color,
        bounds_start=start_bounds,
        bounds_end=end_bounds,
    )


@dataclass
class ExternalImage:
    name: str
    width: int
    height: int


@dataclass
class FontGlyph:
    advance: int = 0
    polygons: list[list[tuple[float, float]]] = field(default_factory=list)


@dataclass
class Font:
    font_id: int = 0
    units: int = 20480
    ascent: int = 0
    descent: int = 0
    glyphs: dict[int, FontGlyph] = field(default_factory=dict)


@dataclass
class EditText:
    char_id: int = 0
    bounds: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    font_id: int = 0
    font_height: int = 0
    color: tuple[int, int, int, int] = (0, 0, 0, 255)
    align: int = 0
    text: str = ""


@dataclass
class Movie:
    background: tuple[int, int, int] = (0, 0, 0)
    stage_width: int = 800
    stage_height: int = 600
    shapes: dict[int, Shape] = field(default_factory=dict)
    morphs: dict[int, MorphShape] = field(default_factory=dict)
    sprites: dict[int, Sprite] = field(default_factory=dict)
    images: dict[int, ExternalImage] = field(default_factory=dict)
    fonts: dict[int, Font] = field(default_factory=dict)
    texts: dict[int, EditText] = field(default_factory=dict)
    exports: dict[int, str] = field(default_factory=dict)
    imports: list[tuple[int, str, str]] = field(default_factory=list)
    root: dict[int, Placement] = field(default_factory=dict)
    frames: list[dict[int, Placement]] = field(default_factory=list)
    # DefineScale9Grid (tag 78): character id -> grid rect (x0, y0, x1, y1)
    # in the sprite's local pixel coordinates.
    scale9: dict[int, tuple[float, float, float, float]] = field(default_factory=dict)


def _place2(body: bytes, pos: int) -> tuple[int, Placement | None]:
    flags = body[pos]
    pos += 1
    (depth,) = struct.unpack_from("<H", body, pos)
    pos += 2
    placement = Placement()
    if flags & 0x02:
        (placement.character,) = struct.unpack_from("<H", body, pos)
        placement.has_character = True
        pos += 2
    if flags & 0x04:
        placement.matrix, pos = _read_matrix(body, pos)
        placement.has_matrix = True
    if flags & 0x08:
        (placement.mult_alpha, placement.add_alpha, placement.mult_rgb,
         placement.add_rgb, pos) = _read_color_transform(body, pos)
        placement.has_color = True
    if flags & 0x10:
        (placement.ratio,) = struct.unpack_from("<H", body, pos)
        placement.has_ratio = True
        pos += 2
    if flags & 0x20:
        end = body.find(b"\x00", pos)
        if end >= 0:
            placement.name = body[pos:end].decode("utf-8", "replace")
            pos = end + 1
    if flags & 0x40:
        (placement.clip_depth,) = struct.unpack_from("<H", body, pos)
        pos += 2
    return depth, placement


def _place3(body: bytes, pos: int) -> tuple[int, Placement | None]:
    flags1 = body[pos]
    flags2 = body[pos + 1]
    pos += 2
    (depth,) = struct.unpack_from("<H", body, pos)
    pos += 2
    placement = Placement()
    if flags2 & 0x08:  # HasClassName
        end = body.find(b"\x00", pos)
        pos = (end + 1) if end >= 0 else pos
    if flags1 & 0x02:
        (placement.character,) = struct.unpack_from("<H", body, pos)
        placement.has_character = True
        pos += 2
    if flags1 & 0x04:
        placement.matrix, pos = _read_matrix(body, pos)
        placement.has_matrix = True
    if flags1 & 0x08:
        (placement.mult_alpha, placement.add_alpha, placement.mult_rgb,
         placement.add_rgb, pos) = _read_color_transform(body, pos)
        placement.has_color = True
    if flags1 & 0x10:
        (placement.ratio,) = struct.unpack_from("<H", body, pos)
        placement.has_ratio = True
        pos += 2
    if flags1 & 0x20:  # HasName
        end = body.find(b"\x00", pos)
        if end >= 0:
            placement.name = body[pos:end].decode("utf-8", "replace")
            pos = end + 1
    if flags1 & 0x40:  # HasClipDepth
        (placement.clip_depth,) = struct.unpack_from("<H", body, pos)
        pos += 2
    if flags2 & 0x01:  # HasFilterList
        count = body[pos] if pos < len(body) else 0
        pos += 1
        for _ in range(count):
            if pos + 5 > len(body):
                break
            pos += 1  # filter id
            size = struct.unpack_from("<I", body, pos)[0]
            pos += 4 + size
    if flags2 & 0x02:  # HasBlendMode
        mode = body[pos] if pos < len(body) else 0
        pos += 1
        placement.blend = {1: "", 3: "multiply", 4: "screen", 8: "add"}.get(mode, "")
    return depth, placement


def _apply(display: dict[int, Placement], depth: int, placement: Placement | None,
           remove: bool) -> None:
    if remove:
        display.pop(depth, None)
    elif placement is not None:
        existing = display.get(depth)
        if placement.has_character or existing is None:
            if placement.has_character:
                display[depth] = placement
            else:
                merged = Placement(character=existing.character if existing else 0,
                                   matrix=placement.matrix if placement.has_matrix else (
                                       existing.matrix if existing else Matrix()),
                                   ratio=placement.ratio if placement.has_ratio else (
                                       existing.ratio if existing else 0),
                                   name=placement.name or (existing.name if existing else ""))
                display[depth] = merged
        else:
            merged = Placement(character=existing.character, matrix=existing.matrix,
                               ratio=existing.ratio, name=placement.name or existing.name,
                               has_character=True,
                               mult_alpha=existing.mult_alpha, add_alpha=existing.add_alpha,
                               blend=placement.blend or existing.blend,
                               clip_depth=existing.clip_depth)
            if placement.has_matrix:
                merged.matrix = placement.matrix
            if placement.has_color:
                merged.mult_alpha = placement.mult_alpha
                merged.add_alpha = placement.add_alpha
                merged.mult_rgb = placement.mult_rgb
                merged.add_rgb = placement.add_rgb
                merged.has_color = True
            if placement.has_ratio:
                merged.ratio = placement.ratio
            display[depth] = merged


def parse_movie(data: bytes) -> Movie:
    body = zlib.decompress(data[8:]) if data[:3] == CFX_MAGIC else data
    if not body:
        raise GfxError("empty gfx payload")
    nbits = body[0] >> 3
    rect_bytes = (5 + 4 * nbits + 7) // 8
    frame_count = struct.unpack_from("<H", body, rect_bytes + 2)[0] if rect_bytes + 4 <= len(body) else 1
    pos = rect_bytes + 4
    movie = Movie()
    xmin, xmax, ymin, ymax, _ = _read_rect(body, 0)
    if xmax > xmin and ymax > ymin:
        movie.stage_width = max(1, int(round((xmax - xmin) / 20.0)))
        movie.stage_height = max(1, int(round((ymax - ymin) / 20.0)))
    while pos + 2 <= len(body):
        header = struct.unpack_from("<H", body, pos)[0]
        pos += 2
        code = header >> 6
        length = header & 0x3F
        if length == 0x3F:
            length = struct.unpack_from("<I", body, pos)[0]
            pos += 4
        payload = body[pos:pos + length]
        pos += length
        if code == TAG_END:
            break
        if code == TAG_SHOW_FRAME:
            movie.frames.append(dict(movie.root))
            if len(movie.frames) >= max(1, frame_count):
                break
            continue
        if code == TAG_SET_BACKGROUND:
            movie.background = (payload[0], payload[1], payload[2])
        elif code in (TAG_DEFINE_SHAPE, TAG_DEFINE_SHAPE2, TAG_DEFINE_SHAPE3, TAG_DEFINE_SHAPE4):
            version = {TAG_DEFINE_SHAPE: 1, TAG_DEFINE_SHAPE2: 2, TAG_DEFINE_SHAPE3: 3,
                       TAG_DEFINE_SHAPE4: 4}[code]
            (shape_id,) = struct.unpack_from("<H", payload, 0)
            try:
                movie.shapes[shape_id] = parse_shape(payload, version)
            except (GfxError, IndexError, ValueError):
                continue
        elif code == TAG_DEFINE_MORPH_SHAPE:
            (shape_id,) = struct.unpack_from("<H", payload, 0)
            try:
                movie.morphs[shape_id] = parse_morph_shape(payload)
            except (GfxError, IndexError, ValueError):
                continue
        elif code == TAG_DEFINE_SCALE9_GRID:
            character = struct.unpack_from("<H", payload, 0)[0]
            xmin, xmax, ymin, ymax, _ = _read_rect(payload, 2)
            if xmin < xmax and ymin < ymax:
                movie.scale9[character] = (xmin / 20.0, ymin / 20.0,
                                           xmax / 20.0, ymax / 20.0)
        elif code == TAG_DEFINE_SPRITE:
            (sprite_id, sprite_frames) = struct.unpack_from("<HH", payload, 0)
            movie.sprites[sprite_id] = _parse_sprite(payload, 4, sprite_frames)
        elif code == 1001:  # GfxExternalImage: id, ?, w, h, then two length-prefixed names
            if len(payload) >= 9:
                image_id, _, iw, ih = struct.unpack_from("<HHHH", payload, 0)
                cursor = 8
                first = ""
                second = ""
                if cursor < len(payload):
                    first_len = payload[cursor]
                    cursor += 1
                    first = payload[cursor:cursor + first_len].decode("utf-8", "replace")
                    cursor += first_len
                if cursor < len(payload):
                    second_len = payload[cursor]
                    cursor += 1
                    second = payload[cursor:cursor + second_len].decode("utf-8", "replace")
                name = second or first
                if name:
                    movie.images[image_id] = ExternalImage(name=name, width=iw, height=ih)
        elif code == 37:  # DefineEditText
            parsed = parse_edit_text(payload)
            if parsed is not None:
                movie.texts[parsed.char_id] = parsed
        elif code in (48, 75):  # DefineFont2 / DefineFont3
            parsed_font = parse_font(payload, 2 if code == 48 else 3)
            if parsed_font is not None:
                movie.fonts[parsed_font.font_id] = parsed_font
        elif code == 56:  # ExportAssets: id, name
            if len(payload) >= 2:
                count = struct.unpack_from("<H", payload, 0)[0]
                cursor = 2
                for _ in range(count):
                    if cursor + 2 > len(payload):
                        break
                    symbol_id = struct.unpack_from("<H", payload, cursor)[0]
                    cursor += 2
                    end = payload.find(b"\x00", cursor)
                    if end < 0:
                        break
                    movie.exports[symbol_id] = payload[cursor:end].decode("utf-8", "replace")
                    cursor = end + 1
        elif code == 76:  # SymbolClass: id, name
            if len(payload) >= 2:
                count = struct.unpack_from("<H", payload, 0)[0]
                cursor = 2
                for _ in range(count):
                    if cursor + 2 > len(payload):
                        break
                    symbol_id = struct.unpack_from("<H", payload, cursor)[0]
                    cursor += 2
                    end = payload.find(b"\x00", cursor)
                    if end < 0:
                        break
                    movie.exports[symbol_id] = payload[cursor:end].decode("utf-8", "replace")
                    cursor = end + 1
        elif code == 71:  # ImportAssets2: url, reserved, count, (id, name)
            end = payload.find(b"\x00")
            if end > 0:
                url = payload[:end].decode("utf-8", "replace")
                cursor = end + 3
                if cursor + 2 <= len(payload):
                    count = struct.unpack_from("<H", payload, cursor)[0]
                    cursor += 2
                    for _ in range(count):
                        if cursor + 2 > len(payload):
                            break
                        symbol_id = struct.unpack_from("<H", payload, cursor)[0]
                        cursor += 2
                        name_end = payload.find(b"\x00", cursor)
                        if name_end < 0:
                            break
                        name = payload[cursor:name_end].decode("utf-8", "replace")
                        cursor = name_end + 1
                        movie.imports.append((symbol_id, name, url))
        elif code == TAG_PLACE_OBJECT2:
            depth, placement = _place2(payload, 0)
            _apply(movie.root, depth, placement, remove=False)
        elif code == TAG_PLACE_OBJECT3:
            depth, placement = _place3(payload, 0)
            _apply(movie.root, depth, placement, remove=False)
        elif code == TAG_REMOVE_OBJECT2:
            (depth,) = struct.unpack_from("<H", payload, 0)
            _apply(movie.root, depth, None, remove=True)
    return movie


def _parse_sprite(data: bytes, pos: int, frame_count: int) -> Sprite:
    sprite = Sprite()
    display: dict[int, Placement] = {}
    while pos + 2 <= len(data):
        header = struct.unpack_from("<H", data, pos)[0]
        pos += 2
        code = header >> 6
        length = header & 0x3F
        if length == 0x3F:
            length = struct.unpack_from("<I", data, pos)[0]
            pos += 4
        payload = data[pos:pos + length]
        pos += length
        if code == TAG_END:
            break
        if code == TAG_SHOW_FRAME:
            sprite.frames.append(dict(display))
            continue
        if code == TAG_PLACE_OBJECT2:
            depth, placement = _place2(payload, 0)
            _apply(display, depth, placement, remove=False)
        elif code == TAG_PLACE_OBJECT3:
            depth, placement = _place3(payload, 0)
            _apply(display, depth, placement, remove=False)
        elif code == TAG_REMOVE_OBJECT2:
            (depth,) = struct.unpack_from("<H", payload, 0)
            _apply(display, depth, None, remove=True)
        if len(sprite.frames) >= frame_count:
            break
    if not sprite.frames:
        sprite.frames.append({})
    return sprite


def _blend_over_pixel(canvas: bytearray, target: int, r: int, g: int, b: int, alpha: float,
                      blend: str = "") -> None:
    """Straight-alpha source-over compositing (correct on transparent canvases)."""
    if alpha <= 0.0:
        return
    if blend == "multiply":
        r = r * canvas[target] // 255
        g = g * canvas[target + 1] // 255
        b = b * canvas[target + 2] // 255
    elif blend == "screen":
        r = 255 - (255 - r) * (255 - canvas[target]) // 255
        g = 255 - (255 - g) * (255 - canvas[target + 1]) // 255
        b = 255 - (255 - b) * (255 - canvas[target + 2]) // 255
    elif blend == "add":
        r = min(255, r + canvas[target])
        g = min(255, g + canvas[target + 1])
        b = min(255, b + canvas[target + 2])
    if alpha >= 1.0:
        canvas[target] = r
        canvas[target + 1] = g
        canvas[target + 2] = b
        canvas[target + 3] = 255
        return
    destination_alpha = canvas[target + 3] / 255.0
    if destination_alpha <= 0.0:
        canvas[target] = r
        canvas[target + 1] = g
        canvas[target + 2] = b
        canvas[target + 3] = int(255 * alpha + 0.5)
        return
    inverse = 1.0 - alpha
    out_alpha = alpha + destination_alpha * inverse
    if out_alpha <= 0.0:
        return
    destination_weight = destination_alpha * inverse / out_alpha
    source_weight = alpha / out_alpha
    canvas[target] = int(r * source_weight + canvas[target] * destination_weight + 0.5)
    canvas[target + 1] = int(g * source_weight + canvas[target + 1] * destination_weight + 0.5)
    canvas[target + 2] = int(b * source_weight + canvas[target + 2] * destination_weight + 0.5)
    canvas[target + 3] = int(255 * out_alpha + 0.5)


def _fill_polygons(
    canvas: bytearray,
    width: int,
    height: int,
    polygons: list[list[tuple[float, float]]],
    color: tuple[int, int, int, int],
    alpha: float,
) -> None:
    if not polygons:
        return
    edges: list[tuple[float, float, float, float]] = []
    min_y = max_y = polygons[0][0][1]
    for polygon in polygons:
        for index in range(len(polygon)):
            x0, y0 = polygon[index]
            x1, y1 = polygon[(index + 1) % len(polygon)]
            if y0 == y1:
                continue
            edges.append((x0, y0, x1, y1))
            min_y = min(min_y, y0, y1)
            max_y = max(max_y, y0, y1)
    y_start = max(0, int(min_y))
    y_end = min(height - 1, int(max_y) + 1)
    r, g, b, a = color
    for y in range(y_start, y_end + 1):
        scan = y + 0.5
        crossings: list[float] = []
        for x0, y0, x1, y1 in edges:
            if (y0 <= scan < y1) or (y1 <= scan < y0):
                crossings.append(x0 + (scan - y0) * (x1 - x0) / (y1 - y0))
        if not crossings:
            continue
        crossings.sort()
        row = y * width * 4
        for index in range(0, len(crossings) - 1, 2):
            start = max(0, int(round(crossings[index])))
            end = min(width, int(round(crossings[index + 1])))
            for x in range(start, end):
                offset = row + x * 4
                _blend_over_pixel(canvas, offset, r, g, b, (a / 255.0) * alpha)


def _sample_gradient(stops: list[tuple[int, int, int, int, int]], t: float) -> tuple[int, int, int, int]:
    if not stops:
        return (0, 0, 0, 0)
    if t <= stops[0][0] / 255.0:
        _, r, g, b, a = stops[0]
        return (r, g, b, a)
    last = stops[-1]
    if t >= last[0] / 255.0:
        _, r, g, b, a = last
        return (r, g, b, a)
    for index in range(len(stops) - 1):
        stop0 = stops[index]
        stop1 = stops[index + 1]
        if stop0[0] <= t * 255.0 <= stop1[0]:
            span = stop1[0] - stop0[0]
            if span <= 0:
                return (stop1[1], stop1[2], stop1[3], stop1[4])
            f = (t * 255.0 - stop0[0]) / span
            return (
                int(stop0[1] + (stop1[1] - stop0[1]) * f),
                int(stop0[2] + (stop1[2] - stop0[2]) * f),
                int(stop0[3] + (stop1[3] - stop0[3]) * f),
                int(stop0[4] + (stop1[4] - stop0[4]) * f),
            )
    _, r, g, b, a = last
    return (r, g, b, a)


def _fill_gradient_polygons(
    canvas: bytearray,
    width: int,
    height: int,
    polygons: list[list[tuple[float, float]]],
    style: FillStyle,
    pixel_matrix: Matrix,
    opacity: float,
    blend: str = "",
) -> None:
    """Fill canvas-space ``polygons`` with the style's linear/radial gradient.

    ``pixel_matrix`` maps the shape's local pixel coordinates to canvas pixels;
    the gradient MATRIX maps gradient space (linear axis -819.2..819.2 px,
    radial radius 819.2 px) into that same local pixel space.
    """
    if not polygons or not style.gradient_stops or opacity <= 0.0:
        return
    edges: list[tuple[float, float, float, float]] = []
    min_y = max_y = polygons[0][0][1]
    for polygon in polygons:
        for index in range(len(polygon)):
            x0, y0 = polygon[index]
            x1, y1 = polygon[(index + 1) % len(polygon)]
            if y0 == y1:
                continue
            edges.append((x0, y0, x1, y1))
            min_y = min(min_y, y0, y1)
            max_y = max(max_y, y0, y1)
    local = style.matrix
    gradient_to_local = Matrix(
        a=local.a, b=local.b, c=local.c, d=local.d, tx=local.tx / 20.0, ty=local.ty / 20.0
    )
    combined = gradient_to_local.then(pixel_matrix)
    det = combined.a * combined.d - combined.b * combined.c
    if abs(det) < 1e-9:
        return
    inv_a = combined.d / det
    inv_b = -combined.b / det
    inv_c = -combined.c / det
    inv_d = combined.a / det
    inv_tx = (combined.c * combined.ty - combined.d * combined.tx) / det
    inv_ty = (combined.b * combined.tx - combined.a * combined.ty) / det

    def gradient_at(x: float, y: float) -> tuple[float, float]:
        return (
            inv_a * x + inv_c * y + inv_tx,
            inv_b * x + inv_d * y + inv_ty,
        )

    kind = style.gradient_kind
    stops = sorted(style.gradient_stops, key=lambda stop: stop[0])
    y_start = max(0, int(min_y))
    y_end = min(height - 1, int(max_y) + 1)
    for y in range(y_start, y_end + 1):
        scan = y + 0.5
        crossings: list[float] = []
        for x0, y0, x1, y1 in edges:
            if (y0 <= scan < y1) or (y1 <= scan < y0):
                crossings.append(x0 + (scan - y0) * (x1 - x0) / (y1 - y0))
        if len(crossings) < 2:
            continue
        crossings.sort()
        row = y * width * 4
        # gradient coordinates vary linearly with x along a scanline.
        for index in range(0, len(crossings) - 1, 2):
            start = max(0, int(round(crossings[index])))
            end = min(width, int(round(crossings[index + 1])))
            if start >= end:
                continue
            u, v = gradient_at(start + 0.5, scan)
            for x in range(start, end):
                if kind == 0x12 or kind == 0x13:
                    t = math.sqrt(u * u + v * v) / 819.2
                else:
                    t = (u + 819.2) / 1638.4
                if t < 0.0:
                    t = 0.0
                elif t > 1.0:
                    t = 1.0
                sr, sg, sb, sa = _sample_gradient(stops, t)
                u += inv_a
                v += inv_b
                alpha = (sa / 255.0) * opacity
                if alpha <= 0.0:
                    continue
                _blend_over_pixel(canvas, row + x * 4, sr, sg, sb, alpha, blend)


def _draw_morph_shape(
    canvas: bytearray,
    width: int,
    height: int,
    morph: MorphShape,
    ratio: float,
    pixel_matrix: Matrix,
    opacity: float = 1.0,
    blend: str = "",
) -> None:
    t = max(0.0, min(1.0, ratio))
    sc = morph.start_color
    ec = morph.end_color
    color = (
        int(sc[0] + (ec[0] - sc[0]) * t),
        int(sc[1] + (ec[1] - sc[1]) * t),
        int(sc[2] + (ec[2] - sc[2]) * t),
        int(sc[3] + (ec[3] - sc[3]) * t),
    )
    polygons: list[list[tuple[float, float]]] = []
    for start_path, end_path in zip(morph.start_paths, morph.end_paths):
        points = []
        for (sx, sy), (ex, ey) in zip(start_path, end_path):
            x = sx + (ex - sx) * t
            y = sy + (ey - sy) * t
            points.append(pixel_matrix.apply(x / 20.0, y / 20.0))
        polygons.append(points)
    if blend in ("multiply", "screen", "add"):
        # Rare for morph shapes; render into a scratch layer and composite.
        layer = bytearray(width * height * 4)
        _fill_polygons(layer, width, height, polygons, color, opacity)
        stencil = bytearray(width * height * 4)
        _fill_polygons(stencil, width, height, polygons, (255, 255, 255, 255), 1.0)
        _composite_mask(canvas, layer, stencil, width, height, blend)
        return
    _fill_polygons(canvas, width, height, polygons, color, opacity)


def _draw_image(
    canvas: bytearray,
    width: int,
    height: int,
    matrix: Matrix,
    rgba: bytes,
    iw: int,
    ih: int,
    w: int,
    h: int,
    opacity: float = 1.0,
    blend: str = "",
    repeat: bool = False,
) -> None:
    """Affine-sample a cropped image into the canvas (alpha blended)."""
    if iw <= 0 or ih <= 0 or w <= 0 or h <= 0 or opacity <= 0.0:
        return
    a, b, c, d = matrix.a, matrix.b, matrix.c, matrix.d
    tx, ty = matrix.tx, matrix.ty
    det = a * d - b * c
    if abs(det) < 1e-9:
        return
    corners = [(0.0, 0.0), (float(w), 0.0), (0.0, float(h)), (float(w), float(h))]
    points = [(a * x + c * y + tx, b * x + d * y + ty) for x, y in corners]
    min_x = max(0, int(min(p[0] for p in points)))
    max_x = min(width, int(max(p[0] for p in points)) + 1)
    min_y = max(0, int(min(p[1] for p in points)))
    max_y = min(height, int(max(p[1] for p in points)) + 1)
    for py in range(min_y, max_y):
        dy = py + 0.5 - ty
        row = py * width * 4
        for px in range(min_x, max_x):
            dx = px + 0.5 - tx
            u = (d * dx - c * dy) / det
            v = (-b * dx + a * dy) / det
            if not (0.0 <= u < w and 0.0 <= v < h):
                if repeat:
                    u = u % w
                    v = v % h
                else:
                    continue
            # Bilinear filtering matches the GPU sampler used by the original
            # runtime.  Nearest-neighbor made the small atlas crops (the
            # 86x103 panel shadow, tab artwork, control chrome) look blocky
            # when stretched into the 1024x768 stage / baked at 2x.
            fx = (u / w) * iw - 0.5
            fy = (v / h) * ih - 0.5
            x0 = math.floor(fx)
            y0 = math.floor(fy)
            fract_x = fx - x0
            fract_y = fy - y0
            if repeat:
                x1 = (x0 + 1) % iw
                y1 = (y0 + 1) % ih
                x0 %= iw
                y0 %= ih
            else:
                x1 = min(iw - 1, x0 + 1)
                y1 = min(ih - 1, y0 + 1)
                x0 = max(0, min(iw - 1, x0))
                y0 = max(0, min(ih - 1, y0))
            i00 = (y0 * iw + x0) * 4
            i10 = (y0 * iw + x1) * 4
            i01 = (y1 * iw + x0) * 4
            i11 = (y1 * iw + x1) * 4
            w00 = (1.0 - fract_x) * (1.0 - fract_y)
            w10 = fract_x * (1.0 - fract_y)
            w01 = (1.0 - fract_x) * fract_y
            w11 = fract_x * fract_y
            alpha = (rgba[i00 + 3] * w00 + rgba[i10 + 3] * w10 +
                     rgba[i01 + 3] * w01 + rgba[i11 + 3] * w11) / 255.0 * opacity
            if alpha <= 0.0:
                continue
            source_r = int(rgba[i00] * w00 + rgba[i10] * w10 +
                           rgba[i01] * w01 + rgba[i11] * w11 + 0.5)
            source_g = int(rgba[i00 + 1] * w00 + rgba[i10 + 1] * w10 +
                           rgba[i01 + 1] * w01 + rgba[i11 + 1] * w11 + 0.5)
            source_b = int(rgba[i00 + 2] * w00 + rgba[i10 + 2] * w10 +
                           rgba[i01 + 2] * w01 + rgba[i11 + 2] * w11 + 0.5)
            target = row + px * 4
            _blend_over_pixel(canvas, target, source_r, source_g, source_b, alpha, blend)


def link_imports(movie: Movie, load_movie) -> None:
    """Resolve ImportAssets2 fonts from their library movie (e.g. gfxfontlib)."""
    for symbol_id, name, url in movie.imports:
        if symbol_id in movie.fonts:
            continue
        try:
            library = load_movie(url)
        except Exception:  # noqa: BLE001 - missing library is not fatal
            continue
        for lib_id, lib_name in library.exports.items():
            if lib_name == name and lib_id in library.fonts:
                movie.fonts[symbol_id] = library.fonts[lib_id]
                break


def _plain_text(markup: str) -> str:
    if "<" not in markup:
        return markup
    text = re.sub(r"<[^>]*>", "", markup)
    return text.replace("&amp;", "&").replace("&lt;", "<").replace("&gt;", ">")


def _draw_text(canvas: bytearray, width: int, height: int, matrix: Matrix, text: EditText,
               font: Font, opacity: float = 1.0) -> None:
    content = _plain_text(text.text)
    if not content or opacity <= 0.0:
        return
    scale = text.font_height / float(font.units or 1024)
    pen = text.bounds[0]
    baseline = text.bounds[1] + font.ascent * scale
    if text.align in (1, 2):  # right / centre
        total = 0.0
        for char in content:
            glyph = font.glyphs.get(ord(char))
            total += glyph.advance * scale if glyph else text.font_height * 0.5
        if text.align == 1:
            pen = text.bounds[2] - total
        else:
            pen = (text.bounds[0] + text.bounds[2]) / 2.0 - total / 2.0
    for char in content:
        glyph = font.glyphs.get(ord(char))
        if glyph is None:
            pen += text.font_height * 0.5
            continue
        outlines = [[matrix.apply((pen + x * scale) / 20.0, (baseline + y * scale) / 20.0)
                     for x, y in polygon] for polygon in glyph.polygons]
        _fill_polygons(canvas, width, height, outlines, text.color, opacity)
        pen += glyph.advance * scale


def _composite_mask(canvas: bytearray, layer: bytearray, mask: bytearray, width: int,
                    height: int, blend: str = "") -> None:
    """Draw ``layer`` onto ``canvas`` weighted by ``mask``'s coverage."""
    total = width * height * 4
    for index in range(0, total, 4):
        coverage = mask[index + 3]
        if coverage == 0:
            continue
        source_alpha = layer[index + 3]
        if source_alpha == 0:
            continue
        alpha = (source_alpha / 255.0) * (coverage / 255.0)
        _blend_over_pixel(canvas, index, layer[index], layer[index + 1], layer[index + 2], alpha,
                          blend)


_MATTE_CACHE: dict[str, bool] = {}


def _is_matte_texture(name: str, rgba: bytes) -> bool:
    """Detect white-matte textures (cloud alpha maps) that need multiply blending."""
    cached = _MATTE_CACHE.get(name)
    if cached is not None:
        return cached
    step = max(4, (len(rgba) // 4 // 2000) * 4)
    total = 0
    count = 0
    for offset in range(0, len(rgba) - 3, step):
        total += rgba[offset] + rgba[offset + 1] + rgba[offset + 2]
        count += 1
    result = bool(count) and (total / (count * 3.0)) > 225.0
    _MATTE_CACHE[name] = result
    return result


def _character_local_bounds(movie: Movie, character: int, frame_index: int = 0,
                            frame_overrides: dict[int, int] | None = None,
                            names: tuple[str, ...] = (), hidden: set[str] | None = None,
                            depth: int = 0) -> tuple[float, float, float, float] | None:
    """Local pixel bounds for a character (used by DefineScale9Grid)."""
    if depth > 24:
        return None
    shape = movie.shapes.get(character)
    if shape is not None:
        xmin, ymin, xmax, ymax = shape.bounds
        return (xmin / 20.0, ymin / 20.0, xmax / 20.0, ymax / 20.0)
    morph = movie.morphs.get(character)
    if morph is not None:
        xmin, ymin, xmax, ymax = morph.bounds_start
        return (xmin / 20.0, ymin / 20.0, xmax / 20.0, ymax / 20.0)
    text = movie.texts.get(character)
    if text is not None:
        xmin, ymin, xmax, ymax = text.bounds
        return (xmin / 20.0, ymin / 20.0, xmax / 20.0, ymax / 20.0)
    sprite = movie.sprites.get(character)
    if sprite is None or not sprite.frames:
        return None
    frame_index = max(0, min(len(sprite.frames) - 1, frame_index))
    box: list[float] | None = None
    for placement in sprite.frames[frame_index].values():
        if hidden and placement.name in hidden:
            continue
        child_frame = 0
        child_sprite = movie.sprites.get(placement.character)
        if child_sprite and placement.ratio and len(child_sprite.frames) > 1:
            child_frame = min(len(child_sprite.frames) - 1,
                              placement.ratio * len(child_sprite.frames) // 65535)
        if frame_overrides and placement.character in frame_overrides:
            if child_sprite:
                child_frame = max(0, min(len(child_sprite.frames) - 1,
                                         frame_overrides[placement.character]))
        bounds = _character_local_bounds(
            movie, placement.character, child_frame, frame_overrides,
            names + (placement.name,) if placement.name else names, hidden, depth + 1)
        if bounds is None:
            continue
        bx0, by0, bx1, by1 = bounds
        m = placement.matrix
        corners = ((bx0, by0), (bx1, by0), (bx1, by1), (bx0, by1))
        for x, y in corners:
            px = m.a * x + m.c * y + m.tx / 20.0
            py = m.b * x + m.d * y + m.ty / 20.0
            if box is None:
                box = [px, py, px, py]
            else:
                box[0] = min(box[0], px)
                box[1] = min(box[1], py)
                box[2] = max(box[2], px)
                box[3] = max(box[3], py)
    return tuple(box) if box is not None else None


def _draw_display(
    movie: Movie,
    display: dict[int, Placement],
    matrix: Matrix,
    canvas: bytearray,
    width: int,
    height: int,
    depth: int = 0,
    image_loader=None,
    frame_overrides: dict[int, int] | None = None,
    labels: dict[str, str] | None = None,
    names: tuple[str, ...] = (),
    hidden: set[str] | None = None,
    opacity: float = 1.0,
    alpha_overrides: dict[str, float] | None = None,
    only_under: dict[str, str] | None = None,
    dimmed: set[str] | None = None,
    focus: tuple[str, dict[int, int]] | None = None,
    stage: tuple[int, int] | None = None,
    layout: dict[str, str] | None = None,
    blend_overrides: dict[str, str] | None = None,
    parent_blend: str = "",
    hidden_chars: set[int] | None = None,
) -> None:
    if depth > 24:
        return
    skip_until = -1
    for d, placement in sorted(display.items()):
        if d <= skip_until:
            continue
        if hidden and placement.name in hidden:
            continue
        if hidden_chars and placement.character in hidden_chars:
            continue
        if only_under and placement.name in only_under:
            if only_under[placement.name] not in names:
                continue
        own_blend = placement.blend or parent_blend
        if placement.clip_depth and placement.clip_depth > d:
            group = {depth_key: item for depth_key, item in display.items()
                     if d < depth_key <= placement.clip_depth}
            if group:
                temp = bytearray(canvas)
                _draw_display(movie, group, matrix, temp, width, height, depth, image_loader,
                              frame_overrides, labels, names, hidden, opacity, alpha_overrides,
                              only_under, dimmed, focus, parent_blend=parent_blend, hidden_chars=hidden_chars)
                mask_canvas = bytearray(width * height * 4)
                _draw_display(movie, {d: replace(placement, clip_depth=0)}, matrix, mask_canvas,
                              width, height, depth, image_loader, frame_overrides, labels, names,
                              hidden, opacity, alpha_overrides, only_under, dimmed,
                              parent_blend=parent_blend)
                for index in range(0, width * height * 4, 4):
                    coverage = mask_canvas[index + 3]
                    if coverage == 0:
                        continue
                    if coverage >= 255:
                        canvas[index:index + 4] = temp[index:index + 4]
                        continue
                    amount = coverage / 255.0
                    inverse = 1.0 - amount
                    for channel in range(4):
                        canvas[index + channel] = int(
                            canvas[index + channel] * inverse + temp[index + channel] * amount
                        )
            skip_until = placement.clip_depth
            continue
        local_opacity = max(0.0, min(1.0, opacity * placement.mult_alpha + placement.add_alpha))
        if alpha_overrides and placement.name in alpha_overrides:
            local_opacity = alpha_overrides[placement.name]
        forced_blend = ""
        if blend_overrides:
            for ancestor in reversed(names):
                if ancestor in blend_overrides:
                    forced_blend = blend_overrides[ancestor]
                    break
        local_matrix = placement.matrix
        if stage and layout and placement.name in layout:
            kind = layout[placement.name]
            if kind == "scale" and movie.stage_width and movie.stage_height:
                local_matrix = Matrix(
                    a=placement.matrix.a * stage[0] / movie.stage_width,
                    d=placement.matrix.d * stage[1] / movie.stage_height,
                    b=placement.matrix.b, c=placement.matrix.c,
                    tx=placement.matrix.tx, ty=placement.matrix.ty)
            elif kind == "bottom-right":
                local_matrix = Matrix(a=placement.matrix.a, b=placement.matrix.b,
                                      c=placement.matrix.c, d=placement.matrix.d,
                                      tx=placement.matrix.tx + (stage[0] - movie.stage_width) * 20.0,
                                      ty=placement.matrix.ty + (stage[1] - movie.stage_height) * 20.0)
            elif kind == "bottom-left":
                local_matrix = Matrix(a=placement.matrix.a, b=placement.matrix.b,
                                      c=placement.matrix.c, d=placement.matrix.d,
                                      tx=placement.matrix.tx,
                                      ty=placement.matrix.ty + (stage[1] - movie.stage_height) * 20.0)
        world = local_matrix.then(matrix)
        # Placement matrices carry twips; drawings are done in pixels.
        pixels = Matrix(a=world.a, b=world.b, c=world.c, d=world.d,
                        tx=world.tx / 20.0, ty=world.ty / 20.0)
        shape = movie.shapes.get(placement.character)
        if shape is not None:
            by_style: dict[int, list[list[tuple[float, float]]]] = {}
            styles: dict[int, FillStyle] = {}
            for style, color, polygon in shape.polygons:
                points = []
                for x, y in polygon:
                    wx, wy = pixels.apply(x / 20.0, y / 20.0)
                    points.append((wx, wy))
                key = id(style)
                styles[key] = style
                by_style.setdefault(key, []).append(points)
            for key, polygons in by_style.items():
                style = styles[key]
                color = style.color
                if color is not None:
                    _fill_polygons(canvas, width, height, polygons, color, local_opacity)
                elif style.gradient_stops:
                    _fill_gradient_polygons(
                        canvas, width, height, polygons, style, pixels, local_opacity,
                        own_blend or forced_blend,
                    )
            if image_loader is not None:
                for key, style in styles.items():
                    if not style.bitmap:
                        continue
                    image = movie.images.get(style.bitmap)
                    if image is None:
                        continue
                    loaded = image_loader(image.name)
                    if loaded is None:
                        continue
                    rgba, iw, ih = loaded
                    mapped = style.matrix.then(world)
                    draw_matrix = Matrix(a=mapped.a / 20.0, b=mapped.b / 20.0,
                                         c=mapped.c / 20.0, d=mapped.d / 20.0,
                                         tx=mapped.tx / 20.0, ty=mapped.ty / 20.0)
                    clip = by_style.get(key)
                    blend = own_blend or forced_blend or (
                        "multiply" if _is_matte_texture(image.name, rgba) else "")
                    if clip:
                        layer = bytearray(width * height * 4)
                        _draw_image(layer, width, height, draw_matrix, rgba, iw, ih, iw, ih,
                                    local_opacity, "", style.repeat)
                        stencil = bytearray(width * height * 4)
                        _fill_polygons(stencil, width, height, clip,
                                       (255, 255, 255, 255), 1.0)
                        _composite_mask(canvas, layer, stencil, width, height, blend)
                    else:
                        x0, y0, x1, y1 = shape.bounds
                        box_w = int(round((x1 - x0) / 20.0))
                        box_h = int(round((y1 - y0) / 20.0))
                        if box_w <= 0 or box_h <= 0:
                            continue
                        _draw_image(canvas, width, height, draw_matrix, rgba, iw, ih,
                                    box_w, box_h, local_opacity, blend)
            continue
        morph = movie.morphs.get(placement.character)
        if morph is not None:
            _draw_morph_shape(canvas, width, height, morph, placement.ratio / 65535.0, pixels,
                              local_opacity, own_blend or forced_blend)
            continue
        image = movie.images.get(placement.character)
        if image is not None and image_loader is not None:
            loaded = image_loader(image.name)
            if loaded is not None:
                rgba, iw, ih = loaded
                _draw_image(canvas, width, height, pixels, rgba, iw, ih, image.width, image.height,
                            local_opacity, own_blend or forced_blend)
            continue
        text = movie.texts.get(placement.character)
        if text is not None:
            overlay = None
            if labels:
                for ancestor in reversed(names):
                    if ancestor in labels:
                        overlay = labels[ancestor]
                        break
            font = movie.fonts.get(text.font_id)
            if font is not None:
                if overlay is not None:
                    # SetText supplies the locale string, not the clip's template markup.
                    colour = (206, 184, 116, 255)
                    if isinstance(overlay, tuple):
                        overlay, colour = overlay
                    if dimmed and any(ancestor in dimmed for ancestor in names):
                        colour = (138, 124, 100, 255)
                    text = replace(text, text=overlay, color=colour)
                _draw_text(canvas, width, height, pixels, text, font, local_opacity)
            continue
        sprite = movie.sprites.get(placement.character)
        if sprite is not None and sprite.frames:
            frame_index = 0
            if placement.ratio and len(sprite.frames) > 1:
                frame_index = min(len(sprite.frames) - 1, placement.ratio * len(sprite.frames) // 65535)
            if frame_overrides and placement.character in frame_overrides:
                frame_index = min(len(sprite.frames) - 1, frame_overrides[placement.character])
            if focus and focus[0] in names and placement.character in focus[1]:
                frame_index = min(len(sprite.frames) - 1, focus[1][placement.character])
            child_names = names + (placement.name,) if placement.name else names
            scale9_grid = movie.scale9.get(placement.character)
            if (scale9_grid is not None and not (own_blend or forced_blend)
                    and abs(world.b) < 1e-6 and abs(world.c) < 1e-6
                    and abs(matrix.b) < 1e-6 and abs(matrix.c) < 1e-6):
                bounds = _character_local_bounds(
                    movie, placement.character, frame_index, frame_overrides,
                    names, hidden)
                if bounds is not None:
                    bx0, by0, bx1, by1 = bounds
                    gx0, gy0, gx1, gy1 = scale9_grid
                    pixels = Matrix(a=world.a, b=world.b, c=world.c, d=world.d,
                                    tx=world.tx / 20.0, ty=world.ty / 20.0)
                    dx0 = pixels.a * bx0 + pixels.tx
                    dx1 = pixels.a * bx1 + pixels.tx
                    dy0 = pixels.d * by0 + pixels.ty
                    dy1 = pixels.d * by1 + pixels.ty
                    if dx0 > dx1:
                        dx0, dx1 = dx1, dx0
                    if dy0 > dy1:
                        dy0, dy1 = dy1, dy0
                    parent_sx = math.hypot(matrix.a, matrix.b)
                    parent_sy = math.hypot(matrix.c, matrix.d)
                    left = (gx0 - bx0) * parent_sx
                    right = (bx1 - gx1) * parent_sx
                    top = (gy0 - by0) * parent_sy
                    bottom = (by1 - gy1) * parent_sy
                    xd = [dx0, dx0 + left, dx1 - right, dx1]
                    yd = [dy0, dy0 + top, dy1 - bottom, dy1]
                    if (left >= 0 and right >= 0 and top >= 0 and bottom >= 0
                            and xd[1] <= xd[2] and yd[1] <= yd[2]
                            and bx1 > bx0 and by1 > by0):
                        xs = [bx0, gx0, gx1, bx1]
                        ys = [by0, gy0, gy1, by1]
                        xints = [int(round(v)) for v in xd]
                        yints = [int(round(v)) for v in yd]
                        if (xints[0] < xints[1] <= xints[2] < xints[3]
                                and yints[0] < yints[1] <= yints[2] < yints[3]):
                            for iy in range(3):
                                for ix in range(3):
                                    dw = xints[ix + 1] - xints[ix]
                                    dh = yints[iy + 1] - yints[iy]
                                    sw = xs[ix + 1] - xs[ix]
                                    sh = ys[iy + 1] - ys[iy]
                                    if dw <= 0 or dh <= 0 or sw <= 1e-6 or sh <= 1e-6:
                                        continue
                                    ax = dw / sw
                                    ay = dh / sh
                                    slice_world = Matrix(
                                        a=ax, d=ay,
                                        tx=-xs[ix] * ax * 20.0,
                                        ty=-ys[iy] * ay * 20.0)
                                    tile = bytearray(dw * dh * 4)
                                    _draw_display(
                                        movie, sprite.frames[frame_index], slice_world,
                                        tile, dw, dh, depth + 1, image_loader,
                                        frame_overrides, labels, child_names, hidden,
                                        local_opacity, alpha_overrides, only_under,
                                        dimmed, focus, stage, layout, blend_overrides,
                                        own_blend, hidden_chars=hidden_chars)
                                    bx = xints[ix]
                                    by = yints[iy]
                                    for ty in range(dh):
                                        cy = by + ty
                                        if cy < 0 or cy >= height:
                                            continue
                                        src_row = ty * dw * 4
                                        dst_row = (cy * width + bx) * 4
                                        for tx in range(dw):
                                            cx = bx + tx
                                            if cx < 0 or cx >= width:
                                                continue
                                            src = src_row + tx * 4
                                            alpha = tile[src + 3] / 255.0
                                            if alpha > 0.0:
                                                _blend_over_pixel(
                                                    canvas, dst_row + tx * 4,
                                                    tile[src], tile[src + 1], tile[src + 2],
                                                    alpha)
                            continue
            _draw_display(movie, sprite.frames[frame_index], world, canvas, width, height, depth + 1,
                          image_loader, frame_overrides, labels, child_names, hidden, local_opacity,
                          alpha_overrides, only_under, dimmed, focus, stage, layout,
                          blend_overrides, own_blend, hidden_chars=hidden_chars)


def render_frame(data: bytes, width: int = 800, height: int = 600, image_loader=None) -> bytearray:
    movie = parse_movie(data)
    canvas = bytearray([0, 0, 0, 255]) * (width * height)
    r, g, b = movie.background
    for index in range(0, len(canvas), 4):
        canvas[index] = r
        canvas[index + 1] = g
        canvas[index + 2] = b
    _draw_display(movie, movie.root, Matrix(), canvas, width, height, image_loader=image_loader)
    return canvas

def resize_rgba(rgba: bytes, width: int, height: int, new_width: int,
                new_height: int) -> bytearray:
    """Bilinear resample of an RGBA canvas (stage scaling for other aspects)."""
    if new_width == width and new_height == height:
        return bytearray(rgba)
    out = bytearray(new_width * new_height * 4)
    x_ratio = (width - 1) / max(1, new_width - 1) if new_width > 1 else 0.0
    y_ratio = (height - 1) / max(1, new_height - 1) if new_height > 1 else 0.0
    for ny in range(new_height):
        sy = ny * y_ratio
        y0 = int(sy)
        y1 = min(height - 1, y0 + 1)
        fy = sy - y0
        row0 = y0 * width * 4
        row1 = y1 * width * 4
        target_row = ny * new_width * 4
        for nx in range(new_width):
            sx = nx * x_ratio
            x0 = int(sx)
            x1 = min(width - 1, x0 + 1)
            fx = sx - x0
            i00 = row0 + x0 * 4
            i01 = row0 + x1 * 4
            i10 = row1 + x0 * 4
            i11 = row1 + x1 * 4
            target = target_row + nx * 4
            for channel in range(4):
                top = rgba[i00 + channel] * (1 - fx) + rgba[i01 + channel] * fx
                bottom = rgba[i10 + channel] * (1 - fx) + rgba[i11 + channel] * fx
                out[target + channel] = int(top * (1 - fy) + bottom * fy + 0.5)
    return out


def write_png(path: str, width: int, height: int, rgba: bytes) -> None:
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw += rgba[y * width * 4:(y + 1) * width * 4]

    def chunk(tag: bytes, payload: bytes) -> bytes:
        return (struct.pack(">I", len(payload)) + tag + payload
                + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n")
        handle.write(chunk(b"IHDR", header))
        handle.write(chunk(b"IDAT", zlib.compress(bytes(raw), 6)))
        handle.write(chunk(b"IEND", b""))

def read_png(path: str) -> tuple[int, int, bytes]:
    """Decode a PNG written by :func:`write_png` (8-bit RGB/RGBA, filters 0-4).

    Only what the project writes is supported — the bake reads its own frames back to
    locate the menu rows, and the environment has no image library to lean on.
    """
    with open(path, "rb") as handle:
        data = handle.read()
    if not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError("not a PNG")

    offset = 8
    width = height = 0
    channels = 4
    compressed = bytearray()
    while offset + 8 <= len(data):
        length = struct.unpack(">I", data[offset:offset + 4])[0]
        tag = data[offset + 4:offset + 8]
        payload = data[offset + 8:offset + 8 + length]
        offset += 12 + length
        if tag == b"IHDR":
            width, height, depth, colour = struct.unpack(">IIBB", payload[:10])
            if depth != 8 or colour not in (2, 6):
                raise ValueError(f"unsupported PNG depth {depth} colour {colour}")
            channels = 4 if colour == 6 else 3
        elif tag == b"IDAT":
            compressed += payload
        elif tag == b"IEND":
            break

    raw = zlib.decompress(bytes(compressed))
    stride = width * channels
    pixels = bytearray(stride * height)
    previous = bytearray(stride)
    for y in range(height):
        base = y * (stride + 1)
        kind = raw[base]
        line = bytearray(raw[base + 1:base + 1 + stride])
        if kind == 1:
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 0xFF
        elif kind == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 0xFF
        elif kind == 3:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 0xFF
        elif kind == 4:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                up = previous[i]
                upper_left = previous[i - channels] if i >= channels else 0
                estimate = left + up - upper_left
                distance_left = abs(estimate - left)
                distance_up = abs(estimate - up)
                distance_corner = abs(estimate - upper_left)
                if distance_left <= distance_up and distance_left <= distance_corner:
                    nearest = left
                elif distance_up <= distance_corner:
                    nearest = up
                else:
                    nearest = upper_left
                line[i] = (line[i] + nearest) & 0xFF
        elif kind != 0:
            raise ValueError(f"unsupported PNG filter {kind}")
        pixels[y * stride:(y + 1) * stride] = line
        previous = line

    if channels == 4:
        return width, height, bytes(pixels)
    rgba = bytearray(width * height * 4)
    for index in range(width * height):
        rgba[index * 4:index * 4 + 3] = pixels[index * 3:index * 3 + 3]
        rgba[index * 4 + 3] = 255
    return width, height, bytes(rgba)
