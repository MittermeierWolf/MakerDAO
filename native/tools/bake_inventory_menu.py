#!/usr/bin/env python3
"""Bake the in-game Inventory interface art from ``inventory.gfx``.

Writes raw straight-alpha RGBA + ``.size`` pairs next to the menu prefix
(default ``native/build/menu``).  The geometry comes from the shipped
Scaleform movie root frame 24 (fade-in settled) plus the exported item
templates:

  inventory_base.{rgba,size}        1024x768 static chrome (bookback.gfx frame
                                     25 open book without its opaque BlackBack
                                     layer, inventory.gfx page art,
                                     header strips, name bar, paper-doll panel
                                     frame + gold filigree, 11 equipment slots
                                     with silhouette art, stat icons,
                                     XP/capacity bars, category-row backing,
                                     sort dropdown, parchment watermark,
                                     settled blood)
  inventory_close_{normal,hover}    red X close button (27x27)
  inventory_sort_{normal,hover,down} 190x32 "Sort by type" dropdown button
  inventory_nav_{0..6}_{normal,hover,selected}  80x80 category tab icons
                                    (anchor 12,12)
  inventory_arrow_{left,right}_{normal,hover,down}  35x30 char-select arrows
  inventory_slot_highlight          96x96 circular gold equipment-slot
                                    highlight (ItemSlot_Highlight ripple)
  inventory_entry_highlight         70x70 square gold row highlight
                                    (ItemEntry roll-state PendingHighlight)
  inventory_slot_bg                 80x80 bare equipment slot background
  inventory_tooltip_bg              80x71 tooltips.gfx TooltipBackground (9-slice 24.5/24.25..56.5/48.75)
  inventory_scroll_arrow_{up,down}_{normal,hover,down} 52x60 Scrollbar arrow states (anchor 16,16)
  inventory_scroll_thumb_{normal,hover,down}           46x50 scrollThumb states (anchor 10,10)
  inventory_scroll_shaft            13x34 tiled scrollbar shaft tile
  inventory_icon_frame              36x36 item-row icon frame (inventory_I4E)
  inventory_capacity_fill           348x9 progress-bar fill gradient
  inventory_capacity_frame_00..99   356x18 Download_ProgressBar fill strips;
                                    Inventory.as picks gotoAndStop(percent*100)
  inventory_lock_icon               36x56 reconstructed paper-doll keyhole
                                    indicator (anchor = stage 362,530)
  inventory_base.png                preview on a dark backdrop

Dynamic content (texts, character paper-doll render, equipped item icons,
inventory rows, scrollbar, capacity fill) is drawn by the C++ renderer.

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_inventory_menu.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import math
import sys
from dataclasses import replace
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gfx import (  # noqa: E402
    Matrix,
    Placement,
    Sprite,
    _draw_display,
    link_imports,
    parse_movie,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402

# Root depths of inventory.gfx frame 24 (settled fade-in) that carry the static
# chrome.  Dynamic/text layers are omitted:
#   evidence: inventory.gfx root frames 0..51 (frame 24 has all 24 depths at
#   alpha 1.0; frames 29+ begin the close fade-out).
STATIC_DEPTHS = (3, 7, 9, 26, 36, 38, 66, 118, 121, 123, 129, 131, 133, 139, 147, 177,
                 201, 355, 357)

# 229 Equipment_mc sits at root (41,59); its hero slot set (inv_slots_all at
# depth 32) and weapon-set toggle (depth 125) are extracted from frame 11 so the
# creature-specific dog/shale slot sets are not baked.
EQUIPMENT_SPRITE = 386
EQUIPMENT_FRAME = 11

# Sprites whose own frame is advanced at the settled state (the oracle renders
# frame 0 unless overridden).
FRAME_OVERRIDES = {
    348: 20,   # inv_slots_all: all 11 slots visible (stable frames 13..35)
    838: 200,  # blood intro settled (frames 150..203 identical; 204+ fades on close)
}

# Named placeholder layers: hit areas are green rectangles, the item-list
# viewport/drop area are solid red/green, the scrollbar/overlay are conditional
# and all texts are drawn by the C++ renderer.
HIDDEN_NAMES = {
    "TextField",
    "HitArea_mc",
    "Viewport_mc",
    "ItemListDropArea_mc",
    "Scrollbar_mc",
    "FullOverlay_mc",
    "PaperDollFlash_mc",
    "IconDestroyDropTarget_mc",
    "Scrollable_mc",
    "Equipment_mc",
    "ItemCategories_mc",
    "RadialMenu_mc",
    "ButtonText_MC",
    "EquipmentHeader",
    "InventoryHeader",
    "EffectBar_mc",
    "Disabled_mc",
}

# Nav tab icons (icon0..icon6) and their inner RollOver_mc / Down_mc characters.
NAV_TABS = (
    (399, 394, 397),  # backpack / all
    (409, 404, 407),  # weapons
    (419, 414, 417),  # armor
    (429, 424, 427),  # accessories
    (439, 434, 437),  # other
    (450, 444, 447),  # reagents
    (460, 455, 458),  # plot items
)
NAV_CANVAS = 80
NAV_ANCHOR = 12

HIGHLIGHT_CANVAS = 96
SLOT_HIGHLIGHT_ANCHOR = 6
ENTRY_HIGHLIGHT_ANCHOR = 9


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


def neutralize_chroma(movie) -> None:
    """Drop the paper-doll chroma-key fill (bitmap 4, solid green 450x640).

    The real game swaps it for a live 3D character render; our base keeps the
    black panel shape beneath it and the renderer blits the character on top.
    """
    for shape in movie.shapes.values():
        shape.polygons = [
            entry for entry in shape.polygons
            if entry[0].bitmap != 4 and entry[0].color != (255, 0, 255, 255)
        ]
        shape.fills = [style for style in shape.fills if style.bitmap != 4]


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


def bake_base(bookback, bookback_loader, movie, loader, out_dir: Path) -> None:
    width, height = movie.stage_width, movie.stage_height
    canvas = bytearray(width * height * 4)
    # Open book cover/pages from bookback.gfx frame 25, like bake_journal_menu.py.
    # Skip BlackBack (depth 1): the original inventory screen keeps the
    # blurred game world and HUD visible around the open book instead of an
    # opaque black stage backdrop.
    bookback_frame = bookback.frames[25]
    bookback_display = {3: bookback_frame[3]} if 3 in bookback_frame else bookback_frame
    _draw_display(bookback, bookback_display, Matrix(), canvas, width, height,
                  image_loader=bookback_loader)
    frame = movie.frames[24]
    display = {depth: frame[depth] for depth in STATIC_DEPTHS if depth in frame}
    _draw_display(movie, display, Matrix(), canvas, width, height, image_loader=loader,
                  frame_overrides=FRAME_OVERRIDES, hidden=HIDDEN_NAMES)
    # Equipment_mc at (41,59): hero slot set (inv_slots_all) plus the weapon-set
    # toggle button.  The stable all-slots frame (348 frame 20) is baked via a
    # synthetic sprite with the light-sweep glow (depth 90) and its green clip
    # rectangle (depth 89) dropped: the SWF only plays that sweep on hover and
    # offline it renders as a grey wash over the slots.
    equipment_frame = movie.sprites[EQUIPMENT_SPRITE].frames[EQUIPMENT_FRAME]
    slots_frame = {
        depth: placement
        for depth, placement in movie.sprites[348].frames[20].items()
        if depth not in (89, 90)
    }
    synthetic_id = max(movie.sprites) + 1
    movie.sprites[synthetic_id] = Sprite(frames=[slots_frame])
    slot_placement = replace(equipment_frame[32], character=synthetic_id)
    synthetic = {1: slot_placement, 3: equipment_frame[125]}
    _draw_display(movie, synthetic, Matrix(tx=41.0 * 20.0, ty=59.0 * 20.0), canvas, width,
                  height, image_loader=loader, hidden=HIDDEN_NAMES)
    rgba = straight_rgba(canvas)
    write_rgba(out_dir / "inventory_base", rgba, width, height)
    print(f"baked inventory_base.rgba {width}x{height} from bookback.gfx + inventory.gfx")

    preview = bytearray(rgba)
    background = (20, 20, 20)
    for index in range(0, len(preview), 4):
        alpha = preview[index + 3] / 255.0
        for channel in range(3):
            preview[index + channel] = int(
                preview[index + channel] * alpha + background[channel] * (1.0 - alpha)
            )
        preview[index + 3] = 255
    write_png(str(out_dir / "inventory_base.png"), width, height, bytes(preview))


def make_lock_icon() -> tuple[bytes, int, int]:
    """Approximate the dynamically-drawn green paper-doll keyhole indicator.

    The SWF draws this control at runtime (no atlas crop exists); the
    reference screen shows two faint green upward chevrons above a 27x27
    neon-green square frame with a pale lime inner glow and a dark keyhole
    silhouette (round head + stem).
    """
    width, height = 36, 56
    out = bytearray(width * height * 4)

    def blend(x: int, y: int, r: float, g: float, b: float, a: float) -> None:
        if x < 0 or y < 0 or x >= width or y >= height or a <= 0.0:
            return
        a = min(1.0, a)
        index = (y * width + x) * 4
        old_a = out[index + 3] / 255.0
        out_a = a + old_a * (1.0 - a)
        if out_a <= 0.0:
            return
        for channel, value in enumerate((r, g, b)):
            blended = (value * a + out[index + channel] * old_a * (1.0 - a)) / out_a
            out[index + channel] = int(max(0.0, min(255.0, blended)) + 0.5)
        out[index + 3] = int(min(255.0, out_a * 255.0) + 0.5)

    # Canvas origin is stage (362,530): square frame at (8,23)-(34,51).
    left, top, right, bottom = 8.0, 23.0, 34.0, 51.0
    for y in range(2, 18):
        for x in range(6, 30):
            # Two up-pointing chevrons, faint dark green.
            for base in (7.0, 13.0):
                line_y = base + abs(x - 18) * 0.55
                dy = y - line_y
                if -0.5 <= dy < 2.2:
                    blend(x, y, 26, 104, 32, 0.85 if dy < 1.0 else 0.45)
    for y in range(18, height):
        for x in range(0, width):
            ox = max(left - x, x - right, 0.0)
            oy = max(top - y, y - bottom, 0.0)
            outside = math.hypot(ox, oy)
            if outside > 0.0:
                if outside < 3.0:
                    blend(x, y, 16, 96, 24, 0.55 * (1.0 - outside / 3.0))
                continue
            edge = min(x - left, right - x, y - top, bottom - y)
            if edge <= 1.4:
                blend(x, y, 4, 120, 18, 0.95)
            elif edge <= 3.0:
                blend(x, y, 18, 214, 40, 0.98)
            elif edge <= 3.8:
                blend(x, y, 120, 250, 96, 0.7)
            else:
                cx, cy = 21.0, 37.0
                glow = max(0.0, 1.0 - math.hypot((x - cx) / 11.0, (y - cy) / 12.0))
                blend(x, y, 8, 46, 12, 0.9)
                blend(x, y, 150, 236, 78, 0.78 * glow)
                blend(x, y, 224, 252, 168, 0.55 * glow * glow)
    # Keyhole: round head + narrow stem in dark green silhouette.
    for y in range(25, 48):
        for x in range(10, 32):
            head = math.hypot((x - 21.0) / 3.8, (y - 33.0) / 4.2) <= 1.0
            stem = 19.6 <= x <= 22.4 and 34.0 <= y <= 45.0
            if head or stem:
                blend(x, y, 8, 24, 10, 0.94)
    # Straighten alpha.
    for index in range(0, len(out), 4):
        alpha = out[index + 3]
        if alpha == 0:
            continue
        if alpha < 255:
            inverse = 255.0 / alpha
            for channel in range(3):
                out[index + channel] = min(255, int(out[index + channel] * inverse + 0.5))
    return bytes(out), width, height


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?", default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manager = ResourceManager(args.root, use_cache=True)
    loader = ImageLoader(manager)
    movie = parse_movie(manager.read_resolution(manager.resolve("inventory.gfx")))
    bookback = parse_movie(manager.read_resolution(manager.resolve("bookback.gfx")))
    cache: dict[str, object] = {}

    def load_movie(url: str):
        key = url.lower()
        if key not in cache:
            name = key[:-4] + ".gfx" if key.endswith(".swf") else key
            cache[key] = parse_movie(manager.read_resolution(manager.resolve(name)))
        return cache[key]

    link_imports(movie, load_movie)
    neutralize_chroma(movie)
    bake_base(bookback, loader, movie, loader, out_dir)

    def save(name: str, rgba_data: bytes, w: int, h: int, source: str) -> None:
        write_rgba(out_dir / name, rgba_data, w, h)
        print(f"baked {name}.rgba {w}x{h} from {source}")

    save("inventory_close_normal",
         render_sprite(movie, loader, 803, 27, 27, overrides={802: 0}, hidden={"HitArea_mc"}),
         27, 27, "inventory.gfx CloseButton")
    save("inventory_close_hover",
         render_sprite(movie, loader, 803, 27, 27, overrides={802: 1}, hidden={"HitArea_mc"}),
         27, 27, "inventory.gfx CloseButton hover")

    save("inventory_sort_normal",
         render_sprite(movie, loader, 761, 190, 32, overrides={752: 0},
                       hidden={"ButtonText_MC", "HitArea_mc"}),
         190, 32, "inventory.gfx PickerParentButton")
    save("inventory_sort_hover",
         render_sprite(movie, loader, 761, 190, 32, overrides={752: 1},
                       hidden={"ButtonText_MC", "HitArea_mc"}),
         190, 32, "inventory.gfx PickerParentButton hover")
    save("inventory_sort_down",
         render_sprite(movie, loader, 761, 190, 32, overrides={758: 1},
                       hidden={"ButtonText_MC", "HitArea_mc"}),
         190, 32, "inventory.gfx PickerParentButton down")

    for tab, (sprite, rollover, down) in enumerate(NAV_TABS):
        for state, overrides in (("normal", {rollover: 0}), ("hover", {rollover: 1}),
                                 ("selected", {down: 1})):
            save(f"inventory_nav_{tab}_{state}",
                 render_sprite(movie, loader, sprite, NAV_CANVAS, NAV_CANVAS,
                               overrides=overrides, hidden={"HitArea_mc"}, anchor=NAV_ANCHOR),
                 NAV_CANVAS, NAV_CANVAS, f"inventory.gfx nav icon {tab} {state}")

    for name, sprite, rollover, down in (("left", 634, 628, 632), ("right", 644, 638, 642)):
        for state, overrides in (("normal", {rollover: 0}), ("hover", {rollover: 1}),
                                 ("down", {down: 1})):
            save(f"inventory_arrow_{name}_{state}",
                 render_sprite(movie, loader, sprite, 35, 30, overrides=overrides,
                               hidden={"HitArea_mc"}),
                 35, 30, f"inventory.gfx charselect {name} arrow {state}")

    # ItemSlot_Highlight (sprite 61): frame 9 fades the wrapper in, its nested
    # 44-frame ripple sprite 60 starts invisible (frame 0), so pin the ring to
    # a visible single-ring frame.
    save("inventory_slot_highlight",
         render_sprite(movie, loader, 61, HIGHLIGHT_CANVAS, HIGHLIGHT_CANVAS,
                       overrides={61: 9, 60: 12}, anchor=SLOT_HIGHLIGHT_ANCHOR),
         HIGHLIGHT_CANVAS, HIGHLIGHT_CANVAS, "inventory.gfx ItemSlot_Highlight")
    # ItemEntry hover state: that square gold frame is PendingHighlight (sprite
    # 135, abilities_I34.dds), not ItemEntry_Highlight (the circular ring).
    save("inventory_entry_highlight",
         render_sprite(movie, loader, 135, 70, 70, anchor=14),
         70, 70, "inventory.gfx PendingHighlight")
    save("inventory_icon_frame",
         render_sprite(movie, loader, 80, 36, 36),
         36, 36, "inventory.gfx ItemEntry icon frame (inventory_I4E)")
    save("inventory_slot_bg",
         render_sprite(movie, loader, 159, 80, 80, overrides={159: 0}),
         80, 80, "inventory.gfx ItemSlot_bu_m")

    tooltip_bg = loader("Tooltips_I26.dds")
    if tooltip_bg is not None:
        save("inventory_tooltip_bg", tooltip_bg[0], tooltip_bg[1], tooltip_bg[2],
             "tooltips.gfx TooltipBackground (Tooltips_I26.dds)")
    fill_crop = loader("inventory_I314.dds")
    if fill_crop is not None:
        save("inventory_capacity_fill", fill_crop[0], fill_crop[1], fill_crop[2],
             "inventory.gfx ProgressBar fill (inventory_I314.dds)")
    # Capacity bar: root depth 26 ProgressBar_mc wraps Download_ProgressBar
    # (sprite 790), a 100-frame fill animation; Inventory.as UpdateCapacity
    # does gotoAndStop(BackpackSize / BackpackMaxSize * totalFrames).  Bake the
    # transparent filled strips for every frame so the renderer picks the same
    # frame the retail screen shows.
    progress_movie = parse_movie(manager.read_resolution(manager.resolve("inventory.gfx")))
    neutralize_chroma(progress_movie)
    progress = progress_movie.sprites[790]
    for frame in range(len(progress.frames)):
        write_rgba(out_dir / f"inventory_capacity_frame_{frame:02d}",
                   render_sprite(progress_movie, loader, 790, 356, 18,
                                 overrides={790: frame}),
                   356, 18)
    print(f"baked inventory_capacity_frame_00..{len(progress.frames) - 1:02d}.rgba "
          "356x18 from inventory.gfx Download_ProgressBar")
    # SharedLibrary.Scrollbar (sprite 259) parts: the list uses the bar only
    # when Scrollable.YPosition has a non-empty range (HideMovie otherwise).
    # UpArrow_mc 227 / DownArrow_mc 258: RollOver_mc 222/253 is a 10-frame
    # glow (frame 0 normal .. frame 9 full hover glow); Down_mc 226/257 has an
    # empty frame 0 and the pressed overlay at frame 1.
    for arrow_name, sprite, rollover, down in (("up", 227, 222, 226), ("down", 258, 253, 257)):
        for state, overrides in (("normal", {rollover: 0, down: 0}), ("hover", {rollover: 9, down: 0}),
                                 ("down", {rollover: 9, down: 1})):
            save(f"inventory_scroll_arrow_{arrow_name}_{state}",
                 render_sprite(movie, loader, sprite, 52, 60, overrides=overrides,
                               hidden={"HitArea_mc"}, anchor=16),
                 52, 60, f"inventory.gfx scrollbar {arrow_name} arrow {state}")
    for state, overrides in (("normal", {240: 0, 244: 0}), ("hover", {240: 9, 244: 0}),
                             ("down", {240: 9, 244: 1})):
        save(f"inventory_scroll_thumb_{state}",
             render_sprite(movie, loader, 245, 46, 50, overrides=overrides,
                           hidden={"HitArea_mc"}, anchor=10),
             46, 50, f"inventory.gfx scrollbar thumb {state}")
    # Track shaft (Track_mc 233 -> shape 13x34 with a tiled fill); the
    # renderer repeats this tile vertically to the Slider height.
    save("inventory_scroll_shaft",
         render_sprite(movie, loader, 233, 13, 34, hidden={"HitArea_mc"}),
         13, 34, "inventory.gfx scrollbar shaft (repeating tile)")
    lock_rgba, lock_w, lock_h = make_lock_icon()
    save("inventory_lock_icon", lock_rgba, lock_w, lock_h,
         "reconstructed paper-doll keyhole indicator")
    # SharedLibrary.ApprovalBar (inventory.gfx root 685 at stage 123,554):
    # static bar (280x18 at 13,42) + end icons (30x32 at 4,30 and 278,30),
    # baked at anchor 10 in a 330x80 canvas with the moving rating marker
    # (Anim_Rating_mc 669) and alpha-0 hit/anim layers hidden. The rating
    # marker is sprite 668 (shape 667, 23x26) whose x is -8..233 across the
    # 100-frame Anim_Rating timeline; GotoAndStopPercent((rating+100)/200).
    save("inventory_approval_bar",
         render_sprite(movie, loader, 685, 330, 80,
                       hidden={"Anim_Rating_mc", "ApprovalAnimNeg_mc", "ApprovalAnimPos_mc",
                               "HitArea_mc"},
                       anchor=10),
         330, 80, "inventory.gfx ApprovalBar static bar + end icons")
    save("inventory_approval_marker",
         render_sprite(movie, loader, 668, 23, 26),
         23, 26, "inventory.gfx ApprovalBar rating marker")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
