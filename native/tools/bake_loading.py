#!/usr/bin/env python3
"""Bake the native game's loading screen from the shipped Scaleform assets.

``load_town.gfx`` is the game's town loading screen. Its layers mix a parchment-map
background (``load_town_I51.dds``), white-matte blood decals that are multiplied onto
the parchment, and the interlaced knot emblem (``load_town_I5A``/``I57``). The movie's
own ActionScript shows/hides the layers, so the layer states needed for a still frame do
not survive a plain timeline render; this tool composes that same state once and writes
the pixels the runtime cannot decode without a GFX interpreter:

  ``<prefix>.png``     human-readable frame
  ``<prefix>.rgba``    raw RGBA8 full plate, stage-sized
  ``<prefix>.base``    plate without the emblem (runtime rotates the emblem over it)
  ``<prefix>.emblem``  straight-alpha 319x319 emblem layer
  ``<prefix>.stage``   ``<width> <height>``
  ``<prefix>.hints``   gameplay load hints from ``vlowlevelloadhints.gda`` + talk table

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_loading.py <root> <prefix>
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gff4 import read_gff4_bytes  # noqa: E402
from dao_port.gfx import write_png  # noqa: E402
from dao_port.resource_manager import ResourceManager  # noqa: E402
from dao_port.talk_table import read_talk_table  # noqa: E402

STAGE_WIDTH = 1280
STAGE_HEIGHT = 768
EMBLEM_WIDTH = 319
EMBLEM_HEIGHT = 319
EMBLEM_X = 479
EMBLEM_Y = 358

#: Input tokens in load hints are rendered as key names by the original UI.
TOKEN_LABELS = {
    "LeftClickDefaultCapped": "Left Click",
    "LeftClickingDefault": "Left Click",
    "RightClickDefaultCapped": "Right Click",
    "RightButtonDefault": "Right",
    "InventoryKey": "I",
    "PauseKey": "Space",
    "ZoomInMouse": "Mouse Wheel Up",
    "ZoomOutMouse": "Mouse Wheel Down",
}


def _scale(image: tuple[bytes, int, int], width: int, height: int) -> tuple[bytes, int, int]:
    data, source_width, source_height = image
    if (width, height) == (source_width, source_height):
        return image
    out = bytearray(width * height * 4)
    for y in range(height):
        sy = min(source_height - 1, int(y * source_height / height))
        for x in range(width):
            sx = min(source_width - 1, int(x * source_width / width))
            source = (sy * source_width + sx) * 4
            target = (y * width + x) * 4
            out[target:target + 4] = data[source:source + 4]
    return bytes(out), width, height


def _image(loader: ImageLoader, name: str) -> tuple[bytes, int, int]:
    loaded = loader(name)
    if loaded is None:
        raise ValueError(f"loading-screen asset {name} is missing")
    return loaded


def _blend(canvas: bytearray, image: tuple[bytes, int, int], left: int, top: int,
           opacity: float = 1.0, multiply: bool = True) -> None:
    data, width, height = image
    for y in range(height):
        dy = top + y
        if dy < 0 or dy >= STAGE_HEIGHT:
            continue
        for x in range(width):
            dx = left + x
            if dx < 0 or dx >= STAGE_WIDTH:
                continue
            source = (y * width + x) * 4
            alpha = data[source + 3] / 255.0 * opacity
            if alpha <= 0.0:
                continue
            target = (dy * STAGE_WIDTH + dx) * 4
            if multiply:
                sr = data[source] * canvas[target] // 255
                sg = data[source + 1] * canvas[target + 1] // 255
                sb = data[source + 2] * canvas[target + 2] // 255
            else:
                sr, sg, sb = data[source], data[source + 1], data[source + 2]
            canvas[target] = int(canvas[target] * (1.0 - alpha) + sr * alpha)
            canvas[target + 1] = int(canvas[target + 1] * (1.0 - alpha) + sg * alpha)
            canvas[target + 2] = int(canvas[target + 2] * (1.0 - alpha) + sb * alpha)


def _emblem_layer(loader: ImageLoader) -> bytes:
    """Straight-alpha RGBA layer for the knot emblem, so the runtime can rotate it."""
    canvas = bytearray(EMBLEM_WIDTH * EMBLEM_HEIGHT * 4)
    for name, opacity in (("load_town_I5A.dds", 1.0), ("load_town_I57.dds", 0.4)):
        data, width, height = _image(loader, name)
        if (width, height) != (EMBLEM_WIDTH, EMBLEM_HEIGHT):
            raise ValueError(f"{name} is {width}x{height}, expected 319x319")
        for index in range(0, len(canvas), 4):
            src_a = data[index + 3] / 255.0 * opacity
            if src_a <= 0.0:
                continue
            dst_a = canvas[index + 3] / 255.0
            out_a = src_a + dst_a * (1.0 - src_a)
            if out_a <= 0.0:
                continue
            for channel in range(3):
                canvas[index + channel] = int(
                    (data[index + channel] * src_a
                     + canvas[index + channel] * dst_a * (1.0 - src_a)) / out_a)
            canvas[index + 3] = int(out_a * 255.0)
    return bytes(canvas)


def _composite_over(canvas: bytearray, layer: bytes, left: int, top: int,
                    width: int, height: int) -> None:
    for y in range(height):
        dy = top + y
        if dy < 0 or dy >= STAGE_HEIGHT:
            continue
        for x in range(width):
            dx = left + x
            if dx < 0 or dx >= STAGE_WIDTH:
                continue
            source = (y * width + x) * 4
            alpha = layer[source + 3] / 255.0
            if alpha <= 0.0:
                continue
            target = (dy * STAGE_WIDTH + dx) * 4
            for channel in range(3):
                canvas[target + channel] = int(
                    canvas[target + channel] * (1.0 - alpha) + layer[source + channel] * alpha)
            canvas[target + 3] = 255


def compose_loading_layers(loader: ImageLoader) -> tuple[bytes, bytes, bytes]:
    """Return (full plate, base without emblem, straight-alpha emblem layer)."""
    background, width, height = _image(loader, "load_town_I51.dds")
    if (width, height) != (STAGE_WIDTH, STAGE_HEIGHT):
        raise ValueError(f"load_town_I51 is {width}x{height}, expected 1280x768")
    canvas = bytearray(background)

    # White-matte blood decals must multiply onto the parchment, not paint white cards.
    _blend(canvas, _scale(_image(loader, "load_town_I29.dds"), 512, 628), 384, 170)
    _blend(canvas, _scale(_image(loader, "load_town_I2C.dds"), 303, 351), 490, 330, 0.95)
    _blend(canvas, _scale(_image(loader, "load_town_I47.dds"), 160, 171), 600, 310, 0.9)
    base = bytes(canvas)
    emblem = _emblem_layer(loader)
    full = bytearray(base)
    _composite_over(full, emblem, EMBLEM_X, EMBLEM_Y, EMBLEM_WIDTH, EMBLEM_HEIGHT)
    return bytes(full), base, emblem


def compose_loading_frame(loader: ImageLoader) -> bytes:
    """Compose the parchment/glow/blood/emblem loading plate at 1280x768."""
    return compose_loading_layers(loader)[0]


def clean_hint(text: str) -> str:
    text = text.replace("\x00", "").strip()
    text = re.sub(r"<([A-Za-z0-9_]+)/>",
                  lambda match: TOKEN_LABELS.get(match.group(1), match.group(1)), text)
    text = re.sub(r"<[^>]*>", "", text)
    return re.sub(r"\s+", " ", text).strip()


def read_loading_hints(manager: ResourceManager) -> list[str]:
    try:
        document = read_gff4_bytes(manager.read("vlowlevelloadhints.gda"))
    except Exception as error:  # noqa: BLE001 - a missing hint table is not fatal
        print(f"loading: cannot read vlowlevelloadhints.gda: {error}", file=sys.stderr)
        return []
    rows = next((field.value for field in document.top_level.fields if field.label == 10003), None)
    if not isinstance(rows, list):
        return []
    table_path = manager.root / "packages" / "core" / "data" / "talktables" / "core_en-us.tlk"
    if not table_path.is_file():
        candidates = sorted((manager.root / "packages" / "core" / "data" / "talktables").glob("core_*.tlk"))
        if not candidates:
            return []
        table_path = candidates[0]
    lookup = read_talk_table(table_path).text_map()
    hints: list[str] = []
    for row in rows:
        fields = {field.label: field.value for field in row.fields}
        label = str(fields.get(10006, "")).rstrip("\x00")
        if label.lower() == "invalid":
            continue
        text = clean_hint(lookup.get(fields.get(10007, 0), ""))
        if text:
            hints.append(text)
    return hints


def bake_loading(root: str, prefix: str | Path, manager: ResourceManager | None = None) -> Path:
    prefix = Path(prefix)
    prefix.parent.mkdir(parents=True, exist_ok=True)
    manager = manager or ResourceManager(root, use_cache=True)
    loader = ImageLoader(manager)
    pixels, base, emblem = compose_loading_layers(loader)
    write_png(str(prefix.with_suffix(".png")), STAGE_WIDTH, STAGE_HEIGHT, pixels)
    prefix.with_suffix(".rgba").write_bytes(pixels)
    prefix.with_suffix(".base").write_bytes(base)
    prefix.with_suffix(".emblem").write_bytes(emblem)
    prefix.with_suffix(".stage").write_text(f"{STAGE_WIDTH} {STAGE_HEIGHT}\n")
    hints = read_loading_hints(manager)
    prefix.with_suffix(".hints").write_text("\n".join(hints) + ("\n" if hints else ""))
    print(f"baked {prefix}.png {STAGE_WIDTH}x{STAGE_HEIGHT} with {len(hints)} loading hint(s)")
    return prefix


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Bake the DAO loading screen for the runtime")
    parser.add_argument("root")
    parser.add_argument("prefix", help="output path without extension")
    args = parser.parse_args(argv)
    bake_loading(args.root, args.prefix)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
