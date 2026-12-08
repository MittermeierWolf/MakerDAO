"""Render a real UI screen straight from the game's own movie timeline.

The layout is not authored here: the .gfx timeline already places every button
(clip names such as ``ResumeGame_mc``), and the ActionScript only calls
``SetText`` with a talk-table string ref. This tool reproduces exactly that
split — timeline for geometry, talk table for labels — so the result matches
the retail screen instead of a hand-made mock.

Used on ``mainmenu.gfx`` (the in-game pause menu): the menu slides in during
frames 6-12 of ``Menu_mc``, hence the default ``--frame 12``.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from dao_port.gfx import (  # noqa: E402
    Matrix,
    _draw_display,
    link_imports,
    parse_movie,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402
from dao_port.talk_table import read_talk_table  # noqa: E402
from render_gfx import ImageLoader  # noqa: E402

# strrefs from the movie's Localization class (__Packages/Localization.as)
LABEL_STRREFS = {
    "ResumeGame_mc": (336209, "Resume"),
    "SaveGame_mc": (336194, "Save Game"),
    "LoadGame_mc": (169422, "Load Game"),
    "Options_mc": (169423, "Options"),
    "Screenshots_mc": (378170, "Online Features"),
    "Exit_mc": (336210, "Exit Game"),
}

MENU_SPRITE = 79


def _talk_table(root: Path):
    directory = root / "packages" / "core" / "data" / "talktables"
    if not directory.is_dir():
        return None
    for path in sorted(directory.glob("*.tlk")):
        if "en-us" in path.name.lower() or "en_us" in path.name.lower():
            return read_talk_table(path)
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out")
    parser.add_argument("--gfx", default="mainmenu.gfx")
    parser.add_argument("--frame", type=int, default=12, help="Menu_mc settle frame")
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

    table = None
    try:
        table = _talk_table(Path(args.root).expanduser())
    except Exception as error:  # noqa: BLE001 - labels fall back to English
        print(f"talk table unavailable: {error}", file=sys.stderr)

    labels: dict[str, str] = {}
    for clip, (strref, fallback) in LABEL_STRREFS.items():
        text = table.lookup(strref) if table is not None else None
        labels[clip] = text or fallback

    width, height = movie.stage_width, movie.stage_height
    canvas = bytearray([0, 0, 0, 255]) * (width * height)
    r, g, b = movie.background
    for index in range(0, len(canvas), 4):
        canvas[index] = r
        canvas[index + 1] = g
        canvas[index + 2] = b

    _draw_display(movie, movie.root, Matrix(), canvas, width, height,
                  image_loader=loader, frame_overrides={MENU_SPRITE: args.frame}, labels=labels)

    write_png(args.out, width, height, bytes(canvas))
    print(f"{args.gfx}: {width}x{height} frame={args.frame} labels={len(labels)} "
          f"talk_table={'yes' if table else 'no'}")
    for clip, text in labels.items():
        print(f"  {clip}: {text!r}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
