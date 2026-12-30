#!/usr/bin/env python3
"""Bake animated title-screen assets for the native game shell.

The title screen (``startmenu2.gfx``) is a real Scaleform movie: an animated
cloud panorama, parallax layers, drifting fog, embers, a morph-shape blood drop,
a logo shine sweep, a hover roll-over animation and a staggered button cascade.
The native runtime has no GFx interpreter, so this tool renders the movie's own
timelines and layer textures with the Python oracle into a compact layer pack:

  title_anim/
    title.meta           layer/texture manifest (text, keys, stage coordinates)
    *.rgba               raw RGBA8 textures at native/source resolution
    curves/*.f32         per-frame float curves sampled from sprite timelines

Everything is read from the shipped movie; no value is guessed.

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_title.py <root> <out_dir>
"""

from __future__ import annotations

import argparse
import math
import struct
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gfx import (  # noqa: E402
    Matrix,
    _draw_display,
    _fill_gradient_polygons,
    _fill_polygons,
    link_imports,
    parse_movie,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402
from dao_port.talk_table import read_talk_table  # noqa: E402


def _talk_table(root: Path):
    directory = root / "packages" / "core" / "data" / "talktables"
    if not directory.is_dir():
        return None
    for path in sorted(directory.glob("*.tlk")):
        if "en-us" in path.name.lower():
            return read_talk_table(path)
    return None


class Baker:
    def __init__(self, root: Path, out_dir: Path) -> None:
        self.root = root
        self.out = out_dir
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out / "curves").mkdir(exist_ok=True)
        self.manager = ResourceManager(str(root), use_cache=True)
        self.movie = parse_movie(self.manager.read_resolution(self.manager.resolve("startmenu2.gfx")))
        self.loader = ImageLoader(self.manager)
        cache: dict[str, object] = {}

        def load_movie(url: str):
            key = url.lower()
            if key not in cache:
                name = key[:-4] + ".gfx" if key.endswith(".swf") else key
                cache[key] = parse_movie(self.manager.read_resolution(self.manager.resolve(name)))
            return cache[key]

        link_imports(self.movie, load_movie)
        table = _talk_table(root)
        self.labels = {
            "NewGameButton": (169420, "New Game"),
            "LoadGameButton": (169422, "Load Game"),
            "OptionsButton": (169423, "Options"),
            "DownloadableContentButton": (325636, "Downloadable Content"),
            "CreditsButton": (169424, "Credits"),
            "QuitButton": (169426, "Quit"),
            "ResumeButton": (269932, "Resume"),
            "ModuleButton": (269933, "Other Campaigns"),
            "ScreenshotsButton": (378170, "Player Profile"),
            "CopyrightText_mc": (413236, "© 2009 Electronic Arts Inc. All Rights Reserved."),
        }
        self.label_text: dict[str, str] = {}
        for clip, (strref, fallback) in self.labels.items():
            text = table.lookup(strref) if table is not None else None
            self.label_text[clip] = (text or fallback).rstrip("\x00")
        self.meta: list[str] = ["stage 1024 768"]
        self.textures: dict[str, tuple[int, int]] = {}

    # ------------------------------------------------------------------ output
    def write_texture(self, key: str, width: int, height: int, data: bytes | bytearray) -> None:
        expected = width * height * 4
        if len(data) != expected:
            raise ValueError(f"{key}: {len(data)} bytes != {width}x{height}x4")
        filename = f"{key}.rgba"
        (self.out / filename).write_bytes(bytes(data))
        self.textures[key] = (width, height)
        self.meta.append(f"tex {key} {width} {height} {filename}")

    def write_curve(self, name: str, values: list[list[float]], channels: int) -> None:
        frames = len(values)
        flat: list[float] = []
        for row in values:
            if len(row) != channels:
                raise ValueError(f"{name}: expected {channels} channels, got {len(row)}")
            flat.extend(row)
        filename = f"{name}.f32"
        (self.out / "curves" / filename).write_bytes(struct.pack(f"<{len(flat)}f", *flat))
        self.meta.append(f"curve {name} {frames} {channels} {filename}")

    def save_patch(self, key: str, canvas: bytearray, width: int, height: int, scale: float):
        """Crop a stage-space rendered patch to its alpha bbox; return auth rect."""
        min_x = min_y = 1 << 30
        max_x = max_y = -1
        for y in range(height):
            row = y * width * 4
            for x in range(width):
                if canvas[row + x * 4 + 3] != 0:
                    if x < min_x:
                        min_x = x
                    if x > max_x:
                        max_x = x
                    if y < min_y:
                        min_y = y
                    if y > max_y:
                        max_y = y
        if max_x < 0:
            raise ValueError(f"{key}: empty patch")
        crop_w = max_x - min_x + 1
        crop_h = max_y - min_y + 1
        crop = bytearray(crop_w * crop_h * 4)
        for y in range(crop_h):
            source = ((min_y + y) * width + min_x) * 4
            target = y * crop_w * 4
            crop[target:target + crop_w * 4] = canvas[source:source + crop_w * 4]
        self.write_texture(key, crop_w, crop_h, crop)
        return min_x / scale, min_y / scale, crop_w / scale, crop_h / scale

    # -------------------------------------------------------------- source maps
    def bake_source_textures(self) -> None:
        source_keys = {
            "cloud1a": "dxt1_cloud1a.jpg.dds",
            "cloud1b": "dxt1_cloud1b.jpg.dds",
            "cloud1c": "dxt1_cloud1c.jpg.dds",
            "glow_id1": "startmenu2_ID1.dds",
            "id4": "startmenu2_ID4.dds",
            "id7": "startmenu2_ID7.dds",
            "ida": "startmenu2_IDA.dds",
            "idd": "startmenu2_IDD.dds",
            "ide": "startmenu2_IDE.dds",
            "idf": "startmenu2_IDF.dds",
            "ie5": "startmenu2_IE5.dds",
            "if3": "startmenu2_IF3.dds",
            "if4": "startmenu2_IF4.dds",
            "if6": "startmenu2_IF6.dds",
            "ifa": "startmenu2_IFA.dds",
            "spark_i17": "abilities_I17.dds",
            "spark_i14": "abilities_I14.dds",
            "hover_art": "startmenu2_I84.dds",
            "press_art": "startmenu2_I8D.dds",
        }
        for key, image_name in source_keys.items():
            loaded = self.loader(image_name)
            if loaded is None:
                raise RuntimeError(f"image {image_name} not found in atlases")
            rgba, width, height = loaded
            self.write_texture(key, width, height, rgba)
        # Cloud2 is a white-matte shadow map drawn with Multiply alpha 0.699;
        # fold the placement alpha into the multiply factor so the runtime can
        # draw it through the multiply pipeline at global alpha 1.
        loaded = self.loader("dxt1_cloud2.png.dds")
        if loaded is None:
            raise RuntimeError("cloud2 texture missing")
        rgba, width, height = loaded
        factor = bytearray(width * height * 4)
        opacity = 0.69921875
        for index in range(0, len(rgba), 4):
            for channel in range(3):
                value = rgba[index + channel]
                folded = int(round(255.0 - 255.0 * opacity * (1.0 - value / 255.0)))
                factor[index + channel] = max(0, min(255, folded))
            factor[index + 3] = 255
        self.write_texture("cloud2f", width, height, factor)
        self.write_texture("black", 1, 1, bytes([0, 0, 0, 255]))

    def bake_gradients(self) -> None:
        # EdgeShadow: full-stage black alpha gradient (shape 197).
        edge_shape = self.movie.shapes[197]
        edge_style = edge_shape.polygons[0][0]
        edge_polygon = [(x / 20.0, y / 20.0) for x, y in edge_shape.polygons[0][2]]
        edge = bytearray(1024 * 768 * 4)
        _fill_gradient_polygons(edge, 1024, 768, [edge_polygon], edge_style, Matrix(), 1.0, "")
        self.write_texture("grad_edge", 1024, 768, edge)

        # Overlay: Multiply gradient folded out of placement alpha 0.699.
        overlay_shape = self.movie.shapes[200]
        overlay_style = overlay_shape.polygons[0][0]
        overlay_polygon = [(x / 20.0, y / 20.0) for x, y in overlay_shape.polygons[0][2]]
        overlay = bytearray([255, 255, 255, 255]) * (1920 * 1200)
        _fill_gradient_polygons(overlay, 1920, 1200, [overlay_polygon], overlay_style,
                                Matrix(), 0.69921875, "multiply")
        self.write_texture("grad_overlayf", 1920, 1200, overlay)

        # Radial vignette (shape 226) as a multiply factor with animated alpha.
        vignette_shape = self.movie.shapes[226]
        vignette_style = vignette_shape.polygons[0][0]
        vignette_polygon = [(x / 20.0, y / 20.0) for x, y in vignette_shape.polygons[0][2]]
        vignette = bytearray([255, 255, 255, 255]) * (1920 * 1200)
        _fill_gradient_polygons(vignette, 1920, 1200, [vignette_polygon], vignette_style,
                                Matrix(), 1.0, "multiply")
        self.write_texture("grad_vignettef", 1920, 1200, vignette)

    # ------------------------------------------------------------------ UI bake
    def render_ui(self, hidden: set[str], labels: dict, alpha_overrides: dict,
                  dimmed: set[str] | None = None, frame_overrides: dict | None = None,
                  scale: float = 2.0) -> tuple[bytearray, int, int]:
        width = int(round(1024 * scale))
        height = int(round(768 * scale))
        canvas = bytearray(width * height * 4)
        display = self.movie.frames[100]
        _draw_display(
            self.movie, display, Matrix(a=scale, d=scale), canvas, width, height,
            depth=0, image_loader=self.loader, frame_overrides=dict(frame_overrides or {}),
            labels=labels, hidden=set(hidden), opacity=1.0,
            alpha_overrides=dict(alpha_overrides), only_under={},
            dimmed=set(dimmed or ()), focus=None, stage=None, layout=None,
        )
        return canvas, width, height

    def logo_mask_texture(self, logo_rect) -> None:
        # World matrix of shape 181 inside LogoContainer at root frame 100.
        display = self.movie.frames[100]
        def find(display_dict, name):
            for d, p in display_dict.items():
                if p.name == name:
                    return p
            raise KeyError(name)
        logo_placement = find(display, "LogoContainer_mc")
        p186 = self.movie.sprites[logo_placement.character].frames[0]
        logo_mc = p186[1]
        p185 = self.movie.sprites[logo_mc.character].frames[0]
        p182_placement = None
        for d, p in p185.items():
            if p.character == 182:
                p182_placement = p
        if p182_placement is None:
            raise KeyError("sweep sprite 182")
        p182 = self.movie.sprites[182].frames[0]
        mask_placement = p182[1]
        word = mask_placement.matrix.then(p182_placement.matrix).then(logo_mc.matrix).then(
            logo_placement.matrix
        )
        pixels = Matrix(a=word.a, b=word.b, c=word.c, d=word.d,
                        tx=word.tx / 20.0, ty=word.ty / 20.0)
        shape = self.movie.shapes[181]
        auth_x, auth_y, auth_w, auth_h = logo_rect
        scale = 2.0
        width = int(round(auth_w * scale))
        height = int(round(auth_h * scale))
        canvas = bytearray(width * height * 4)
        polygons = []
        for style, color, polygon in shape.polygons:
            points = []
            for x, y in polygon:
                sx, sy = pixels.apply(x / 20.0, y / 20.0)
                points.append(((sx - auth_x) * scale, (sy - auth_y) * scale))
            polygons.append(points)
        _fill_polygons(canvas, width, height, polygons, (255, 255, 255, 255), 1.0)
        self.write_texture("ui_logo_mask", width, height, canvas)

    def bake_ui(self) -> None:
        all_root_names = {
            "BackgroundImageContainer_mc", "CopyrightText_mc", "Overlay_mc",
            "EdgeShadowContainer_mc", "Loading_mc", "LogoContainer_mc",
            "BlackContainer_mc", "LoginWidgetContainer_mc", "StartButtons_mc",
        }
        common_alpha = {
            "BlackContainer_mc": 0.0, "StartButtons_mc": 1.0, "LogoContainer_mc": 1.0,
            "EdgeShadowContainer_mc": 1.0,
            "ResumeButton": 1.0, "NewGameButton": 1.0, "LoadGameButton": 1.0,
            "ModuleButton": 1.0, "DownloadableContentButton": 1.0,
            "ScreenshotsButton": 1.0, "OptionsButton": 1.0, "CreditsButton": 1.0,
            "QuitButton": 1.0,
        }
        # --- Logo (no sweep; sweep is composed at runtime with the mask) -----
        canvas, w, h = self.render_ui(
            hidden=(all_root_names - {"LogoContainer_mc"}) | {"HitArea_mc"},
            labels={}, alpha_overrides=common_alpha,
            frame_overrides={182: 700},
        )
        rect = self.save_patch("ui_logo", canvas, w, h, 2.0)
        self.meta.append("ui logo ui_logo %.3f %.3f %.3f %.3f top-right" % rect)
        self.logo_mask_texture(rect)

        # --- Copyright --------------------------------------------------------
        canvas, w, h = self.render_ui(
            hidden=(all_root_names - {"CopyrightText_mc"}) | {"HitArea_mc"},
            labels={"CopyrightText_mc": self.label_text["CopyrightText_mc"]},
            alpha_overrides=common_alpha,
        )
        rect = self.save_patch("ui_copyright", canvas, w, h, 2.0)
        self.meta.append("ui copyright ui_copyright %.3f %.3f %.3f %.4f center-bottom"
                         % rect)

        # --- Individual menu rows (normal + disabled Load Game) -------------
        display = self.movie.frames[100]
        root_start = None
        for d, p in display.items():
            if p.name == "StartButtons_mc":
                root_start = p
        p256 = self.movie.sprites[root_start.character].frames[0]
        start_buttons = p256[1]
        sprite147 = self.movie.sprites[start_buttons.character]
        row_order: list[tuple[str, float, float]] = []
        for d, p in sorted(sprite147.frames[0].items()):
            if p.name:
                row_order.append((p.name, p.matrix.tx / 20.0, p.matrix.ty / 20.0))
        # Block origin in stage pixels.
        block_world = start_buttons.matrix.then(root_start.matrix)
        block_px = Matrix(a=block_world.a, b=block_world.b, c=block_world.c,
                          d=block_world.d, tx=block_world.tx / 20.0,
                          ty=block_world.ty / 20.0)
        self.meta.append("rowblock %.3f %.3f" % (block_px.tx, block_px.ty))
        for clip, tx, ty in row_order:
            self.meta.append(f"rowo {clip} {tx:.3f} {ty:.3f}")
        hidden_root = all_root_names - {"StartButtons_mc"}
        other_clips = {clip for clip, _, _ in row_order}
        for clip, tx, ty in row_order:
            labels = {clip: self.label_text[clip]}
            canvas, w, h = self.render_ui(
                hidden=hidden_root | (other_clips - {clip}) | {"HitArea_mc", "Down_mc"},
                labels=labels,
                alpha_overrides=dict(common_alpha, **{clip: 1.0}),
            )
            rect = self.save_patch(f"row_{clip}", canvas, w, h, 2.0)
            self.meta.append("ui row_%s row_%s %.3f %.3f %.3f %.3f bottom-right"
                             % (clip, clip, *rect))
            if clip == "LoadGameButton":
                canvas, w, h = self.render_ui(
                    hidden=hidden_root | (other_clips - {clip}) | {"HitArea_mc", "Down_mc"},
                    labels=labels,
                    alpha_overrides=dict(common_alpha, **{clip: 1.0}),
                    dimmed={clip},
                )
                rect_d = self.save_patch("row_LoadGameButton_dim", canvas, w, h, 2.0)
                self.meta.append("uidim row_LoadGameButton_dim %.3f %.3f %.3f %.3f"
                                 % rect_d)
        # Row hit rects for .rows sidecar (authored 1024x768 stage coordinates).
        rows_lines = ["stage|1024|768"]
        width = max(24.0, 990.0 - block_px.tx)
        for clip, tx, ty in row_order:
            text = self.label_text[clip]
            rows_lines.append(
                f"{clip}|{text}|{block_px.tx + tx:.1f}|{block_px.ty + ty:.1f}|"
                f"{width:.1f}|26.0"
            )
        (self.out / "title.rows").write_text("\n".join(rows_lines) + "\n")

    # ------------------------------------------------------------------ curves
    def bake_curves(self) -> None:
        movie = self.movie
        frame_count = len(movie.frames)

        def find_named(display, name):
            for d, p in display.items():
                if p.name == name:
                    return p
            return None

        black = []
        edge = []
        logo_x = []
        logo_a = []
        for index in range(frame_count):
            display = movie.frames[index]
            p_black = find_named(display, "BlackContainer_mc")
            p_edge = find_named(display, "EdgeShadowContainer_mc")
            p_logo = find_named(display, "LogoContainer_mc")
            black.append([p_black.mult_alpha if p_black else 1.0])
            edge.append([p_edge.mult_alpha if p_edge else 1.0])
            logo_x.append([p_logo.matrix.tx / 20.0 if p_logo else 0.0])
            logo_a.append([p_logo.mult_alpha if p_logo else 0.0])
        self.write_curve("root_black_a", black, 1)
        self.write_curve("root_edge_a", edge, 1)
        self.write_curve("root_logo_x", logo_x, 1)
        self.write_curve("root_logo_a", logo_a, 1)

        # Button cascade: nine row alphas (buttons list sorted top->bottom).
        sprite147 = movie.sprites[147]
        row_names = [
            "ResumeButton", "NewGameButton", "LoadGameButton", "ModuleButton",
            "DownloadableContentButton", "ScreenshotsButton", "OptionsButton",
            "CreditsButton", "QuitButton",
        ]
        cascade_rows = []
        for index in range(len(sprite147.frames)):
            frame = sprite147.frames[index]
            by_name = {p.name: p for p in frame.values() if p.name}
            cascade_rows.append([by_name[n].mult_alpha if n in by_name else 0.0
                                 for n in row_names])
        self.write_curve("cascade", cascade_rows, 9)

        # Background sprite 228: parallax x/y + vignette alpha.
        sprite228 = movie.sprites[228]
        bg_rows = []
        for frame in sprite228.frames:
            by_depth = frame
            d3 = by_depth.get(3)
            d7 = by_depth.get(7)
            d13 = by_depth.get(13)
            bg_rows.append([
                d3.matrix.tx / 20.0 if d3 else 0.0,
                d3.matrix.ty / 20.0 if d3 else 0.0,
                d7.matrix.tx / 20.0 if d7 else 0.0,
                d7.matrix.ty / 20.0 if d7 else 0.0,
                d13.mult_alpha if d13 else 1.0,
            ])
        self.write_curve("bg_loop", bg_rows, 5)

        # Fog sprite 232: child sprite 231 x offset and alpha.
        sprite232 = movie.sprites[232]
        fog_rows = []
        for frame in sprite232.frames:
            child = frame.get(1)
            fog_rows.append([child.matrix.tx / 20.0 if child else 0.0,
                             child.mult_alpha if child else 0.0])
        self.write_curve("fog", fog_rows, 2)

        # Embers sprite 249: child 248 alpha.
        sprite249 = movie.sprites[249]
        ember_rows = []
        for frame in sprite249.frames:
            child = frame.get(3)
            ember_rows.append([child.mult_alpha if child else 0.0])
        self.write_curve("embers", ember_rows, 1)

        # Logo sweep sprite 182: child shape 138 matrix + alpha (frames 0..150).
        sprite182 = movie.sprites[182]
        sweep_rows = []
        for index in range(151):
            frame = sprite182.frames[index]
            child = frame.get(2)
            if child is None:
                sweep_rows.append([0.0] * 7)
                continue
            m = child.matrix
            sweep_rows.append([m.a, m.b, m.c, m.d, m.tx / 20.0, m.ty / 20.0,
                               child.mult_alpha])
        self.write_curve("sweep", sweep_rows, 7)

        # Hover sparkles sprite 139: frames 99..178, two children matrices+alpha.
        sprite139 = movie.sprites[139]
        spark_rows = []
        for index in range(99, 179):
            frame = sprite139.frames[index]
            row: list[float] = []
            for depth in (1, 2):
                child = frame.get(depth)
                if child is None:
                    row.extend([0.0] * 7)
                    continue
                m = child.matrix
                row.extend([m.a, m.b, m.c, m.d, m.tx / 20.0, m.ty / 20.0,
                            child.mult_alpha])
            spark_rows.append(row)
        self.write_curve("rowspark", spark_rows, 14)

    # ------------------------------------------------------------------ blood
    def bake_blood(self) -> None:
        movie = self.movie
        sprite242 = movie.sprites[242]
        root_scale = 0.4444427490234375
        root_tx = 751.0
        root_ty = 734.0
        # Union bounds in art pixels across frames 0..392.
        min_x = min_y = 1e9
        max_x = max_y = -1e9
        for index in range(min(393, len(sprite242.frames))):
            for d, placement in sprite242.frames[index].items():
                char = placement.character
                bounds = None
                if char in movie.morphs:
                    m = movie.morphs[char]
                    a = m.bounds_start
                    b = m.bounds_end
                    bounds = (min(a[0], b[0]), min(a[1], b[1]),
                              max(a[2], b[2]), max(a[3], b[3]))
                elif char in movie.shapes:
                    bounds = movie.shapes[char].bounds
                elif char in movie.sprites:
                    inner = movie.sprites[char].frames[0]
                    for child in inner.values():
                        if child.character in movie.shapes:
                            b = movie.shapes[child.character].bounds
                            bounds = (b[0], b[1], b[2], b[3])
                            break
                if bounds is None:
                    continue
                x0, y0, x1, y1 = bounds
                corners = ((x0, y0), (x1, y0), (x0, y1), (x1, y1))
                for lx, ly in corners:
                    ax = root_tx + root_scale * (placement.matrix.tx / 20.0 +
                                                 placement.matrix.a * lx / 20.0 +
                                                 placement.matrix.c * ly / 20.0)
                    ay = root_ty + root_scale * (placement.matrix.ty / 20.0 +
                                                 placement.matrix.b * lx / 20.0 +
                                                 placement.matrix.d * ly / 20.0)
                    min_x = min(min_x, ax, root_tx + root_scale * lx / 20.0)
                    max_x = max(max_x, ax, root_tx + root_scale * lx / 20.0)
                    min_y = min(min_y, ay, root_ty + root_scale * ly / 20.0)
                    max_y = max(max_y, ay, root_ty + root_scale * ly / 20.0)
        min_x = max(0, int(math.floor(min_x)) - 1)
        min_y = max(0, int(math.floor(min_y)) - 1)
        max_x = int(math.ceil(max_x)) + 1
        max_y = int(math.ceil(max_y)) + 1
        tile_w = max(1, max_x - min_x)
        tile_h = max(1, max_y - min_y)
        columns = 20
        frames_total = 393
        rows = (frames_total + columns - 1) // columns
        atlas = bytearray(columns * tile_w * rows * tile_h * 4)
        atlas_w = columns * tile_w
        for index in range(frames_total):
            tile = bytearray(tile_w * tile_h * 4)
            # Parent matrix maps sprite242 local coords into the tile canvas.
            parent = Matrix(a=root_scale, b=0.0, c=0.0, d=root_scale,
                            tx=(root_tx - min_x) * 20.0,
                            ty=(root_ty - min_y) * 20.0)
            _draw_display(
                movie, sprite242.frames[index], parent, tile, tile_w, tile_h,
                depth=0, image_loader=self.loader, frame_overrides={},
                labels=None, hidden=set(), opacity=0.69921875,
                alpha_overrides={}, only_under={}, dimmed=set(), focus=None,
                stage=None, layout=None,
            )
            col = index % columns
            row = index // columns
            for y in range(tile_h):
                src = y * tile_w * 4
                dst = ((row * tile_h + y) * atlas_w + col * tile_w) * 4
                atlas[dst:dst + tile_w * 4] = tile[src:src + tile_w * 4]
        self.write_texture("blood_atlas", atlas_w, rows * tile_h, atlas)
        self.meta.append(
            f"blood blood_atlas {min_x} {min_y} {tile_w} {tile_h} {columns} {rows} "
            f"{frames_total} {len(sprite242.frames)}"
        )

    # ------------------------------------------------------------------ boot movies
    def bake_boot_audio(self) -> None:
        """Decode the EA/BioWare startup movie audio tracks to raw 48k stereo S16.

        The movies themselves are decoded by BikMovie at runtime; FFmpeg's DCT
        audio decoder (LGPL, already linked for the viewer) is used here offline
        to produce PCM the SDL mixer can play alongside the video.
        """
        for key, name in (("intro_ea", "dragon_age_ea_logo.bik"),
                          ("intro_main", "dragon_age_main.bik")):
            source = self.root / "packages" / "core" / "data" / "movies" / name
            if not source.is_file():
                continue
            target = self.out / f"{key}.pcm"
            try:
                subprocess.run(
                    ["ffmpeg", "-v", "error", "-y", "-i", str(source), "-vn",
                     "-ac", "2", "-ar", "48000", "-f", "s16le", str(target)],
                    check=True,
                )
                self.meta.append(f"pcm {key} {target.name} {target.stat().st_size}")
            except (OSError, subprocess.CalledProcessError) as error:
                print(f"bake_title: boot audio {key} failed: {error}", file=sys.stderr)

    # ------------------------------------------------------------------ write
    def write_meta(self) -> None:
        (self.out / "title.meta").write_text("\n".join(self.meta) + "\n")

    def bake(self) -> None:
        self.bake_source_textures()
        self.bake_gradients()
        self.bake_curves()
        self.bake_ui()
        self.bake_blood()
        self.bake_boot_audio()
        self.write_meta()
        print(f"baked title_anim: {len(self.textures)} textures -> {self.out}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out_dir", type=Path)
    args = parser.parse_args(argv)
    Baker(args.root, args.out_dir).bake()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
