#!/usr/bin/env python3
"""Bake the Character Generation UI chrome and icons from ``chargen.gfx``.

Outputs raw straight-alpha RGBA + ``.size`` pairs beside the other menu art
(default ``native/build/menu``):

  chargen_base_race.{rgba,size}        Race / Gender / Class / Background chrome
  chargen_base_appearance.{rgba,size}  Appearance and Voice chrome
  chargen_base_attributes.{rgba,size}  Attributes chrome (incl. description panel)
  chargen_base_skills.{rgba,size}      Skills chrome (points bar, description panel)
  chargen_base_spells.{rgba,size}      Spells / Talents chrome
  chargen_icon_<name>.{rgba,size}      icon artwork crops (gender, race, class,
                                       origin, ability/skill/talent icons)

Dynamic text, localized labels, option icons, selection state, attribute rows,
ability grids/descriptions and the difficulty dialog are drawn by the C++
renderer (``native/src/ui/chargen_menu.cpp``).

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/bake_chargen_menu.py <root> [out_dir]
"""

from __future__ import annotations

import argparse
import re
import sys
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from render_gfx import ImageLoader  # noqa: E402

from dao_port.gff4 import read_gff4_bytes  # noqa: E402
from dao_port.gfx import (  # noqa: E402
    Matrix,
    _draw_display,
    link_imports,
    parse_movie,
)
from dao_port.resource_manager import ResourceManager  # noqa: E402

STAGE_W = 1024
STAGE_H = 768


def write_rgba(prefix: Path, rgba: bytes, width: int, height: int) -> None:
    prefix.with_suffix(".rgba").write_bytes(bytes(rgba))
    prefix.with_suffix(".size").write_text(f"{width} {height}\n")


def copy_fonts(manager: ResourceManager, out_dir: Path) -> None:
    for name in ("nogard.ttf", "nogard_text.ttf"):
        resolution = manager.resolve(name)
        if resolution.missing or resolution.winner is None:
            continue
        payload = manager.read_resolution(resolution)
        if payload:
            (out_dir / name).write_bytes(payload)


def gda_rows(manager: ResourceManager, name: str):
    doc = read_gff4_bytes(manager.read_resolution(manager.resolve(name)))
    cols = [int(c.fields[0].value) for c in doc.top_level.get(10002).value]
    for r in doc.top_level.get(10003).value:
        cells = {}
        for i, col in enumerate(cols):
            f = r.fields[i] if i < len(r.fields) else None
            v = getattr(f, "value", None) if f is not None else None
            if isinstance(v, bytes):
                v = v.decode("utf-8", "replace")
            if isinstance(v, str):
                v = v.split("\x00", 1)[0]
            cells[col] = v
        yield cells


def column_hash(name: str) -> int:
    return zlib.crc32(name.lower().encode("utf-16-le"))


def safe_icon_name(name: str) -> str:
    return "".join(ch.lower() if (ch.isalnum() or ch in "_-") else "_" for ch in name)


def collect_icon_names(manager: ResourceManager) -> list[str]:
    names: set[str] = set()

    def add(value) -> None:
        if isinstance(value, str) and value.strip():
            names.add(value.strip())

    for row in gda_rows(manager, "gender.gda"):
        add(row.get(column_hash("Icon")))
    for row in gda_rows(manager, "raceicons.gda"):
        add(row.get(column_hash("Male")))
        add(row.get(column_hash("Female")))
    for row in gda_rows(manager, "cla_data.gda"):
        add(row.get(column_hash("Icon")))
    for row in gda_rows(manager, "background_icons.gda"):
        for col in ("Dwarf", "Elf", "Human"):
            add(row.get(column_hash(col)))
    for row in gda_rows(manager, "abi_base.gda"):
        add(row.get(column_hash("Icon")))
    return sorted(names)


def load_movie(manager: ResourceManager):
    def loader(url: str):
        key = url.lower()
        name = key[:-4] + ".gfx" if key.endswith(".swf") else key
        return parse_movie(manager.read_resolution(manager.resolve(name)))

    return loader


def bake_base(
    movie, loader, name: str, root_frame: int, overrides: dict[int, int],
    hidden: set[str], hidden_chars: set[int], out_dir: Path,
) -> None:
    canvas = bytearray([12, 10, 8, 255]) * (STAGE_W * STAGE_H)
    _draw_display(
        movie,
        movie.frames[root_frame],
        Matrix(),
        canvas,
        STAGE_W,
        STAGE_H,
        image_loader=loader,
        frame_overrides=overrides,
        hidden=hidden,
        hidden_chars=hidden_chars,
    )
    write_rgba(out_dir / name, bytes(canvas), STAGE_W, STAGE_H)
    print(f"baked {name}.rgba {STAGE_W}x{STAGE_H} from root frame {root_frame}")


def clamp_frame(movie, sprite_id: int, frame: int) -> int:
    sprite = movie.sprites.get(sprite_id)
    if sprite is None or not sprite.frames:
        return frame
    return max(0, min(frame, len(sprite.frames) - 1))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root")
    parser.add_argument("out_dir", nargs="?",
                        default=str(REPO_ROOT / "native" / "build" / "menu"))
    args = parser.parse_args(argv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manager = ResourceManager(str(args.root), use_cache=True)
    loader = ImageLoader(manager)
    copy_fonts(manager, out_dir)
    movie = parse_movie(manager.read_resolution(manager.resolve("chargen.gfx")))
    link_imports(movie, load_movie(manager))

    common_hidden = {"TextField", "header_txt_mc"}
    bases = [
        (
            "chargen_base_race", 32,
            {684: 29, 683: 29, 682: 29, 681: 29, 680: 29, 675: 53, 661: 0, 667: 0, 703: 0},
            common_hidden | {"icons", "scrolling_description_mc", "description_header_mc"},
            set(),
        ),
        (
            "chargen_base_appearance", 52,
            {730: 29, 652: 44, 661: 0, 667: 0, 703: 0, 660: 0, 569: 0, 568: 0, 567: 0},
            common_hidden | {"SliderGroupNames_mc", "SliderGroup_mc", "SoundSetList_mc",
                             "TestSoundSetButton_mc", "NameFieldPulse_mc"},
            set(),
        ),
        (
            "chargen_base_attributes", 72,
            {731: 19, 565: 14, 561: 39, 553: 19, 661: 0, 667: 0, 703: 0},
            common_hidden | {"AttributeList_mc", "points_available_label_mc", "pointsleft_mc"},
            set(),
        ),
        (
            "chargen_base_skills", 92,
            {552: 38, 550: 29, 541: 19, 531: 0, 661: 0, 667: 0, 703: 0},
            common_hidden | {"ScrollingSkills_mc", "Icon_mc", "Header_mc", "Text_mc",
                             "points_available_label_mc", "pointsleft_mc"},
            {546},
        ),
        (
            "chargen_base_spells", 112,
            {532: 23, 550: 29, 541: 19, 531: 0, 661: 0, 667: 0, 703: 0},
            common_hidden | {"ScrollingAbilities_mc", "Icon_mc", "Header_mc", "Text_mc",
                             "points_available_label_mc", "pointsleft_mc"},
            {546},
        ),
    ]
    for name, frame, overrides, hidden, hidden_chars in bases:
        overrides = {sid: clamp_frame(movie, sid, fr) for sid, fr in overrides.items()}
        bake_base(movie, loader, name, frame, overrides, hidden, hidden_chars, out_dir)

    icons = collect_icon_names(manager)
    baked = 0
    missing: list[str] = []
    for icon in icons:
        crop = None
        for key in (icon, icon + ".dds"):
            crop = loader(key)
            if crop is not None:
                break
        if crop is None:
            missing.append(icon)
            continue
        rgba, w, h = crop
        write_rgba(out_dir / f"chargen_icon_{safe_icon_name(icon)}", rgba, w, h)
        baked += 1
    print(f"baked {baked} character-generation icons ({len(missing)} missing)")
    if missing:
        print("missing icons:", ", ".join(sorted(missing)[:30]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
