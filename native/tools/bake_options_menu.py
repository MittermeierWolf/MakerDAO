#!/usr/bin/env python3
"""Bake the Options menu art from ``optionsmenu.gfx`` for the native runtime.

Outputs (next to the title menu prefix, default ``native/build/menu``):

  options_game.{rgba,size}    2048x1536 static chrome/content for the Game tab
  options_controls.{rgba,size}    Controls tab (Key Bindings viewport empty)
  options_audio.{rgba,size}       Audio tab
  options_video.{rgba,size}       Video tab
  options_online.{rgba,size}      Online tab
  options_checkmark.{rgba,size}   21x20 checked-box glyph
  options_slider_thumb.{rgba,size} 29x29 slider thumb
  options_picker_row.{rgba,size}  355x19 dropdown row background
  options_<tab>.png               previews for humans
  options_labels.txt             static label placements for runtime FreeType

The bases keep the control frames and chrome from the GFX timeline, but hide
the dynamic pieces the runtime draws per state (checkbox ticks, picker
values, slider values/thumbs) and all static text labels, which move to
``options_labels.txt`` for FreeType rendering.  The selected tab uses
``Down_mc`` frame 0 (the brighter trim) while inactive tabs use frame 1, and
inactive tab captions get the shipped 50% dimming.  The install's
``nogard.ttf`` / ``nogard_text.ttf`` UI faces are copied beside the baked art
so the runtime FreeType labels use the same typography as the GFX vector
fonts.  Bitmap fills are sampled bilinearly to match the original GPU sampler.
DefineScale9Grid (tag 78) is honoured (panel sprite 289, checkbox 304, picker
list background 218, scrollbar track 131) so the small 86x103 panel atlas keeps
its corners/ornaments at native size and only stretches the centre instead of
turning the 11x6 stretch into a flame-like border.

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_options_menu.py <root> [out_dir]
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
from dao_port.talk_table import read_talk_table  # noqa: E402

TABS = {
    "game": 9,
    "controls": 19,
    "audio": 29,
    "video": 39,
    "online": 49,
}
TABS_INDEX = {"game": 0, "controls": 1, "audio": 2, "video": 3, "online": 4}

# Localization.as string refs used by OptionsMenu.as / OptionsUtils.as.
LABEL_STRREFS = {
    "GameTab_mc": 325566,
    "ControlsTab_mc": 325567,
    "AudioTab_mc": 325568,
    "VideoTab_mc": 325569,
    "OnlineTab_mc": 376832,
    "OptionsHeader_mc": 169423,
    "OK_mc": 325483,
    "Cancel_mc": 325484,
    "RestoreDefaults_mc": 325565,
    # Game
    "OptDifficulty_mc": 325576,
    "OptPlotAssist_mc": 325579,
    "OptEnableGore_mc": 325577,
    "OptAutoPause_mc": 325581,
    "OptAutoSave_mc": 325582,
    "OptLootShimmer_mc": 400704,
    "OptSubtitles_mc": 325583,
    "OptPartyDamage_mc": 325587,
    "OptHostileDamage_mc": 325588,
    "OptShowSpecialMoveFloaties_mc": 393717,
    "OptShowTutorials_mc": 325578,
    # Controls
    "OptMouseLook_mc": 325589,
    "OptZoom_mc": 325590,
    "OptInverseX_mc": 325591,
    "OptInverseY_mc": 325592,
    "OptSwapMouseButtons_mc": 393718,
    # Audio
    "OptDisableSound_mc": 325593,
    "OptDisableMusic_mc": 325594,
    "OptDisableDialog_mc": 325595,
    "OptUseStereoSound_mc": 400511,
    "OptSoundFXVolume_mc": 325596,
    "OptDialogVolume_mc": 325597,
    "OptMusicVolume_mc": 325598,
    # Video
    "OptFullscreen_mc": 325599,
    "OptResolution_mc": 325600,
    "OptVSync_mc": 325602,
    "OptGamma_mc": 325606,
    "OptTextureQuality_mc": 376831,
    "OptGraphicsDetail_mc": 376830,
    "OptFBFX_mc": 325611,
    "OptAntialiasing_mc": 325616,
    # Online
    "OptSendTelemetry_mc": 376834,
    "OptAutoDLOldEntitlements_mc": 376837,
    "OptAutoScreenshot_mc": 377347,
    "OptAutoScreenshotNotification_mc": 398680,
    "OptUploadScreen_mc": 376838,
    "OptAutoUploadProfile_mc": 376840,
    # Dynamic value fields are drawn by the runtime.
    "PickerButton_mc": "",
    "Value_mc": "",
}

# Header bar refs per tab, keyed by synthetic placement names assigned below.
HEADER_STRREFS = {
    "game": {56: 325570, 59: 325571},  # Feedback / Gameplay
    "controls": {56: 325573, 59: 325572},  # Key Bindings / Mouse
    "audio": {56: 325568, 65: 325596, 62: 325598, 59: 325597},
    "video": {56: 325575, 59: 325574},  # Detail / Screen
    "online": {56: 377716, 59: 377715},  # Profile / Connection
}

PREVIEW_BG = (128, 128, 128)


def clean_loc(text: str | None, fallback: str = "") -> str:
    if not text:
        return fallback
    return text.replace("\x00", "").rstrip()


def talk_table(root: Path):
    directory = root / "packages" / "core" / "data" / "talktables"
    for path in sorted(directory.glob("*.tlk")):
        if "en-us" in path.name.lower() or "en_us" in path.name.lower():
            return read_talk_table(path)
    return None


def write_rgba(prefix: Path, rgba: bytes, width: int, height: int) -> None:
    prefix.with_suffix(".rgba").write_bytes(bytes(rgba))
    prefix.with_suffix(".size").write_text(f"{width} {height}\n")


def write_preview(path: Path, rgba: bytes, width: int, height: int) -> None:
    preview = bytearray(rgba)
    for index in range(0, len(preview), 4):
        alpha = preview[index + 3] / 255.0
        for channel in range(3):
            preview[index + channel] = int(
                preview[index + channel] * alpha + PREVIEW_BG[channel] * (1.0 - alpha)
            )
        preview[index + 3] = 255
    write_png(str(path), width, height, bytes(preview))


def load_movie(manager: ResourceManager, data: bytes, loader):
    movie = parse_movie(data)

    def load_movie_import(url: str):
        key = url.lower()
        name = key[:-4] + ".gfx" if key.endswith(".swf") else key
        return parse_movie(manager.read_resolution(manager.resolve(name)))

    link_imports(movie, load_movie_import)
    return movie


def collect_labels(movie, display, tab_index: int, label_refs: dict[str, int],
                   table) -> list[tuple[int, int, str, float, float, int, int, tuple[int, int, int, int]]]:
    """Collect text placements hidden from the baked chrome for runtime FreeType labels."""
    out: list[tuple[int, int, str, float, float, int, int, tuple[int, int, int, int]]] = []
    seen: set[str] = set()

    def walk(node: dict, parent: Matrix, names: tuple[str, ...], depth: int) -> None:
        if depth > 24:
            return
        for _, placement in sorted(node.items()):
            local = placement.matrix
            world = local.then(parent)
            child_names = names + (placement.name,) if placement.name else names
            text = movie.texts.get(placement.character)
            if text is not None:
                key = next((n for n in reversed(child_names) if n in label_refs), None)
                if key is not None and "Value_mc" not in child_names and \
                        "PickerButton_mc" not in child_names and key not in seen:
                    seen.add(key)
                    ref = label_refs[key]
                    if ref <= 0:
                        continue
                    fallback = clean_loc(table.lookup(ref), key) if table else key
                    pixels = Matrix(a=world.a, b=world.b, c=world.c, d=world.d,
                                    tx=world.tx / 20.0, ty=world.ty / 20.0)
                    font = movie.fonts.get(text.font_id)
                    if font is None:
                        continue
                    scale = text.font_height / float(font.units or 1024)
                    baseline = text.bounds[1] + font.ascent * scale
                    left = pixels.apply(text.bounds[0] / 20.0, baseline / 20.0)[0]
                    right = pixels.apply(text.bounds[2] / 20.0, baseline / 20.0)[0]
                    y = pixels.apply(text.bounds[0] / 20.0, baseline / 20.0)[1]
                    align = 1 if text.align == 1 else (2 if text.align == 2 else 0)
                    x = left if align == 0 else (right if align == 1 else (left + right) / 2.0)
                    font_px = max(6, int(round(abs(text.font_height * world.d / 20.0))))
                    colour = (206, 184, 116, 255)
                    if key.startswith("__header_"):
                        colour = (16, 12, 8, 255)
                    out.append((tab_index, ref, fallback, round(x, 2), round(y, 2), align,
                                font_px, colour))
                continue
            sprite = movie.sprites.get(placement.character)
            if sprite is not None and sprite.frames:
                walk(sprite.frames[0], world, child_names, depth + 1)

    walk(display, Matrix(), (), 0)
    return out


def render_tab(manager: ResourceManager, loader, gfx_bytes: bytes, tab: str,
               table, out_dir: Path) -> None:
    # Render the baked chrome at 2x the 1024x768 stage: the menu renderer scales
    # this panel to 2048x1536 at 4K, so vector labels stay pixel-sharp there.
    bake_scale = 2
    movie = load_movie(manager, gfx_bytes, loader)
    orient_panel_sprite(movie)
    frame_index = TABS[tab]
    display = dict(movie.frames[frame_index])

    # No login widget or live-scene scrim in the baked layer (the runtime
    # draws the full-screen dim so it also covers 16:9 pillars).
    display.pop(1, None)
    display.pop(3, None)

    # All static labels are drawn at runtime with FreeType at the current
    # resolution; the baked GFX layer keeps only chrome/art.  The geometry
    # comes from the movie placements (see collect_labels below).
    label_refs = {name: ref for name, ref in LABEL_STRREFS.items() if ref}
    for depth, ref in HEADER_STRREFS[tab].items():
        label_refs[f"__header_{depth}"] = ref
    for depth, ref in HEADER_STRREFS[tab].items():
        if depth in display:
            key = f"__header_{depth}"
            display[depth].name = key
    labels = {name: "" for name in label_refs}
    if 161 in display:
        labels["OptionsHeader_mc"] = ""
        labels["header_txt_mc"] = ""
    active_tab_name = {
        "game": "GameTab_mc",
        "controls": "ControlsTab_mc",
        "audio": "AudioTab_mc",
        "video": "VideoTab_mc",
        "online": "OnlineTab_mc",
    }[tab]
    label_rows = collect_labels(movie, display, TABS_INDEX[tab], label_refs, table)
    active_tab_ref = LABEL_STRREFS[active_tab_name]
    dimmed = (113, 101, 64, 255)
    adjusted_rows = []
    for row in label_rows:
        tab_index, ref, fallback, x, y, align, font_px, colour = row
        if ref in (LABEL_STRREFS[name] for name in (
                "GameTab_mc", "ControlsTab_mc", "AudioTab_mc", "VideoTab_mc",
                "OnlineTab_mc")) and ref != active_tab_ref:
            colour = dimmed
        adjusted_rows.append((tab_index, ref, fallback, x, y, align, font_px, colour))
    label_rows = adjusted_rows
    label_path = out_dir / "options_labels.txt"
    existing = label_path.read_text() if label_path.exists() else ""
    # Each tab rewrites its own block; keep other tabs' lines.
    kept = [line for line in existing.splitlines()
            if line and int(line.split("|", 1)[0]) != TABS_INDEX[tab]]
    for tab_index, ref, fallback, x, y, align, font_px, colour in label_rows:
        kept.append("|".join([str(tab_index), str(ref), fallback.replace("|", " "),
                              f"{x:.2f}", f"{y:.2f}", str(align), str(font_px),
                              f"{colour[0]},{colour[1]},{colour[2]},{colour[3]}"]))
    kept.sort(key=lambda line: int(line.split("|", 1)[0]))
    label_path.write_text("\n".join(kept) + ("\n" if kept else ""))

    # Checkbox tick overlays are drawn by the runtime for the current state.
    movie.sprites[89].frames = []

    canvas = bytearray(1024 * bake_scale * 768 * bake_scale * 4)
    _draw_display(
        movie,
        display,
        Matrix(a=bake_scale, d=bake_scale),
        canvas,
        1024 * bake_scale,
        768 * bake_scale,
        image_loader=loader,
        frame_overrides={265: 1},
        labels=labels,
        hidden={"Thumb_mc", "ListBackground_mc", "HitArea_mc"},
        focus=(active_tab_name, {265: 0}),
    )
    write_rgba(out_dir / f"options_{tab}", bytes(canvas), 1024 * bake_scale,
               768 * bake_scale)
    write_preview(out_dir / f"options_{tab}.png", bytes(canvas), 1024 * bake_scale,
                  768 * bake_scale)
    print(f"baked options_{tab}.rgba {1024 * bake_scale}x{768 * bake_scale} "
          f"(frame {frame_index})")


def render_component(manager: ResourceManager, loader, gfx_bytes: bytes, character: int,
                     width: int, height: int, frame: int | None, out_dir: Path,
                     name: str) -> None:
    movie = load_movie(manager, gfx_bytes, loader)
    orient_panel_sprite(movie)
    canvas = bytearray(width * height * 4)
    display = {1: Placement(character=character, has_character=True)}
    overrides = {character: frame} if frame is not None else {}
    _draw_display(movie, display, Matrix(), canvas, width, height,
                  image_loader=loader, frame_overrides=overrides)
    write_rgba(out_dir / name, bytes(canvas), width, height)
    write_preview(out_dir / f"{name}.png", bytes(canvas), width, height)
    print(f"baked {name}.rgba {width}x{height}")


def orient_panel_sprite(movie) -> None:
    """Keep the Options panel frame in its authored left-to-right orientation.

    The panel bitmap fill (shape 288 -> OptionsMenu_I11F) has a negative-x
    fill matrix, so the oracle's texture sampling mirrors it.  The original
    screen shows the raw texture orientation (tear at bottom right, curved
    ornament bottom left); mirroring the child shape placement around the
    sprite bounds cancels the texture mirror while leaving DefineScale9Grid
    289's authored border widths intact.
    """
    sprite = movie.sprites.get(289)
    if not sprite or not sprite.frames:
        return
    for placement in sprite.frames[0].values():
        if placement.character == 288:
            placement.matrix = Matrix(a=-1.0, b=0.0, c=0.0, d=1.0,
                                      tx=1740.0, ty=0.0)
            placement.has_matrix = True


def copy_fonts(manager: ResourceManager, out_dir: Path) -> None:
    """Copy the install's DAO UI faces next to the baked art (build output)."""
    for name in ("nogard.ttf", "nogard_text.ttf"):
        resolution = manager.resolve(name)
        if resolution.missing or resolution.winner is None:
            continue
        payload = manager.read_resolution(resolution)
        if payload:
            (out_dir / name).write_bytes(payload)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?",
                        default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    root = Path(args.root)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manager = ResourceManager(str(root), use_cache=True)
    loader = ImageLoader(manager)
    copy_fonts(manager, out_dir)
    gfx_bytes = manager.read_resolution(manager.resolve("optionsmenu.gfx"))
    table = talk_table(root)

    for tab in TABS:
        render_tab(manager, loader, gfx_bytes, tab, table, out_dir)

    # Checked-box glyph: Down_mc (sprite 89) frame 1 holds the tick image
    # (sprite 88, 21x20) at +12,+2 inside the checkbox control.
    render_component(manager, loader, gfx_bytes, 88, 21, 20, None, out_dir,
                     "options_checkmark")
    # Slider thumb from Slider_mc.Thumb_mc (sprite 163 -> shape image sprite 157).
    render_component(manager, loader, gfx_bytes, 163, 29, 29, None, out_dir,
                     "options_slider_thumb")
    # Dropdown list row background (shape 217 bitmap OptionsMenu_ID8, 355x19).
    render_component(manager, loader, gfx_bytes, 218, 355, 19, None, out_dir,
                     "options_picker_row")
    # Controls -> Key Bindings list row/header art.
    render_component(manager, loader, gfx_bytes, 79, 371, 33, None, out_dir,
                     "options_keybind_row")
    render_component(manager, loader, gfx_bytes, 63, 356, 23, None, out_dir,
                     "options_keybind_header")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
