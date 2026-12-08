"""Compose a start-screen shell from the retail main-menu art.

This is deliberately *not* a Scaleform or ActionScript interpreter: the real
menu is assembled at runtime by the movie's 92 AS2 scripts, so we lay the
screen out with our own UI code and the game's own assets (button bars,
emblem and the $TitleFont glyphs from gfxfontlib).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from dao_port.gfx import (  # noqa: E402
    EditText,
    Matrix,
    _draw_display,
    _draw_image,
    _draw_text,
    link_imports,
    parse_movie,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402
from render_gfx import ImageLoader  # noqa: E402

LABELS = ["Resume", "Load Game", "Save Game", "Options", "Exit"]
GOLD = (206, 184, 116, 255)


def _fill_background(canvas: bytearray, movie) -> None:
    r, g, b = movie.background
    for index in range(0, len(canvas), 4):
        canvas[index] = r
        canvas[index + 1] = g
        canvas[index + 2] = b


def _centered_text(canvas, width, height, text, centre_twips, top_twips, height_twips,
                   font, colour) -> None:
    half = 3000.0
    field = EditText(char_id=0, bounds=(centre_twips - half, top_twips,
                                        centre_twips + half, top_twips + height_twips),
                     font_id=font.font_id, font_height=int(height_twips * 0.62),
                     color=colour, align=2, text=text)
    _draw_text(canvas, width, height, Matrix(), field, font)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out")
    parser.add_argument("--gfx", default="mainmenu.gfx")
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    resolution = manager.resolve(args.gfx)
    if not resolution.winner:
        print(f"{args.gfx}: not found", file=sys.stderr)
        return 2

    movie = parse_movie(manager.read_resolution(resolution))
    loader = ImageLoader(manager)
    library_cache: dict[str, object] = {}

    def load_movie(url: str):
        key = url.lower()
        if key not in library_cache:
            name = key[:-4] + ".gfx" if key.endswith(".swf") else key
            library_cache[key] = parse_movie(manager.read_resolution(manager.resolve(name)))
        return library_cache[key]

    link_imports(movie, load_movie)

    width, height = movie.stage_width, movie.stage_height
    canvas = bytearray([0, 0, 0, 255]) * (width * height)
    _fill_background(canvas, movie)
    _draw_display(movie, movie.root, Matrix(), canvas, width, height, image_loader=loader)

    font = movie.fonts.get(6)
    title = "DRAGON AGE: ORIGINS"

    emblem = loader("ainMenu_I42.dds") if movie.images.get(66) else None
    if emblem is not None:
        rgba, iw, ih = emblem
        scale = 0.42
        _draw_image(canvas, width, height,
                    Matrix(a=scale, d=scale, tx=(width / 2.0 - iw * scale / 2.0) * 20.0,
                           ty=70.0 * 20.0),
                    rgba, iw, ih, iw, ih)

    if font is not None:
        _centered_text(canvas, width, height, title, width * 10.0, 40.0, 620, font, GOLD)

    face = None
    for image_id in (32, 28, 43, 51, 47):
        image = movie.images.get(image_id)
        if image is None:
            continue
        loaded = loader(image.name)
        if loaded is not None:
            face = loaded
            break

    first_top = height * 20 * 0.42
    spacing = 78.0
    for index, label in enumerate(LABELS):
        top = first_top + index * spacing * 20.0
        if face is not None:
            rgba, iw, ih = face
            _draw_image(canvas, width, height,
                        Matrix(tx=(width / 2.0 - iw / 2.0) * 20.0, ty=top),
                        rgba, iw, ih, iw, ih)
            text_height = ih * 20.0
        else:
            text_height = 900.0
        if font is not None:
            _centered_text(canvas, width, height, label, width * 10.0, top + 60.0,
                           text_height, font, GOLD)

    write_png(args.out, width, height, bytes(canvas))
    print(f"{args.gfx}: {width}x{height} buttons={len(LABELS)} text={'yes' if font else 'no'} "
          f"button_art={'yes' if face else 'no'}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
