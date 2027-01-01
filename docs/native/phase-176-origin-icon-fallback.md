# Phase 176 — Disabled origin icons reuse the origin's own artwork

## Bug

After phase 175 exposed every Background/origin slot (greyed when unavailable),
only the Magi origin showed a recognizable disabled icon on the Human screen;
Dalish, Commoner and City rendered as plain dark squares.

## Cause

`background_icons.gda` only fills an origin's icon in race columns where that
origin is valid (e.g. Dalish/City only in the Elf column, Commoner only in the
Dwarf column). Phase 175 drew every background slot using `bg.icon[race_id]`,
which is empty for an origin invalid for the selected race, leaving
`draw_option_button` with no image to draw (only the disabled veil).

The baked menu art contains the six origin icons:
`cg_ico_origin_elf_dalish`, `cg_ico_origin_elf_city`,
`cg_ico_origin_dwarf_common`, `cg_ico_origin_dwarf_noble`,
`cg_ico_origin_human_noble`, `cg_ico_origin_mage`. Magi uses the same
`cg_ico_origin_mage` across its valid race columns, which is why Human Warrior
showed it greyed while the Elf/Dwarf-only origins were blank.

## Fix

In `native/src/content/chargen.cpp`, after `fill_per_race("background_icons.gda")`,
each background now gets a fallback icon for race columns left empty: the first
non-empty icon among races 1..3 is copied into any empty column. Valid race
columns keep their race-specific artwork (e.g. Human Noble keeps the blue human
shield, Dwarf Noble keeps the red crown); unavailable origins show their own
origin icon through the same phase-175 disabled styling (alpha 0.4 + dark veil)
as Magi.

## Verification

Live Xvfb Vulkan screenshots:
- Human warrior: all five origin slots show recognizable artwork — Dalish, City,
  Commoner and Magi greyed, Human Noble selected.
- Dwarf warrior: all five shown — Dalish/City/Magi greyed, Commoner and Noble
  available (Noble selected).
`ctest --test-dir native/build --output-on-failure` 56/56; `.venv/bin/pytest -q`
529 passed, 20 skipped.
