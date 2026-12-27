#!/usr/bin/env python3
"""Bake the in-game Journal interface art from ``journal.gfx``.

Writes raw straight-alpha RGBA + ``.size`` pairs next to the menu prefix
(default ``native/build/menu``).  The geometry comes from the shipped
Scaleform movie (root frames 28/51/74/97 and the exported item templates):

  journal_base.{rgba,size}          1024x768 static chrome (bookback.gfx
                                    open-book cover/frame, journal.gfx panels,
                                    parchment watermarks, dividers, header
                                    ribbon, medallions, blood timeline)
  journal_close_{normal,hover}      red X close button (27x27, local canvas)
  journal_button_wide_{normal,hover} 363x45 codex "Mark All as Read" button
  journal_button_left_{normal,hover} 180x42 quest list left button
  journal_button_right_{normal,hover} 181x41 quest list right button
  journal_group_{normal,hover}      369x42 quest/codex group header plaque
  journal_row_{hover,selected}      366x24 row highlight strips
  journal_codex_entry_{normal,disabled,selected} 40x53 codex page icons
  journal_active_ornament           395x58 active-quest side ornaments
  journal_scroll_{arrow_up,arrow_down,shaft,thumb} moving scrollbar pieces
                                    rendered from journal.gfx Scrollbar/Slider
                                    (the static base no longer bakes the
                                    default 98 px scrollbar cluster)
  journal_nav_{0..4}_{normal,hover,selected} 100x100 nav icon tabs, anchored
                                    at (20,20) in the local canvas
  journal_base.png                   preview on a dark backdrop

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_journal_menu.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

import dao_port.gfx as gfx  # noqa: E402
from dao_port.gfx import (  # noqa: E402
    Matrix,
    Placement,
    _draw_display,
    link_imports,
    parse_movie,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402

# The journal page crops are white-matted watermark art; bake_base composites
# them over the aged parchment ground itself with an explicit multiply blend,
# so the clipped shape renderer must keep straight alpha for every texture.
gfx._is_matte_texture = lambda name, rgba: False

NAV = [
    # sprite, RollOver_mc child, Down_mc child, NavIcons frame-20 local (x, y)
    (501, 499, 500, 0.0, 7.0),  # Current Quests (leaf)
    (496, 492, 495, 42.0, 4.0),  # Completed Quests (check)
    (487, 483, 486, 84.0, 1.0),  # Codex Index (page)
    (477, 473, 476, 125.0, 5.0),  # Conversation History (speech)
    (467, 463, 466, 169.0, 4.0),  # Downloadable Content / PRC (chest)
]
NAV_CANVAS = 100
NAV_ANCHOR = 20


def write_rgba(prefix: Path, rgba: bytes, width: int, height: int) -> None:
    prefix.with_suffix(".rgba").write_bytes(bytes(rgba))
    prefix.with_suffix(".size").write_text(f"{width} {height}\n")


def straight_rgba(canvas: bytearray) -> bytes:
    """Convert the renderer's premultiplied transparent canvas to straight RGBA."""
    out = bytearray(canvas)
    for index in range(0, len(out), 4):
        alpha = out[index + 3]
        if alpha == 0:
            out[index] = out[index + 1] = out[index + 2] = 0
            continue
        if alpha < 255:
            inverse = 255.0 / alpha
            for channel in range(3):
                value = int(out[index + channel] * inverse + 0.5)
                out[index + channel] = min(255, value)
    return bytes(out)


def render_sprite(
    movie,
    loader,
    character: int,
    width: int,
    height: int,
    overrides: dict[int, int] | None = None,
    hidden: set[str] | None = None,
    anchor: int = 0,
) -> bytes:
    canvas = bytearray(width * height * 4)
    placement = Placement(
        character=character,
        has_character=True,
        matrix=Matrix(tx=anchor * 20.0, ty=anchor * 20.0),
        has_matrix=True,
    )
    _draw_display(
        movie,
        {1: placement},
        Matrix(),
        canvas,
        width,
        height,
        image_loader=loader,
        frame_overrides=overrides or {},
        hidden=hidden or set(),
    )
    return straight_rgba(canvas)


def bake_base(movie, bookback, loader, out_dir: Path) -> None:
    width, height = movie.stage_width, movie.stage_height
    canvas = bytearray(width * height * 4)
    # The shipped journal screen is layered over the open-book scene
    # (bookback.gfx frame 25): its leather cover, gold corners and right/
    # bottom page frame remain visible around journal.gfx's panels.  journal.gfx
    # then adds its multiply-blended page watermarks (journalR/journalL), the
    # top/bottom printy dividers, and the 157-frame blood-splatter timeline
    # (sprite 548, settled on its final frame).  The frame art is exact; do not
    # approximate the paper or splatters with atlas crops.
    outer = bookback.frames[25]
    _draw_display(
        bookback,
        outer,
        Matrix(),
        canvas,
        width,
        height,
        image_loader=loader,
    )
    display = {
        depth: movie.frames[28][depth] for depth in (1, 17, 71, 73, 89, 91, 120, 202, 204)
    }
    _draw_display(
        movie,
        display,
        Matrix(),
        canvas,
        width,
        height,
        image_loader=loader,
        frame_overrides={548: 156, 651: 6},
    )
    rgba = straight_rgba(canvas)
    write_rgba(out_dir / "journal_base", rgba, width, height)
    print(f"baked journal_base.rgba {width}x{height} from journal.gfx")

    preview = bytearray(rgba)
    background = (20, 20, 20)
    for index in range(0, len(preview), 4):
        alpha = preview[index + 3] / 255.0
        for channel in range(3):
            preview[index + channel] = int(
                preview[index + channel] * alpha + background[channel] * (1.0 - alpha)
            )
        preview[index + 3] = 255
    write_png(str(out_dir / "journal_base.png"), width, height, bytes(preview))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?", default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manager = ResourceManager(args.root, use_cache=True)
    loader = ImageLoader(manager)
    movie = parse_movie(manager.read_resolution(manager.resolve("journal.gfx")))
    bookback = parse_movie(manager.read_resolution(manager.resolve("bookback.gfx")))
    cache: dict[str, object] = {}

    def load_movie(url: str):
        key = url.lower()
        if key not in cache:
            name = key[:-4] + ".gfx" if key.endswith(".swf") else key
            cache[key] = parse_movie(manager.read_resolution(manager.resolve(name)))
        return cache[key]

    link_imports(movie, load_movie)
    bake_base(movie, bookback, loader, out_dir)

    def save(name: str, rgba: bytes, width: int, height: int, source: str) -> None:
        write_rgba(out_dir / name, rgba, width, height)
        print(f"baked {name}.rgba {width}x{height} from {source}")

    save(
        "journal_close_normal",
        render_sprite(movie, loader, 534, 27, 27),
        27,
        27,
        "journal.gfx close",
    )
    save(
        "journal_close_hover",
        render_sprite(movie, loader, 534, 27, 27, overrides={533: 1}),
        27,
        27,
        "journal.gfx close hover",
    )

    save(
        "journal_button_wide_normal",
        render_sprite(movie, loader, 519, 363, 45, overrides={513: 0}, hidden={"ButtonText_MC"}),
        363,
        45,
        "journal.gfx BU_leather1",
    )
    save(
        "journal_button_wide_hover",
        render_sprite(movie, loader, 519, 363, 45, overrides={513: 29}, hidden={"ButtonText_MC"}),
        363,
        45,
        "journal.gfx BU_leather1 hover",
    )
    save(
        "journal_button_left_normal",
        render_sprite(
            movie, loader, 388, 180, 42, overrides={382: 0}, hidden={"ButtonText_MC", "HitArea_mc"}
        ),
        180,
        42,
        "journal.gfx BU_Leather2L",
    )
    save(
        "journal_button_left_hover",
        render_sprite(
            movie, loader, 388, 180, 42, overrides={382: 29}, hidden={"ButtonText_MC", "HitArea_mc"}
        ),
        180,
        42,
        "journal.gfx BU_Leather2L hover",
    )
    save(
        "journal_button_right_normal",
        render_sprite(
            movie, loader, 377, 181, 41, overrides={370: 0}, hidden={"ButtonText_MC", "HitArea_mc"}
        ),
        181,
        41,
        "journal.gfx BU_Leather2R",
    )
    save(
        "journal_button_right_hover",
        render_sprite(
            movie, loader, 377, 181, 41, overrides={370: 29}, hidden={"ButtonText_MC", "HitArea_mc"}
        ),
        181,
        41,
        "journal.gfx BU_Leather2R hover",
    )

    for name, resource, width, height in (
        ("journal_group_normal", "journal_I5E.dds", 369, 42),
        ("journal_group_hover", "journal_I65.dds", 369, 42),
        ("journal_row_hover", "journal_I7A.dds", 366, 24),
        ("journal_row_selected", "journal_ICA.dds", 366, 24),
    ):
        loaded = loader(resource)
        if loaded is None:
            raise SystemExit(f"missing journal art resource {resource}")
        rgba, w, h = loaded
        if (w, h) != (width, height):
            print(f"warning: {resource} is {w}x{h}, expected {width}x{height}", file=sys.stderr)
        save(name, rgba, w, h, resource)

    save(
        "journal_codex_entry_normal",
        render_sprite(movie, loader, 250, 40, 53, hidden={"TextField"}),
        40,
        53,
        "journal.gfx CodexEntry",
    )
    save(
        "journal_codex_entry_disabled",
        render_sprite(movie, loader, 240, 40, 53, overrides={240: 1}, hidden={"TextField"}),
        40,
        53,
        "journal.gfx CodexEntry_disable",
    )
    # Highlight_mc (246) frame 1 contains the 60-frame alpha-pulse glow
    # (journal_IF3.dds) that marks an unread/updated codex entry. Down_mc
    # (249) is the selected-state corner-bracket frame (journal_IF7.dds).
    # The templates draw the glow at (-6,-6) and the brackets at (-8,-8)
    # relative to the 40x53 page tile.
    for name, resource in (
        ("journal_codex_entry_glow", "journal_IF3.dds"),
        ("journal_codex_entry_brackets", "journal_IF7.dds"),
        ("journal_quest_bullet_updated", "inventory_I1C5.dds"),
        ("journal_quest_bullet_completed", "journal_I136.dds"),
        ("journal_quest_bullet_active", "inventory_I1C3.dds"),
    ):
        loaded = loader(resource)
        if loaded is None:
            raise SystemExit(f"missing journal art resource {resource}")
        rgba, w, h = loaded
        save(name, rgba, w, h, resource)

    save(
        "journal_active_ornament",
        render_sprite(movie, loader, 218, 395, 58),
        395,
        58,
        "journal.gfx ActiveStar_mc",
    )

    for name, sprite, width, height in (
        ("journal_scroll_arrow_up", 267, 30, 30),
        ("journal_scroll_arrow_down", 298, 30, 30),
        ("journal_scroll_thumb", 285, 30, 30),
        ("journal_scroll_shaft", 273, 20, 40),
    ):
        save(
            name,
            render_sprite(movie, loader, sprite, width, height),
            width,
            height,
            f"journal.gfx scrollbar sprite {sprite}",
        )

    for tab, (sprite, rollover, down, _x, _y) in enumerate(NAV):
        save(
            f"journal_nav_{tab}_normal",
            render_sprite(
                movie,
                loader,
                sprite,
                NAV_CANVAS,
                NAV_CANVAS,
                overrides={rollover: 0},
                anchor=NAV_ANCHOR,
            ),
            NAV_CANVAS,
            NAV_CANVAS,
            f"journal.gfx nav icon {tab}",
        )
        save(
            f"journal_nav_{tab}_hover",
            render_sprite(
                movie,
                loader,
                sprite,
                NAV_CANVAS,
                NAV_CANVAS,
                overrides={rollover: 29},
                anchor=NAV_ANCHOR,
            ),
            NAV_CANVAS,
            NAV_CANVAS,
            f"journal.gfx nav icon {tab} hover",
        )
        save(
            f"journal_nav_{tab}_selected",
            render_sprite(
                movie,
                loader,
                sprite,
                NAV_CANVAS,
                NAV_CANVAS,
                overrides={rollover: 0, down: 1},
                anchor=NAV_ANCHOR,
            ),
            NAV_CANVAS,
            NAV_CANVAS,
            f"journal.gfx nav icon {tab} selected",
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
