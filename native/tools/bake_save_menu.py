#!/usr/bin/env python3
"""Bake the save/load menu backdrop and interface art for the native shell.

Writes raw RGBA + ``.size`` pairs next to the menu prefix (default
``native/build/menu``):

  save_bg.{rgba,size}                1920x1080 landscape backdrop (title art)
  save_button.{rgba,size}             normal wide button art (SaveLoad_I4, 400x50)
  save_button_hover.{rgba,size}       hover wide button art (SaveLoad_IB, 400x50)
  save_split.{rgba,size}              normal split button art (Login_I62, 256x46)
  save_split_hover.{rgba,size}        hover split button art (Login_I66, 256x46)
  save_highlight.{rgba,size}          selected-row gradient (SaveLoad_I16, 500x28)
  save_icon.{rgba,size}               class icon placeholder (DefaultClassIcon, 24x24)
  save_default_screenshot.{rgba,size} fallback screenshot (409x231)
  popup_background.{rgba,size}       popuplayer.gfx DiagPop_2_m background (inventory_I303, 518x112)
  popup_divider.{rgba,size}          popuplayer.gfx FootDivider shape (inventory_I307, 344x25)
  popup_button.{rgba,size}           popuplayer.gfx popup button art (DialoguePop_I17, 253x46)
  save_bg.png                         human-readable backdrop

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_save_menu.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from dao_port.gfx import read_png, write_png  # noqa: E402
from dao_port.resource_manager import ResourceManager  # noqa: E402
from render_gfx import ImageLoader  # noqa: E402

ASSETS = {
    "save_button": "SaveLoad_I4.dds",
    "save_button_hover": "SaveLoad_IB.dds",
    "save_split": "Login_I62.dds",
    "save_split_hover": "Login_I66.dds",
    "save_highlight": "SaveLoad_I16.dds",
    "save_icon": "DefaultClassIcon.dds",
    "save_default_screenshot": "dxt1_DefaultScreenshot.dds",
    "popup_background": "inventory_I303.dds",
    "popup_divider": "inventory_I307.dds",
    "popup_button": "DialoguePop_I17.dds",
}


def write_rgba(prefix: Path, rgba: bytes, width: int, height: int) -> None:
    prefix.with_suffix(".rgba").write_bytes(bytes(rgba))
    prefix.with_suffix(".size").write_text(f"{width} {height}\n")


def render_backdrop(root: str, out_dir: Path, menu_prefix: Path) -> None:
    png = out_dir / "save_bg.png"
    args = [
        sys.executable,
        str(Path(__file__).resolve().parent / "menu_shell.py"),
        root,
        str(png),
        "--mode",
        "save_bg",
        "--size",
        "1920x1080",
    ]
    result = subprocess.run(args, check=False, capture_output=True, text=True)
    if result.returncode != 0 or not png.is_file():
        raise SystemExit(f"save_bg render failed: {result.stderr.strip()}")
    width, height, rgba = read_png(str(png))
    write_rgba(out_dir / "save_bg", rgba, width, height)
    print(f"baked save_bg.rgba {width}x{height} from startmenu2.gfx")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?", default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    render_backdrop(args.root, out_dir, out_dir / "title")

    manager = ResourceManager(args.root, use_cache=True)
    loader = ImageLoader(manager)
    for name, resource in ASSETS.items():
        loaded = loader(resource)
        if loaded is None:
            print(f"warning: {resource} not found; {name} skipped", file=sys.stderr)
            continue
        rgba, width, height = loaded
        write_rgba(out_dir / name, bytes(rgba), width, height)
        print(f"baked {name}.rgba {width}x{height} from {resource}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
