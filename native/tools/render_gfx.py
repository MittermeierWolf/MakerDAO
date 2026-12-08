#!/usr/bin/env python3
"""Render the first frame of a Scaleform ``.gfx`` UI movie to PNG.

Draws solid-fill shape polygons plus ``GfxExternalImage`` characters sampled from
the ``atl_*_dat.xml`` texture atlases. Text, gradients, strokes and bitmap shape
fills are not drawn yet.

Usage:

    PYTHONPATH=src .venv/bin/python native/tools/render_gfx.py "<root>" mainmenu.gfx out.png
"""

from __future__ import annotations

import argparse
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

from dao_port.dds import decode_rgba8, read_dds_bytes
from dao_port.gfx import GfxError, link_imports, parse_movie, render_frame, write_png
from dao_port.resource_manager import ResourceManager


CACHE_DIR = Path(__file__).resolve().parents[1] / "build" / "scratch" / "dds_cache"


class ImageLoader:
    """Resolve ``GfxExternalImage`` names through the atlas XML into RGBA crops."""

    def __init__(self, manager: ResourceManager) -> None:
        self.manager = manager
        self.regions: dict[str, tuple[str, float, float, float, float]] = {}
        self.pages: dict[str, tuple[bytes, int, int]] = {}
        self.cache_dir = CACHE_DIR
        self.cache: dict[str, tuple[bytes, int, int] | None] = {}
        self._parse_atlases()

    def _parse_atlases(self) -> None:
        for name in self.manager.list_extension(".xml"):
            if not name.startswith("atl_"):
                continue
            try:
                text = self.manager.read_resolution(self.manager.resolve(name)).decode(
                    "utf-8", "replace"
                )
                root = ET.fromstring(text)
            except Exception:  # noqa: BLE001 - skip unreadable atlas
                continue
            for atlas in root:
                page = atlas.get("Name")
                if not page:
                    continue
                for source in atlas:
                    source_name = source.get("Name")
                    offset = source.get("OffsetAndScale")
                    if not source_name or not offset:
                        continue
                    try:
                        ox, oy, sx, sy = (float(part) for part in offset.split())
                    except ValueError:
                        continue
                    self.regions.setdefault(source_name.lower(), (page, ox, oy, sx, sy))

    def _page(self, page: str) -> tuple[bytes, int, int] | None:
        cached = self.pages.get(page)
        if cached is not None:
            return cached
        resolution = self.manager.resolve(page)
        if not resolution.winner:
            return None
        payload = self.manager.read_resolution(resolution)
        dds = read_dds_bytes(payload, digest=False)
        width, height = dds.header.width, dds.header.height
        disk = self.cache_dir / f"{page.lower()}-{width}x{height}-{len(payload)}.raw"
        if disk.is_file():
            rgba = disk.read_bytes()
            if len(rgba) == width * height * 4:
                result = (rgba, width, height)
                self.pages[page] = result
                return result
        rgba = decode_rgba8(dds)
        self.cache_dir.mkdir(parents=True, exist_ok=True)
        disk.write_bytes(rgba)
        result = (rgba, width, height)
        self.pages[page] = result
        return result

    def __call__(self, name: str) -> tuple[bytes, int, int] | None:
        key = name.lower()
        if key in self.cache:
            return self.cache[key]
        result = self._crop(key)
        self.cache[key] = result
        return result

    def _crop(self, key: str) -> tuple[bytes, int, int] | None:
        region = self.regions.get(key)
        if region is None:
            return None
        page, ox, oy, sx, sy = region
        loaded = self._page(page)
        if loaded is None:
            return None
        rgba, pw, ph = loaded
        x0 = max(0, int(ox * pw))
        y0 = max(0, int(oy * ph))
        cw = min(pw - x0, int(sx * pw))
        ch = min(ph - y0, int(sy * ph))
        if cw <= 0 or ch <= 0:
            return None
        out = bytearray(cw * ch * 4)
        for row in range(ch):
            source = ((y0 + row) * pw + x0) * 4
            out[row * cw * 4:(row + 1) * cw * 4] = rgba[source:source + cw * 4]
        return bytes(out), cw, ch


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("gfx", help="movie name, e.g. mainmenu.gfx")
    parser.add_argument("out", type=Path)
    parser.add_argument("--width", type=int, default=0)
    parser.add_argument("--height", type=int, default=0)
    parser.add_argument("--contact", type=Path, default=None,
                        help="write a contact sheet of the movie's external images")
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    resolution = manager.resolve(args.gfx)
    if not resolution.winner:
        raise SystemExit(f"not found: {args.gfx}")
    data = manager.read_resolution(resolution)
    movie = parse_movie(data)
    loader = ImageLoader(manager)
    library_cache: dict[str, object] = {}

    def load_movie(url: str):
        key = url.lower()
        if key in library_cache:
            return library_cache[key]
        name = key[:-4] + ".gfx" if key.endswith(".swf") else key
        library_resolution = manager.resolve(name)
        if not library_resolution.winner:
            raise FileNotFoundError(name)
        parsed = parse_movie(manager.read_resolution(library_resolution))
        library_cache[key] = parsed
        return parsed

    link_imports(movie, load_movie)
    if args.contact is not None:
        images = sorted(movie.images.values(), key=lambda item: item.name)
        loaded = [(item, loader(item.name)) for item in images]
        loaded = [(item, crop) for item, crop in loaded if crop is not None]
        if not loaded:
            raise SystemExit("no atlas-resolved images in this movie")
        cell_w = max(crop[1] for _, crop in loaded) + 16
        cell_h = max(crop[2] for _, crop in loaded) + 16
        columns = 3
        rows = (len(loaded) + columns - 1) // columns
        width = cell_w * columns
        height = cell_h * rows
        canvas = bytearray([24, 24, 28, 255]) * (width * height)
        for index, (_, crop) in enumerate(loaded):
            rgba, iw, ih = crop
            col = index % columns
            row = index // columns
            x0 = col * cell_w + 8
            y0 = row * cell_h + 8
            for y in range(ih):
                source = y * iw * 4
                target = ((y0 + y) * width + x0) * 4
                canvas[target:target + iw * 4] = rgba[source:source + iw * 4]
        args.contact.parent.mkdir(parents=True, exist_ok=True)
        write_png(str(args.contact), width, height, bytes(canvas))
        print(f"contact sheet: {len(loaded)} images, {width}x{height} -> {args.contact}")
        return 0
    try:
        width = args.width or movie.stage_width
        height = args.height or movie.stage_height
        canvas = render_frame(data, width, height, loader)
    except GfxError as error:
        print(f"gfx error: {error}", file=sys.stderr)
        return 2

    args.out.parent.mkdir(parents=True, exist_ok=True)
    write_png(str(args.out), width, height, bytes(canvas))
    polygons = sum(len(s.polygons) for s in movie.shapes.values())
    print(f"{args.gfx}: {width}x{height} shapes={len(movie.shapes)} "
          f"sprites={len(movie.sprites)} images={len(movie.images)} "
          f"fonts={len(movie.fonts)} texts={len(movie.texts)} imports={len(movie.imports)} "
          f"polygons={polygons} root={len(movie.root)}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
