"""Render a real UI screen straight from the game's own movie timeline.

The layout is not authored here: the .gfx timeline already places every button
(clip names such as ``ResumeGame_mc`` / ``NewGameButton``), and the
ActionScript only calls ``SetText`` with a talk-table string ref. This tool
reproduces exactly that split — timeline for geometry, talk table for labels.

``--mode pause`` renders ``mainmenu.gfx`` (in-game pause menu; the menu slides
in during frames 6-12 of ``Menu_mc``). ``--mode start`` renders
``startmenu2.gfx`` (title screen), hiding the entries the engine hides when no
save exists (Resume/Module/Screenshots).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gfx import (  # noqa: E402
    Matrix,
    _draw_display,
    link_imports,
    parse_movie,
    resize_rgba,
    write_png,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402
from dao_port.talk_table import read_talk_table  # noqa: E402

# strrefs from each movie's Localization class (__Packages/Localization.as)
PROFILES = {
    "pause": {
        "gfx": "mainmenu.gfx",
        "frame_overrides": {79: 12},
        "root_frame": None,
        "labels": {
            "ResumeGame_mc": (336209, "Resume Game"),
            "SaveGame_mc": (336194, "Save Game"),
            "LoadGame_mc": (169422, "Load Game"),
            "Options_mc": (169423, "Options"),
            "Screenshots_mc": (378170, "Player Profile"),
            "Exit_mc": (336210, "Exit Game"),
        },
        "hidden": {"HitArea_mc"},
        "layout": {"Background_mc": "scale", "Menu_mc": "bottom-right",
                   "LoginWidgetContainer_mc": "bottom-left"},
    },
    "save_bg": {
        # Landscape title artwork alone: the save/load Screen sits on top of
        # this in the main menu (or on a paused in-game frame); no logo,
        # buttons or cloud matte are part of the backdrop.
        "gfx": "startmenu2.gfx",
        "frame_overrides": {},
        "root_frame": 40,
        "alpha_overrides": {
            "BlackContainer_mc": 0.0,
            "StartButtons_mc": 0.0,
            "LogoContainer_mc": 0.0,
            "EdgeShadowContainer_mc": 1.0,
            "LoginWidgetContainer_mc": 0.0,
        },
        "labels": {},
        "hidden": {"ResumeButton", "ModuleButton", "ScreenshotsButton", "HitArea_mc",
                   "Down_mc", "Cloud2_mc", "StartButtons_mc", "LoginWidgetContainer_mc"},
        "layout": {"BackgroundImageContainer_mc": "scale"},
    },
    "start": {
        "gfx": "startmenu2.gfx",
        "frame_overrides": {},
        "root_frame": 40,
        "alpha_overrides": {
            "BlackContainer_mc": 0.0,
            "StartButtons_mc": 1.0,
            "LogoContainer_mc": 1.0,
            "EdgeShadowContainer_mc": 1.0,
            "NewGameButton": 1.0,
            "LoadGameButton": 1.0,
            "OptionsButton": 1.0,
            "DownloadableContentButton": 1.0,
            "CreditsButton": 1.0,
            "QuitButton": 1.0,
        },
        "labels": {
            "NewGameButton": (169420, "New Game"),
            "LoadGameButton": (169422, "Load Game"),
            "OptionsButton": (169423, "Options"),
            "DownloadableContentButton": (325636, "Downloadable Content"),
            "CreditsButton": (169424, "Credits"),
            "QuitButton": (169426, "Quit"),
            "ResumeButton": (269932, "Resume"),
        },
        # Cloud2_mc is the runtime cloud matte; painting it literally produces the
        # white plate retail never shows (verified against a retail screenshot).
        "hidden": {"ResumeButton", "ModuleButton", "ScreenshotsButton", "HitArea_mc",
                   "Down_mc", "Cloud2_mc"},
        "only_under": {"Disable_mc": "LoadGameButton"},
        "dimmed": {"LoadGameButton"},
        "layout": {"BackgroundImageContainer_mc": "scale",
                   "StartButtons_mc": "bottom-right",
                   "LoginWidgetContainer_mc": "bottom-left"},
        # Focused row shows the glow clip, which is the last frame of the button art.
        "focus": ("NewGameButton", {140: 13}),
    },
}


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
    parser.add_argument("--mode", choices=sorted(PROFILES), default="pause")
    parser.add_argument("--gfx", default=None, help="override the profile's movie")
    parser.add_argument("--frame", type=int, default=None, help="Menu_mc settle frame")
    parser.add_argument("--root-frame", type=int, default=None, help="root timeline frame")
    parser.add_argument("--size", default=None, help="output size WxH (stage layout)")
    parser.add_argument("--scale", nargs=2, type=float, default=None,
                        help="render the whole stage at SX SY (for high-res bakes)")
    parser.add_argument("--stretch", action="store_true", help="resample instead of relayout")
    args = parser.parse_args()

    profile = PROFILES[args.mode]
    gfx_name = args.gfx or str(profile["gfx"])
    frame_overrides = dict(profile["frame_overrides"])
    if args.frame is not None:
        frame_overrides = {79: args.frame}
    root_frame = args.root_frame if args.root_frame is not None else profile.get("root_frame")

    manager = ResourceManager(args.root, use_cache=True)
    resolution = manager.resolve(gfx_name)
    if not resolution.winner:
        print(f"{gfx_name}: not found", file=sys.stderr)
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
    for clip, (strref, fallback) in dict(profile["labels"]).items():
        text = table.lookup(strref) if table is not None else None
        labels[clip] = (text or fallback).rstrip("\x00")

    stage = None
    root_matrix = Matrix()
    if args.size:
        stage = tuple(int(part) for part in args.size.lower().split("x"))
    width, height = movie.stage_width, movie.stage_height
    if args.scale:
        sx, sy = args.scale
        root_matrix = Matrix(a=sx, d=sy)
        render_width = max(1, int(round(width * sx)))
        render_height = max(1, int(round(height * sy)))
    else:
        render_width, render_height = stage if stage else (width, height)
    canvas = bytearray([0, 0, 0, 255]) * (render_width * render_height)
    r, g, b = movie.background
    for index in range(0, len(canvas), 4):
        canvas[index] = r
        canvas[index + 1] = g
        canvas[index + 2] = b

    display = movie.root
    if root_frame is not None and movie.frames:
        display = movie.frames[min(len(movie.frames) - 1, max(0, root_frame))]



    _draw_display(movie, display, root_matrix, canvas, render_width, render_height,
                  image_loader=loader, frame_overrides=frame_overrides, labels=labels,
                  hidden=set(profile["hidden"]),
                  alpha_overrides=dict(profile.get("alpha_overrides") or {}),
                  only_under=dict(profile.get("only_under") or {}),
                  dimmed=set(profile.get("dimmed") or ()),
                  focus=profile.get("focus"), stage=stage,
                  layout=dict(profile.get("layout") or {}),
                  blend_overrides=dict(profile.get("blend_overrides") or {}))

    if stage and args.stretch:
        canvas = resize_rgba(bytes(canvas), render_width, render_height, stage[0], stage[1])
        render_width, render_height = stage
    width, height = render_width, render_height

    write_png(args.out, width, height, bytes(canvas))
    print(f"{gfx_name}: {width}x{height} mode={args.mode} labels={len(labels)} "
          f"talk_table={'yes' if table else 'no'}")
    for clip, text in labels.items():
        print(f"  {clip}: {text!r}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
