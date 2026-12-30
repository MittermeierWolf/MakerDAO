from __future__ import annotations

import struct

from dao_port.gfx import (
    BitReader,
    FillStyle,
    Matrix,
    Movie,
    Placement,
    Shape,
    Sprite,
    _apply,
    _draw_display,
    _draw_image,
    _fill_polygons,
    _plain_text,
    _read_fill_style,
    _read_u32_le,
    parse_edit_text,
    parse_movie,
    render_frame,
)


def _tag(code: int, payload: bytes) -> bytes:
    return struct.pack("<H", (code << 6) | len(payload)) + payload


def _movie(tags: bytes, fps: float = 60.0, frames: int = 1) -> bytes:
    return b"\x00" + struct.pack("<H", int(fps * 256)) + struct.pack("<H", frames) + tags


def _external_image(image_id: int, name: str, width: int, height: int) -> bytes:
    encoded = name.encode()
    return (struct.pack("<HHHH", image_id, 0x000E, width, height)
            + bytes([0, len(encoded)]) + encoded)


def test_bit_reader_signed() -> None:
    reader = BitReader(b"\xff")
    assert reader.read(4) == 0xF
    assert reader.signed(4) == -1


def test_matrix_composition() -> None:
    scale = Matrix(a=2.0, d=2.0)
    shift = Matrix(tx=10.0, ty=20.0)
    world = scale.then(shift)
    assert world.apply(1.0, 1.0) == (12.0, 22.0)


def test_fill_polygons_fills_inside() -> None:
    canvas = bytearray([0, 0, 0, 255]) * (4 * 4)
    square = [[(0.0, 0.0), (2.0, 0.0), (2.0, 2.0), (0.0, 2.0)]]
    _fill_polygons(canvas, 4, 4, square, (255, 0, 0, 255), 1.0)
    assert canvas[0:4] == bytes([255, 0, 0, 255])
    assert canvas[(3 * 4 + 3) * 4:(3 * 4 + 3) * 4 + 4] == bytes([0, 0, 0, 255])


def test_draw_image_identity_placement() -> None:
    canvas = bytearray([0, 0, 0, 255]) * (4 * 4)
    rgba = bytes([10, 20, 30, 255]) * 4  # 2x2 image
    _draw_image(canvas, 4, 4, Matrix(), rgba, 2, 2, 2, 2)
    assert canvas[0:4] == bytes([10, 20, 30, 255])


def test_parse_movie_reads_external_image() -> None:
    body = _movie(_tag(1001, _external_image(7, "art.dds", 40, 10)) + _tag(0, b""))
    movie = parse_movie(body)
    assert movie.images[7].name == "art.dds"
    assert (movie.images[7].width, movie.images[7].height) == (40, 10)


def test_parse_movie_reads_scale9_grid() -> None:
    # Tag 78 payload from optionsmenu.gfx: character 289 (the Options panel
    # sprite), rect x 850..955 / y 260..340 twips -> (42.5, 13.0, 47.75, 17.0).
    payload = bytes.fromhex("21015b52776410aa00")
    movie = parse_movie(_movie(_tag(78, payload) + _tag(0, b"")))
    assert movie.scale9[289] == (42.5, 13.0, 47.75, 17.0)


def test_scale9_keeps_corner_size_while_center_stretches() -> None:
    style = FillStyle(color=(255, 0, 0, 255))
    movie = Movie()
    movie.shapes[100] = Shape(
        bounds=(0.0, 0.0, 600.0, 600.0),
        fills=[style],
        polygons=[(style, None, [(0.0, 0.0), (100.0, 0.0), (100.0, 100.0), (0.0, 100.0)])],
    )
    movie.sprites[200] = Sprite(frames=[{1: Placement(character=100, has_character=True,
                                                      matrix=Matrix(), has_matrix=True)}])
    movie.scale9[200] = (10.0, 10.0, 20.0, 20.0)
    placement = Placement(character=200, has_character=True,
                          matrix=Matrix(a=5.0, d=5.0), has_matrix=True)
    canvas = bytearray(300 * 300 * 4)
    _draw_display(movie, {1: placement}, Matrix(), canvas, 300, 300)
    # The 5px corner square stays 5px wide (not 25px) under a 5x scale.
    red = lambda x, y: canvas[(y * 300 + x) * 4] == 255  # noqa: E731
    assert red(2, 2)
    assert not red(15, 15)


def test_render_places_external_image() -> None:
    place = struct.pack("<BHH", 0x06, 1, 7) + b"\x00"  # has character + matrix (identity)
    body = _movie(
        _tag(1001, _external_image(7, "art.dds", 2, 2))
        + _tag(26, place)
        + _tag(1, b"")
        + _tag(0, b"")
    )
    loader = lambda _name: (bytes([200, 100, 50, 255]) * 4, 2, 2)  # noqa: E731
    canvas = render_frame(body, 8, 8, loader)
    assert canvas[0:4] == bytes([200, 100, 50, 255])


def test_fill_style_bitmap_id_is_little_endian() -> None:
    data = bytes([0x42, 0x1C, 0x00, 0x00, 0x00])  # kind, id=28, empty matrix
    reader = BitReader(data)
    style = _read_fill_style(reader, 1)
    assert style.bitmap == 28
    assert style.color is None


def test_fill_style_gradient_is_skipped() -> None:
    data = bytes([0x10, 0x00, 0x00])  # kind, empty matrix, zero stops
    reader = BitReader(data)
    style = _read_fill_style(reader, 3)
    assert style.bitmap is None
    assert style.color is None


def test_read_u32_le() -> None:
    reader = BitReader(bytes([0x78, 0x56, 0x34, 0x12]))
    assert _read_u32_le(reader) == 0x12345678


def test_plain_text_strips_markup() -> None:
    markup = '<p align="left"><font face="$TitleFont" color="#ceb874">?LOGIN?</font></p>'
    assert _plain_text(markup) == "?LOGIN?"
    assert _plain_text("plain") == "plain"


def test_apply_move_keeps_character() -> None:
    display: dict[int, Placement] = {}
    _apply(display, 1, Placement(character=5, has_character=True,
                                 matrix=Matrix(tx=10.0, ty=20.0), has_matrix=True), remove=False)
    assert display[1].character == 5
    # A PlaceObject2 "move" without a character must update, not replace, the entry.
    _apply(display, 1, Placement(matrix=Matrix(tx=30.0, ty=40.0), has_matrix=True,
                                 mult_alpha=0.5, add_alpha=0.0, has_color=True), remove=False)
    assert display[1].character == 5
    assert display[1].matrix.tx == 30.0
    assert display[1].mult_alpha == 0.5 and display[1].has_color
    _apply(display, 1, Placement(mult_alpha=1.0, add_alpha=0.0, has_color=True), remove=False)
    assert display[1].character == 5 and display[1].mult_alpha == 1.0
    _apply(display, 1, None, remove=True)
    assert 1 not in display


def test_fill_polygons_even_odd_hole() -> None:
    width = height = 20
    canvas = bytearray([0, 0, 0, 255]) * (width * height)
    outer = [(2.0, 2.0), (18.0, 2.0), (18.0, 18.0), (2.0, 18.0)]
    inner = [(7.0, 7.0), (13.0, 7.0), (13.0, 13.0), (7.0, 13.0)]
    _fill_polygons(canvas, width, height, [outer, inner], (255, 255, 255, 255), 1.0)

    def pixel(x: int, y: int) -> int:
        return canvas[(y * width + x) * 4]

    assert pixel(4, 4) == 255  # inside the ring
    assert pixel(10, 10) == 0  # counter stays empty


def test_labels_override_text_field(monkeypatch) -> None:
    import dao_port.gfx as gfx

    captured: list[str] = []

    def fake_draw(canvas, width, height, matrix, text, font, opacity=1.0):
        captured.append(text.text)

    monkeypatch.setattr(gfx, "_draw_text", fake_draw)
    movie = gfx.Movie()
    movie.texts = {1: gfx.EditText(char_id=1, font_id=1, text="Default")}
    movie.fonts = {1: gfx.Font(font_id=1)}
    movie.sprites = {2: gfx.Sprite(frames=[{1: gfx.Placement(character=1, name="TextField")}])}
    movie.root = {1: gfx.Placement(character=2, name="Exit_mc")}
    canvas = bytearray([0, 0, 0, 255]) * 100
    gfx._draw_display(movie, movie.root, gfx.Matrix(), canvas, 10, 10,
                      labels={"Exit_mc": "Exit Game"})
    assert captured == ["Exit Game"]


def test_text_alignment_right_and_centre(monkeypatch) -> None:
    import dao_port.gfx as gfx

    captured: list[list[tuple[float, float]]] = []

    def fake_fill(canvas, width, height, polygons, colour, alpha):
        captured.extend(polygons)

    monkeypatch.setattr(gfx, "_fill_polygons", fake_fill)
    font = gfx.Font(font_id=1, units=20480, ascent=8226, descent=0)
    font.glyphs[ord("A")] = gfx.FontGlyph(advance=10000,
                                          polygons=[[(0.0, 0.0), (500.0, 0.0), (500.0, 500.0)]])
    base = gfx.EditText(char_id=1, font_id=1, font_height=2000, bounds=(0.0, 0.0, 1000.0, 500.0),
                        text="A")
    canvas = bytearray(4 * 400 * 200)
    positions: dict[int, float] = {}
    for align in (0, 1, 2):
        captured.clear()
        gfx._draw_text(canvas, 400, 200, gfx.Matrix(), gfx.replace(base, align=align), font)
        positions[align] = min(x for polygon in captured for x, _ in polygon)
    assert positions[0] < positions[2] < positions[1]


def test_style_stream_aligns_line_array() -> None:
    # count=1, kind=0x40 bitmap fill id 2, empty MATRIX (7 bits), 0 lines,
    # then the 4+4 bit counts at the next byte boundary (0x20 -> 2 fills, 0 lines).
    from dao_port.gfx import _read_styles_stream

    data = bytes([0x01, 0x40, 0x02, 0x00, 0x00, 0x00, 0x20])
    reader = BitReader(data)
    fills = _read_styles_stream(reader, 2)
    assert len(fills) == 1
    assert fills[0].bitmap == 2
    assert reader.read(4) == 2
    assert reader.read(4) == 0


def test_layout_bottom_right_shifts_with_stage(monkeypatch) -> None:
    import dao_port.gfx as gfx

    captured: list[float] = []

    def fake_fill(canvas, width, height, polygons, colour, alpha):
        captured.extend(x for polygon in polygons for x, _ in polygon)

    monkeypatch.setattr(gfx, "_fill_polygons", fake_fill)
    font = gfx.Font(font_id=1, units=20480, ascent=8226)
    font.glyphs[ord("A")] = gfx.FontGlyph(advance=1000,
                                          polygons=[[(0.0, 0.0), (100.0, 0.0), (100.0, 100.0)]])
    movie = gfx.Movie()
    movie.stage_width, movie.stage_height = 100, 100
    movie.fonts = {1: font}
    movie.texts = {1: gfx.EditText(char_id=1, font_id=1, font_height=200,
                                   bounds=(0.0, 0.0, 100.0, 50.0), text="A")}
    movie.root = {1: gfx.Placement(character=1, name="Menu_mc")}
    canvas = bytearray(4 * 200 * 100)
    gfx._draw_display(movie, movie.root, gfx.Matrix(), canvas, 200, 100,
                      layout={"Menu_mc": "bottom-right"}, stage=(200, 100))
    assert captured and min(captured) >= 100.0  # shifted right by the stage delta


def test_parse_edit_text() -> None:
    # id=1, zero RECT, flags: hasText|hasTextColor|hasFont, font 6, height 620,
    # white colour, empty variable name, text "Hi".
    flags = 0x8500
    payload = (bytes([0x01, 0x00, 0x00])
               + flags.to_bytes(2, "big")
               + bytes([0x06, 0x00, 0x6C, 0x02])
               + bytes([0xFF, 0xFF, 0xFF, 0xFF])
               + b"\x00" + b"Hi\x00")
    text = parse_edit_text(payload)
    assert text is not None
    assert text.char_id == 1
    assert text.font_id == 6
    assert text.font_height == 620
    assert text.color == (255, 255, 255, 255)
    assert text.text == "Hi"


def test_png_roundtrip_recovers_pixels(tmp_path) -> None:
    from dao_port.gfx import read_png, write_png

    width, height = 7, 5
    pixels = bytearray()
    for y in range(height):
        for x in range(width):
            pixels += bytes([(x * 37) % 256, (y * 53) % 256, (x * y) % 256, 255])
    path = str(tmp_path / "frame.png")
    write_png(path, width, height, bytes(pixels))
    got_width, got_height, decoded = read_png(path)
    assert (got_width, got_height) == (width, height)
    assert decoded == bytes(pixels)


def test_blend_over_pixel_straight_alpha_transparent_canvas() -> None:
    from dao_port.gfx import _blend_over_pixel

    canvas = bytearray([0, 0, 0, 0])
    _blend_over_pixel(canvas, 0, 200, 100, 50, 0.5)
    # Straight alpha stays unpremultiplied when composited over transparency.
    assert list(canvas) == [200, 100, 50, 128]
    _blend_over_pixel(canvas, 0, 0, 0, 0, 0.5)
    assert canvas[3] == 192  # source-over alpha accumulates
    assert 65 <= canvas[0] <= 68


def test_blend_over_pixel_multiply_on_opaque() -> None:
    from dao_port.gfx import _blend_over_pixel

    canvas = bytearray([200, 100, 50, 255])
    _blend_over_pixel(canvas, 0, 128, 255, 0, 1.0, "multiply")
    assert list(canvas) == [100, 100, 0, 255]
