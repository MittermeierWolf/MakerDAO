#!/usr/bin/env python3
"""Bake a menu screen for the native game shell.

The menu is drawn by ``menu_shell.py`` from the game's own movie timeline; this tool
wraps that frame into files the runtime can load without a GFx interpreter:

  ``<prefix>.png``   human-readable frame
  ``<prefix>.rgba``  raw RGBA8 pixels, stage-sized, for the SDL texture
  ``<prefix>.json``  stage size plus the button rows, with the clip name each row came
                     from and the label the talk table supplied

Rows come from the movie itself — the button clips' composed matrices at the profile's
root frame. Detecting the gold labels in the pixels was tried first and lost: the logo
and the battlefield are as bright as the text, and the dimmed ``LoadGameButton`` fell
below every threshold that kept the rest.

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py <root> <prefix> [--mode start|pause]
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import menu_shell  # noqa: E402  (the renderer this bake wraps)

from dao_port.gfx import Matrix, parse_movie  # noqa: E402
from dao_port.resource_manager import ResourceManager  # noqa: E402

#: DAO's menu labels are right-aligned inside the stack; this is the shared right edge.
TEXT_RIGHT = 990.0
ROW_HEIGHT = 26.0


def locate_buttons(movie, profile, sx: float = 1.0, sy: float = 1.0) -> list[dict[str, object]]:
    """Return every named button clip with its output-pixel origin and label."""
    labels = profile["labels"]
    hidden = set(profile.get("hidden", ()))
    found: dict[str, tuple[float, float]] = {}

    def walk(display, parent: Matrix, depth: int) -> None:
        for _, placement in sorted(display.items()):
            matrix = placement.matrix.then(parent)
            if placement.name and placement.name in labels:
                found[placement.name] = (matrix.tx / 20.0, matrix.ty / 20.0)
            if depth >= 6:
                continue
            sprite = movie.sprites.get(placement.character)
            if sprite is not None and sprite.frames:
                walk(sprite.frames[0], matrix, depth + 1)

    root_frame = profile.get("root_frame") or 0
    if movie.frames and root_frame < len(movie.frames):
        display = movie.frames[root_frame]
    else:
        display = movie.root
    walk(display, Matrix(), 0)

    rows: list[dict[str, object]] = []
    for clip, (x, y) in sorted(found.items(), key=lambda item: item[1][1]):
        if clip in hidden:
            continue
        entry = labels[clip]
        # The profile maps a clip to (strref, fallback caption); the talk table supplies
        # the locale string at render time, the fallback is what the bake records.
        text = entry[1] if isinstance(entry, tuple) else entry
        rows.append({
            "clip": clip,
            "text": text,
            "x": x * sx,
            "y": y * sy,
            "w": max(24.0, TEXT_RIGHT - x) * sx,
            "h": ROW_HEIGHT * sy,
        })
    return rows


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Bake a menu screen for the runtime")
    parser.add_argument("root")
    parser.add_argument("prefix", help="output path without extension")
    parser.add_argument("--mode", choices=sorted(menu_shell.PROFILES), default="start")
    parser.add_argument("--size", default=None)
    args = parser.parse_args(argv)

    prefix = Path(args.prefix)
    prefix.parent.mkdir(parents=True, exist_ok=True)
    png = prefix.with_suffix(".png")

    # Capture the canvas the renderer hands to ``write_png``: the pixels are already in
    # memory, and the PNG is written for humans in the same pass.
    captured: dict[str, object] = {}
    real_write_png = menu_shell.write_png

    def capture(path: object, width: int, height: int, data: bytes) -> None:
        captured["width"] = width
        captured["height"] = height
        captured["data"] = data
        real_write_png(path, width, height, data)

    menu_shell.write_png = capture
    render_args = [args.root, str(png), "--mode", args.mode]
    if args.size:
        render_args += ["--size", args.size]
    elif args.mode == "start":
        # The animated native title screen is baked by bake_title.py under
        # ``<parent>/title_anim``; the 1024x768 frame written here is a preview.
        render_args += ["--root-frame", "100"]
    previous_argv = sys.argv
    sys.argv = ["menu_shell.py"] + render_args
    try:
        status = menu_shell.main()
    finally:
        sys.argv = previous_argv
        menu_shell.write_png = real_write_png
    if status != 0 or "data" not in captured:
        print("menu_shell did not produce a frame", file=sys.stderr)
        return status or 1

    width = int(captured["width"])  # type: ignore[arg-type]
    height = int(captured["height"])  # type: ignore[arg-type]
    canvas = bytes(captured["data"])  # type: ignore[arg-type]
    prefix.with_suffix(".rgba").write_bytes(canvas)

    profile = menu_shell.PROFILES[args.mode]
    resources = ResourceManager(args.root, use_cache=False)
    movie = parse_movie(resources.read_resolution(resources.resolve(str(profile["gfx"]))))
    rows = locate_buttons(movie, profile, width / movie.stage_width, height / movie.stage_height)
    payload = {"stage": [width, height], "mode": args.mode, "movie": str(profile["gfx"]),
               "rows": rows}
    prefix.with_suffix(".json").write_text(json.dumps(payload, indent=2) + "\n")

    # Pipe-delimited sidecar for the runtime: the C++ shell has no JSON parser and
    # does not need one for six rows.
    lines = [f"stage|{width}|{height}"]
    for row in rows:
        lines.append("|".join([str(row["clip"]), str(row["text"]),
                               f"{row['x']:.1f}", f"{row['y']:.1f}",
                               f"{row['w']:.1f}", f"{row['h']:.1f}"]))
    prefix.with_suffix(".rows").write_text("\n".join(lines) + "\n")
    if args.mode == "start":
        import bake_title  # noqa: PLC0415 - animated title pack for the runtime

        bake_title.main([args.root, str(prefix.parent / "title_anim")])
    print(f"baked {prefix}.png {width}x{height} from {profile['gfx']} with {len(rows)} rows")
    for row in rows:
        print(f"  {str(row['clip']):28s} {str(row['text']):22s} "
              f"x={row['x']:.1f} y={row['y']:.1f}")
    if args.mode == "start":
        # Runtime may enable the Load Game button dynamically (the baked
        # title dims it because Disable_mc is authored for an empty save list).
        # Bake a second full frame with LoadGameButton enabled; geometry and
        # rows are identical, only the button art/text colour changes.
        enabled_png = prefix.with_name(prefix.name + "_enabled").with_suffix(".png")
        enabled_profile = dict(profile)
        enabled_profile.pop("dimmed", None)
        enabled_profile.pop("only_under", None)
        captured.clear()
        menu_shell.PROFILES["start"] = enabled_profile
        menu_shell.write_png = capture
        sys.argv = ["menu_shell.py", args.root, str(enabled_png), "--mode", "start"]
        if args.size:
            sys.argv += ["--size", args.size]
        try:
            status = menu_shell.main()
        finally:
            sys.argv = previous_argv
            menu_shell.write_png = real_write_png
            menu_shell.PROFILES["start"] = profile
        if status == 0 and "data" in captured:
            enabled_rgba = prefix.with_name(prefix.name + "_enabled").with_suffix(".rgba")
            enabled_rgba.write_bytes(bytes(captured["data"]))  # type: ignore[arg-type]
            print(f"baked {enabled_png} (Load Game enabled variant)")

    if args.mode == "start":
        import bake_loading  # noqa: PLC0415 - sibling tool, only needed for the start menu

        bake_loading.bake_loading(args.root, prefix.parent / "loading", resources)
        import bake_save_menu  # noqa: PLC0415 - save/load menu backdrop and art

        bake_save_menu.main([args.root, str(prefix.parent)])
        import bake_pause_menu  # noqa: PLC0415 - in-game pause chrome

        bake_pause_menu.main([args.root, str(prefix.parent)])
        import bake_journal_menu  # noqa: PLC0415 - in-game journal art

        bake_journal_menu.main([args.root, str(prefix.parent)])
        import bake_inventory_menu  # noqa: PLC0415 - in-game inventory book art

        bake_inventory_menu.main([args.root, str(prefix.parent)])
        import bake_options_menu  # noqa: PLC0415 - in-game options menu art

        bake_options_menu.main([args.root, str(prefix.parent)])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
