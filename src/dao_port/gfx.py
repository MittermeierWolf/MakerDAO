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

import struct
import zlib
from dataclasses import dataclass, field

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


@dataclass
class Shape:
    bounds: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    complete: bool = False
    fills: list[FillStyle] = field(default_factory=list)
    # (fill index, color, flattened polygon in twips)
    polygons: list[tuple[int, tuple[int, int, int, int], list[tuple[float, float]]]] = field(
        default_factory=list
    )


@dataclass
class Placement:
    character: int = 0
    matrix: Matrix = field(default_factory=Matrix)
    ratio: int = 0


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


def _read_color_transform(body: bytes, pos: int) -> int:
    reader = BitReader(body, pos * 8)
    has_add = reader.read(1)
    has_mult = reader.read(1)
    bits = reader.read(4)
    if has_mult:
        for _ in range(4):
            reader.signed(bits)
    if has_add:
        for _ in range(4):
            reader.signed(bits)
    reader.align()
    return reader.byte_pos()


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


def _read_matrix_bits(reader: BitReader) -> None:
    """Consume a MATRIX from the bit stream (values unused for solid fills)."""
    if reader.read(1):
        bits = reader.read(5)
        reader.signed(bits)
        reader.signed(bits)
    if reader.read(1):
        bits = reader.read(5)
        reader.signed(bits)
        reader.signed(bits)
    bits = reader.read(5)
    if bits:
        reader.signed(bits)
        reader.signed(bits)


def _read_u16_le(reader: BitReader) -> int:
    low = reader.read(8)
    high = reader.read(8)
    return low | (high << 8)


def _read_fill_style(reader: BitReader, version: int) -> FillStyle:
    kind = reader.read(8)
    if kind == 0x00:
        red = reader.read(8)
        green = reader.read(8)
        blue = reader.read(8)
        alpha = reader.read(8) if version >= 3 else 255
        return FillStyle(color=(red, green, blue, alpha))
    if kind in (0x10, 0x12, 0x13):
        _read_matrix_bits(reader)
        count = reader.read(8)
        if count == 0xF0:
            count = _read_u16_le(reader)
        for _ in range(count):
            reader.read(8)  # ratio
            reader.read(8)
            reader.read(8)
            reader.read(8)
            if version >= 3:
                reader.read(8)
        return FillStyle(color=None)
    if kind in (0x40, 0x41, 0x42, 0x43):
        bitmap_id = _read_u16_le(reader)
        _read_matrix_bits(reader)
        return FillStyle(color=None, bitmap=bitmap_id)
    raise GfxError(f"unknown fill style {kind:#x}")


def _read_styles_stream(reader: BitReader, version: int) -> list[FillStyle]:
    """Read FILLSTYLEARRAY + LINESTYLEARRAY from the bit stream."""
    count = reader.read(8)
    if count == 0xFF:
        count = _read_u16_le(reader)
    fills: list[FillStyle] = [_read_fill_style(reader, version) for _ in range(count)]
    line_count = reader.read(8)
    if line_count == 0xFF:
        line_count = _read_u16_le(reader)
    for _ in range(line_count):
        reader.read(16)  # width
        reader.read(32 if version >= 3 else 24)  # colour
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
            if style is None or style.color is None:
                continue
            polygon = points if index == fill1 else list(reversed(points))
            shape.polygons.append((index, style.color, polygon))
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
                if NEW_STYLE_MODE == "align_byte":
                    reader.align()
                    fills, byte_pos = _read_styles(body, reader.byte_pos(), version)
                    reader = BitReader(body, byte_pos * 8)
                else:
                    if NEW_STYLE_MODE == "align_bit":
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


@dataclass
class ExternalImage:
    name: str
    width: int
    height: int


@dataclass
class Movie:
    background: tuple[int, int, int] = (0, 0, 0)
    stage_width: int = 800
    stage_height: int = 600
    shapes: dict[int, Shape] = field(default_factory=dict)
    sprites: dict[int, Sprite] = field(default_factory=dict)
    images: dict[int, ExternalImage] = field(default_factory=dict)
    root: dict[int, Placement] = field(default_factory=dict)


def _place2(body: bytes, pos: int) -> tuple[int, Placement | None]:
    flags = body[pos]
    pos += 1
    (depth,) = struct.unpack_from("<H", body, pos)
    pos += 2
    placement = Placement()
    if flags & 0x02:
        (placement.character,) = struct.unpack_from("<H", body, pos)
        pos += 2
    if flags & 0x04:
        placement.matrix, pos = _read_matrix(body, pos)
    if flags & 0x08:
        pos = _read_color_transform(body, pos)
    if flags & 0x10:
        (placement.ratio,) = struct.unpack_from("<H", body, pos)
        pos += 2
    if flags & 0x20:
        end = body.find(b"\x00", pos)
        pos = (end + 1) if end >= 0 else pos
    if flags & 0x40:
        pos += 2
    if flags & 0x80:
        return depth, placement
    if flags & 0x01:
        return depth, placement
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
        pos += 2
    if flags1 & 0x04:
        placement.matrix, pos = _read_matrix(body, pos)
    if flags1 & 0x08:
        pos = _read_color_transform(body, pos)
    if flags1 & 0x10:
        (placement.ratio,) = struct.unpack_from("<H", body, pos)
        pos += 2
    return depth, placement


def _apply(display: dict[int, Placement], depth: int, placement: Placement | None,
           remove: bool) -> None:
    if remove:
        display.pop(depth, None)
    elif placement is not None:
        display[depth] = placement


def parse_movie(data: bytes) -> Movie:
    body = zlib.decompress(data[8:]) if data[:3] == CFX_MAGIC else data
    if not body:
        raise GfxError("empty gfx payload")
    nbits = body[0] >> 3
    rect_bytes = (5 + 4 * nbits + 7) // 8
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
            break  # first frame only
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
        elif code == TAG_DEFINE_SPRITE:
            (sprite_id, frame_count) = struct.unpack_from("<HH", payload, 0)
            movie.sprites[sprite_id] = _parse_sprite(payload, 4, frame_count)
        elif code == 1001:  # GfxExternalImage: id, ?, width, height, flags, len, name
            if len(payload) >= 11:
                image_id, _, iw, ih = struct.unpack_from("<HHHH", payload, 0)
                length = payload[9]
                name = payload[10:10 + length].decode("utf-8", "replace").rstrip("\x00")
                if name:
                    movie.images[image_id] = ExternalImage(name=name, width=iw, height=ih)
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
                blend = (a / 255.0) * alpha
                if blend >= 1.0:
                    canvas[offset] = r
                    canvas[offset + 1] = g
                    canvas[offset + 2] = b
                    canvas[offset + 3] = 255
                elif blend > 0.0:
                    canvas[offset] = int(canvas[offset] * (1 - blend) + r * blend)
                    canvas[offset + 1] = int(canvas[offset + 1] * (1 - blend) + g * blend)
                    canvas[offset + 2] = int(canvas[offset + 2] * (1 - blend) + b * blend)
                    canvas[offset + 3] = max(canvas[offset + 3], int(255 * blend))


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
) -> None:
    """Affine-sample a cropped image into the canvas (alpha blended)."""
    if iw <= 0 or ih <= 0 or w <= 0 or h <= 0:
        return
    a, b, c, d = matrix.a, matrix.b, matrix.c, matrix.d
    tx, ty = matrix.tx / 20.0, matrix.ty / 20.0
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
            if 0.0 <= u < w and 0.0 <= v < h:
                sx = min(iw - 1, int(u / w * iw))
                sy = min(ih - 1, int(v / h * ih))
                offset = (sy * iw + sx) * 4
                alpha = rgba[offset + 3] / 255.0
                if alpha <= 0.0:
                    continue
                target = row + px * 4
                if alpha >= 1.0:
                    canvas[target] = rgba[offset]
                    canvas[target + 1] = rgba[offset + 1]
                    canvas[target + 2] = rgba[offset + 2]
                    canvas[target + 3] = 255
                else:
                    canvas[target] = int(canvas[target] * (1 - alpha) + rgba[offset] * alpha)
                    canvas[target + 1] = int(canvas[target + 1] * (1 - alpha) + rgba[offset + 1] * alpha)
                    canvas[target + 2] = int(canvas[target + 2] * (1 - alpha) + rgba[offset + 2] * alpha)
                    canvas[target + 3] = max(canvas[target + 3], int(255 * alpha))


def _draw_display(
    movie: Movie,
    display: dict[int, Placement],
    matrix: Matrix,
    canvas: bytearray,
    width: int,
    height: int,
    depth: int = 0,
    image_loader=None,
) -> None:
    if depth > 24:
        return
    for _, placement in sorted(display.items()):
        world = placement.matrix.then(matrix)
        shape = movie.shapes.get(placement.character)
        if shape is not None:
            by_style: dict[int, list[list[tuple[float, float]]]] = {}
            for index, color, polygon in shape.polygons:
                points = []
                for x, y in polygon:
                    wx, wy = world.apply(x / 20.0, y / 20.0)
                    points.append((wx, wy))
                by_style.setdefault(index, []).append(points)
            for index, polygons in by_style.items():
                color = shape.fills[index - 1].color if 0 < index <= len(shape.fills) else None
                if color is not None:
                    _fill_polygons(canvas, width, height, polygons, color, 1.0)
            if image_loader is not None:
                x0, y0, x1, y1 = shape.bounds
                box_w = int(round((x1 - x0) / 20.0))
                box_h = int(round((y1 - y0) / 20.0))
                if box_w > 0 and box_h > 0:
                    local = Matrix(tx=x0, ty=y0)
                    for style in shape.fills:
                        if not style.bitmap:
                            continue
                        image = movie.images.get(style.bitmap)
                        if image is None:
                            continue
                        loaded = image_loader(image.name)
                        if loaded is None:
                            continue
                        rgba, iw, ih = loaded
                        _draw_image(canvas, width, height, local.then(world), rgba, iw, ih,
                                    box_w, box_h)
            continue
        image = movie.images.get(placement.character)
        if image is not None and image_loader is not None:
            loaded = image_loader(image.name)
            if loaded is not None:
                rgba, iw, ih = loaded
                _draw_image(canvas, width, height, world, rgba, iw, ih, image.width, image.height)
            continue
        sprite = movie.sprites.get(placement.character)
        if sprite is not None and sprite.frames:
            frame_index = 0
            if placement.ratio and len(sprite.frames) > 1:
                frame_index = min(len(sprite.frames) - 1, placement.ratio * len(sprite.frames) // 65535)
            _draw_display(movie, sprite.frames[frame_index], world, canvas, width, height, depth + 1,
                          image_loader)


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
