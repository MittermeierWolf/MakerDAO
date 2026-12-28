#!/usr/bin/env python3
"""Bake the in-game pause-menu chrome from ``mainmenu.gfx``.

The shipped mainmenu.gfx timeline hides the pause menu layers with alpha 0
until ActionScript shows them, and its ``Background_mc`` is the runtime
placeholder for the live game frame. This tool settles the timeline at the
paused state (Menu_mc frame 12, visible ornaments/button plaques, no text
labels because the runtime fills them from the talk table), renders the
1024x768 layer on transparent black and un-premultiplies it into a straight
RGBA overlay:

  pause_chrome.{rgba,size}   1024x768 transparent pause menu layer (no button clips)
  pause_button_normal.{rgba,size}  294x57 RollOver_mc char30 shape29 (MainMenu_I1C)
  pause_button_focus.{rgba,size}   294x57 Down_mc frame1 char34 shape33 (MainMenu_I20)
  pause_chrome.png           preview composited over a dark background

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_pause_menu.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gfx import (  # noqa: E402
    Matrix,
    Placement,
    _draw_display,
    link_imports,
    parse_movie,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402


def write_rgba(prefix: Path, rgba: bytes, width: int, height: int) -> None:
    prefix.with_suffix(".rgba").write_bytes(bytes(rgba))
    prefix.with_suffix(".size").write_text(f"{width} {height}\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?", default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manager = ResourceManager(args.root, use_cache=True)
    loader = ImageLoader(manager)
    movie = parse_movie(manager.read_resolution(manager.resolve("mainmenu.gfx")))

    def load_movie(url: str):
        key = url.lower()
        name = key[:-4] + ".gfx" if key.endswith(".swf") else key
        return parse_movie(manager.read_resolution(manager.resolve(name)))

    original_loader = loader

    def loader(image_name: str):  # type: ignore[no-untyped-def]
        # MainMenu_I46 is a 236x1 solid strip in the atlas (its region's
        # height rounds to 0 px in the generic loader).  The GFX fill uses it
        # as a stretched 236x118 band in the middle of the painted panel.
        if image_name.lower() == "mainmenu_i46.dds":
            page, ox, oy, sx, sy = original_loader.regions[image_name.lower()]
            loaded = original_loader._page(page)
            if loaded is not None:
                rgba, pw, _ph = loaded
                x0 = max(0, int(ox * pw))
                y0 = max(0, int(oy * pw))
                width = min(pw - x0, max(1, int(round(sx * pw))))
                height = 118
                row = rgba[(y0 * pw + x0) * 4:(y0 * pw + x0 + width) * 4]
                return bytes(row) * height, width, height
        return original_loader(image_name)
    link_imports(movie, load_movie)
    sprites = movie.sprites
    # Timeline frame 12 is the settled pause menu; force the layers the
    # ActionScript makes visible (placements are authored with alpha 0).
    settled = dict(sprites[79].frames[12])
    settled[1].mult_alpha = 1.0
    settled[12].mult_alpha = 1.0
    settled[23].mult_alpha = 1.0
    settled.pop(30, None)  # second copy of the crest pulse, hidden at rest
    settled[37].mult_alpha = 1.0
    sprites[79].frames = [settled]

    ornament = dict(sprites[69].frames[0])
    for placement in ornament.values():
        placement.mult_alpha = 1.0
    sprites[69].frames = [ornament]

    crest = dict(sprites[74].frames[0])
    for placement in crest.values():
        placement.mult_alpha = 1.0
    sprites[74].frames = [crest]
    for placement in sprites[68].frames[0].values():
        placement.mult_alpha = 1.0

    buttons = dict(sprites[78].frames[0])
    for depth in list(buttons):
        if buttons[depth].character == 38:  # bu_escape_m button clip
            buttons.pop(depth)
            continue
        buttons[depth].mult_alpha = 1.0
    sprites[78].frames = [buttons]
    # The bottom-left login widget is no longer shown in the retail pause
    # screenshot; the shell draws the prompt itself when needed.
    display = dict(movie.frames[0])
    display.pop(1, None)  # runtime Background_mc placeholder (live scene is supplied)
    display.pop(7, None)  # LoginWidgetContainer
    # Hide the authored ButtonText fields: the shell draws localized labels.
    for frame in sprites[17].frames:
        if 1 in frame:
            frame[1].mult_alpha = 0.0
    movie.root = display
    movie.frames = [display]

    # Bake at 2x so the 4K pause screen uses the source chrome/button art 1:1
    # (crisp icons and no per-hover bilinear scaling in the renderer).
    bake_scale = 2
    width, height = movie.stage_width, movie.stage_height
    canvas = bytearray(width * bake_scale * height * bake_scale * 4)
    _draw_display(movie, display, Matrix(a=bake_scale, d=bake_scale), canvas,
                  width * bake_scale, height * bake_scale, image_loader=loader)
    # The renderer accumulates premultiplied colour on transparent black;
    # convert to straight RGBA for the runtime's source-over blending.
    for index in range(0, len(canvas), 4):
        alpha = canvas[index + 3]
        if alpha == 0:
            canvas[index] = canvas[index + 1] = canvas[index + 2] = 0
            continue
        if alpha < 255:
            inverse = 255.0 / alpha
            for channel in range(3):
                value = int(canvas[index + channel] * inverse + 0.5)
                canvas[index + channel] = min(255, value)
    write_rgba(out_dir / "pause_chrome", bytes(canvas), width * bake_scale,
               height * bake_scale)

    # Preview on a dark warm background.
    preview = bytearray(canvas)
    background = (28, 22, 16)
    for index in range(0, len(preview), 4):
        alpha = preview[index + 3] / 255.0
        for channel in range(3):
            preview[index + channel] = int(preview[index + channel] * alpha +
                                           background[channel] * (1.0 - alpha))
        preview[index + 3] = 255
    write_png(str(out_dir / "pause_chrome.png"), width, height, bytes(preview))

    # Pause buttons are drawn per state by the runtime (RollOver_mc animation
    # frames 0..9 on char38, Down_mc frame 1 on top).  Bake the two source
    # sprites at their authored 294x57 size instead of an atlas crop:
    #   char30 -> sprite30 -> shape29 -> MainMenu_I1C (normal plaque)
    #   char34 -> sprite34 -> shape33 -> MainMenu_I20 (Down_mc gold outline)
    def render_character(character_id: int, art_width: int = 294,
                         art_height: int = 57) -> bytes:
        layer = bytearray(art_width * bake_scale * art_height * bake_scale * 4)
        display_single = {
            1: Placement(character=character_id, matrix=Matrix(), has_character=True)
        }
        _draw_display(movie, display_single, Matrix(a=bake_scale, d=bake_scale), layer,
                      art_width * bake_scale, art_height * bake_scale, image_loader=loader)
        for index in range(0, len(layer), 4):
            alpha = layer[index + 3]
            if alpha == 0:
                layer[index] = layer[index + 1] = layer[index + 2] = 0
                continue
            if alpha < 255:
                inverse = 255.0 / alpha
                for channel in range(3):
                    value = int(layer[index + channel] * inverse + 0.5)
                    layer[index + channel] = min(255, value)
        return bytes(layer)

    normal_bytes = render_character(30)
    write_rgba(out_dir / "pause_button_normal", normal_bytes, 294 * bake_scale, 57 * bake_scale)
    down_bytes = render_character(34)
    write_rgba(out_dir / "pause_button_focus", down_bytes, 294 * bake_scale, 57 * bake_scale)
    print(f"baked pause_button_normal.rgba {294 * bake_scale}x{57 * bake_scale}")
    print(f"baked pause_button_focus.rgba (Down_mc) {294 * bake_scale}x{57 * bake_scale}")
    print(f"baked pause_chrome.rgba {width * bake_scale}x{height * bake_scale} from mainmenu.gfx")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
