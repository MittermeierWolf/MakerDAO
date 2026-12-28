#!/usr/bin/env python3
"""Bake the in-game main HUD art from the shipped Scaleform movies.

Writes straight-alpha RGBA + ``.size`` pairs into the menu art directory
(default ``native/build/menu``).  The runtime has no GFx interpreter, so the
HUD loads these baked layers directly:

  hud_portrait_dark.{rgba,size}       114x113 dark backdrop ring (portraits.gfx
                                      sprite 196 -> Portraits_IC2.dds)
  hud_portrait_frame.{rgba,size}      114x113 ornate frame (sprite 62 ->
                                      Portraits_I3C.dds)
  hud_portrait_selected.{rgba,size}   114x113 selected glow ring (sprite 98 ->
                                      Portraits_I60.dds)
  hud_portrait_bg.{rgba,size}         74x74 class backdrop sphere (sprite 118
                                      -> levelUp_I158.dds), drawn at +20,+20
  hud_portrait_placeholder.{rgba,size} 72x72 default skull portrait (sprite
                                      111 -> Portraits_I65.dds) for a party
                                      member whose head snapshot failed
  hud_portrait_health.{rgba,size}     1140x1130 sheet, 10x10 frames of the
                                      left health arc (sprite 71, 100 frames)
  hud_portrait_mana.{rgba,size}       1140x1130 sheet, right mana arc in blue
                                      (sprite 95, Progress frame overrides)
  hud_portrait_stamina.{rgba,size}    1140x1130 sheet, right stamina arc in
                                      gold (sprite 95)
  hud_party_buttons.{rgba,size}        114x76 atlas, 3 columns x 2 rows of
                                      38x38 behaviour buttons below the
                                      portraits (row 0 select-all, row 1
                                      hold-position; cols normal/hover/down;
                                      sprites 39 / 31)
  hud_navbar_bar.{rgba,size}          449x49 top menu plaque (navbar.gfx)
  hud_nav_icons.{rgba,size}           558x186 atlas of the nine icons in a
                                      62x62 cell (row 0 normal, 1 hover,
                                      2 down); the button origin is cell
                                      pixel (6,6)
  hud_minimap_frame.{rgba,size}       204x230 minimap cluster cropped from
                                      stage x=820,y=0 (minimap.gfx frame 24
                                      without map/black background/label)
  hud_minimap_buttons.{rgba,size}     84x27 atlas: normal/hover/down of the
                                      zoom button (28x27 cells)
  hud_minimap_player.{rgba,size}      16x16 gold player marker

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_hud.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import hashlib
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gfx import Matrix, Placement, _draw_display, parse_movie  # noqa: E402
from dao_port.resource_manager import ResourceManager  # noqa: E402

CELL_W = 114
CELL_H = 113
SHEET_COLS = 10
SHEET_ROWS = 10
NAV_CELL = 62
NAV_ANCHOR = 6
NAV_ICONS = [
    # (key, wrapper, RollOver_mc, Down_mc)
    ("character", 15, 12, 6),
    ("ability", 26, 25, 19),
    ("skills", 36, 35, 29),
    ("inventory", 55, 46, 40),
    ("journal", 66, 65, 59),
    ("map", 77, 76, 70),
    ("tactics", 87, 86, 81),
    ("party", 100, 94, 95),
    ("escape", 111, 110, 104),
]
MINIMAP_CROP_X = 820
MINIMAP_W = 204
MINIMAP_H = 230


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


def render_display(
    movie,
    loader: ImageLoader,
    display: dict[int, Placement],
    width: int,
    height: int,
    matrix: Matrix | None = None,
    **kwargs,
) -> bytes:
    canvas = bytearray(width * height * 4)
    _draw_display(movie, display, matrix or Matrix(), canvas, width, height, 0, loader, **kwargs)
    return straight_rgba(canvas)


def render_sprite(
    movie,
    loader: ImageLoader,
    character: int,
    width: int,
    height: int,
    anchor_x: float = 0.0,
    anchor_y: float = 0.0,
    **kwargs,
) -> bytes:
    placement = Placement(
        character=character,
        has_character=True,
        matrix=Matrix(tx=anchor_x * 20.0, ty=anchor_y * 20.0),
        has_matrix=True,
    )
    return render_display(movie, loader, {1000: placement}, width, height, **kwargs)


def pack_cells(frames: list[bytes], cell_width: int, cell_height: int, columns: int,
               rows: int) -> bytes:
    """Pack equally sized RGBA cells into a ``columns`` x ``rows`` atlas, row-major."""
    if len(frames) != columns * rows:
        raise ValueError(f"expected {columns * rows} frames, got {len(frames)}")
    width = cell_width * columns
    out = bytearray(width * cell_height * rows * 4)
    for index, frame in enumerate(frames):
        column = index % columns
        row = index // columns
        for y in range(cell_height):
            source = y * cell_width * 4
            target = ((row * cell_height + y) * width + column * cell_width) * 4
            out[target:target + cell_width * 4] = frame[source:source + cell_width * 4]
    return bytes(out)


def sheet_frames(frames: list[bytes]) -> bytes:
    """Pack 100 114x113 progress frames into a 10x10 sheet, row-major."""
    return pack_cells(frames, CELL_W, CELL_H, SHEET_COLS, SHEET_ROWS)


def bake_portraits(movie, loader: ImageLoader, out_dir: Path) -> None:
    write_rgba(out_dir / "hud_portrait_dark", render_sprite(movie, loader, 196, CELL_W, CELL_H),
               CELL_W, CELL_H)
    write_rgba(out_dir / "hud_portrait_frame", render_sprite(movie, loader, 62, CELL_W, CELL_H),
               CELL_W, CELL_H)
    write_rgba(out_dir / "hud_portrait_selected",
               render_sprite(movie, loader, 98, CELL_W, CELL_H), CELL_W, CELL_H)
    write_rgba(out_dir / "hud_portrait_bg", render_sprite(movie, loader, 118, 74, 74), 74, 74)
    write_rgba(out_dir / "hud_portrait_placeholder",
               render_sprite(movie, loader, 111, 72, 72), 72, 72)

    # Health arc: health progress wrapper 71 contains Progress_mc (sprite 70)
    # with 100 frames.  Mana/stamina wrapper 95 contains Progress_mc (sprite 94)
    # with four parallel tracks; hide the other class's layers so only the blue
    # mana or gold stamina pair is drawn.
    health: list[bytes] = []
    mana: list[bytes] = []
    stamina: list[bytes] = []
    for index in range(SHEET_COLS * SHEET_ROWS):
        health.append(
            render_sprite(movie, loader, 71, CELL_W, CELL_H, frame_overrides={70: index})
        )
        mana.append(
            render_sprite(
                movie,
                loader,
                95,
                CELL_W,
                CELL_H,
                frame_overrides={94: index},
                hidden={"StaminaBackground_mc", "Stamina_mc"},
            )
        )
        stamina.append(
            render_sprite(
                movie,
                loader,
                95,
                CELL_W,
                CELL_H,
                frame_overrides={94: index},
                hidden={"ManaBackground_mc", "Mana_mc"},
            )
        )
    sheet_width = CELL_W * SHEET_COLS
    sheet_height = CELL_H * SHEET_ROWS
    write_rgba(out_dir / "hud_portrait_health", sheet_frames(health), sheet_width, sheet_height)
    write_rgba(out_dir / "hud_portrait_mana", sheet_frames(mana), sheet_width, sheet_height)
    write_rgba(out_dir / "hud_portrait_stamina", sheet_frames(stamina), sheet_width, sheet_height)

    cells: list[bytes] = []
    for wrapper, rollover, down in ((39, 38, 37), (31, 30, 26)):
        cells.append(render_sprite(movie, loader, wrapper, 38, 38))
        cells.append(
            render_sprite(movie, loader, wrapper, 38, 38, frame_overrides={rollover: 9})
        )
        cells.append(
            render_sprite(movie, loader, wrapper, 38, 38, frame_overrides={down: 1})
        )
    write_rgba(out_dir / "hud_party_buttons", pack_cells(cells, 38, 38, 3, 2), 114, 76)


def bake_navbar(movie, loader: ImageLoader, out_dir: Path) -> None:
    write_rgba(out_dir / "hud_navbar_bar", render_sprite(movie, loader, 115, 449, 49), 449, 49)
    # Row 0 = normal, row 1 = hover, row 2 = pressed; one 62x62 cell per icon.
    cells: list[bytes] = []
    for state in ("normal", "hover", "down"):
        for _key, wrapper, rollover, down in NAV_ICONS:
            overrides = {} if state == "normal" else (
                {rollover: 9} if state == "hover" else {down: 1}
            )
            cells.append(
                render_sprite(movie, loader, wrapper, NAV_CELL, NAV_CELL,
                              anchor_x=NAV_ANCHOR, anchor_y=NAV_ANCHOR,
                              frame_overrides=overrides, hidden={"New_mc"})
            )
    write_rgba(out_dir / "hud_nav_icons",
               pack_cells(cells, NAV_CELL, NAV_CELL, 9, 3),
               NAV_CELL * 9, NAV_CELL * 3)


def bake_minimap(movie, loader: ImageLoader, out_dir: Path) -> None:
    # Final settled panel frame (24): frame rings, border, lens, filigree and
    # zoom button; the map, black backing circle and area label are runtime
    # layers.  Root is at stage (841,-1); the cluster crop starts at x=820.
    root = dict(movie.frames[0])
    canvas_display: dict[int, Placement] = {}
    for depth, placement in root.items():
        canvas_display[depth] = placement
    write_rgba(
        out_dir / "hud_minimap_frame",
        render_display(
            movie,
            loader,
            canvas_display,
            MINIMAP_W,
            MINIMAP_H,
            matrix=Matrix(tx=-MINIMAP_CROP_X * 20.0),
            frame_overrides={81: 24},
            hidden={"BlackBackground_mc", "MapContainer_mc", "AreaName_mc"},
        ),
        MINIMAP_W,
        MINIMAP_H,
    )
    # mm_button frame 0 stacks its normal ring (Minimap_I33) and the
    # four-way expand arrow (Minimap_I36) — the retail HUD shows both.  The
    # down sprite is a 6-frame white glow fade of Minimap_I39; use half glow
    # for hover and full glow for pressed.
    cells = [
        render_sprite(movie, loader, 60, 28, 27),
        render_sprite(movie, loader, 60, 28, 27, frame_overrides={59: 3}),
        render_sprite(movie, loader, 60, 28, 27, frame_overrides={59: 5}),
    ]
    write_rgba(out_dir / "hud_minimap_buttons", pack_cells(cells, 28, 27, 3, 1), 84, 27)
    write_rgba(out_dir / "hud_minimap_player",
               render_sprite(movie, loader, 15, 16, 16, anchor_x=8.0, anchor_y=8.0), 16, 16)


def bake_previews(out_dir: Path) -> None:
    """Small PNG previews of the baked sheets for human inspection."""
    try:
        from PIL import Image  # noqa: PLC0415 - optional preview dependency
    except ImportError:
        return

    def load(prefix: str) -> tuple[int, int, bytes]:
        width, height = (int(part) for part in
                         (out_dir / f"{prefix}.size").read_text().split())
        return width, height, (out_dir / f"{prefix}.rgba").read_bytes()

    width, height, rgba = load("hud_portrait_health")
    Image.frombytes("RGBA", (width, height), rgba).resize((width // 2, height // 2)).save(
        out_dir / "hud_portrait_health_preview.png")
    width, height, rgba = load("hud_minimap_frame")
    Image.frombytes("RGBA", (width, height), rgba).save(out_dir / "hud_minimap_preview.png")
    width, height, rgba = load("hud_navbar_bar")
    Image.frombytes("RGBA", (width, height), rgba).save(out_dir / "hud_navbar_preview.png")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out_dir", nargs="?", type=Path,
                        default=REPO_ROOT / "native" / "build" / "menu")
    args = parser.parse_args(argv)

    manager = ResourceManager(args.root, use_cache=True)
    loader = ImageLoader(manager)
    args.out_dir.mkdir(parents=True, exist_ok=True)

    sources = ["portraits.gfx", "navbar.gfx", "minimap.gfx"]
    movies = {}
    for name in sources:
        resolution = manager.resolve(name)
        if resolution.winner is None:
            raise SystemExit(f"hud bake: {name} not found in install")
        payload = manager.read_resolution(resolution)
        digest = hashlib.sha256(payload).hexdigest()
        print(f"hud bake: {name} <- {resolution.winner.container}:{resolution.winner.name} "
              f"sha256={digest} bytes={len(payload)}")
        movies[name] = parse_movie(payload)

    bake_portraits(movies["portraits.gfx"], loader, args.out_dir)
    bake_navbar(movies["navbar.gfx"], loader, args.out_dir)
    bake_minimap(movies["minimap.gfx"], loader, args.out_dir)
    bake_previews(args.out_dir)
    print(f"hud bake: wrote HUD art into {args.out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
