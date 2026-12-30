# Phase 131 — GFX DefineScale9Grid support (Options panel frame)

## Symptom

After phase 130 the Options menu typography and chrome matched, but the main
panel frame still looked like a low-resolution flame/swoosh stretching across
the right/bottom edge. The user's sketch (`native/build/scratch/frames.jpg`)
showed the original is a square frame with only a small corner shape in the
bottom right.

## Fact (from the shipped movie)

`optionsmenu.gfx` contains four **DefineScale9Grid** tags (tag 78). The
tag payload is `<u16 character id><RECT grid rect in twips>` (evidence:
DAODecomp `GFxTag_DefineScale9Grid = 78`, `GFx_Scale9GridLoader` in
`src/ThirdParty_Scaleform/GFxTagLoaders.cpp`, and `GFxScale9GridInfo::Compute`
geometry preserving local border thickness in the destination while stretching
the centre).

Parsed grids in `optionsmenu.gfx`:

| character | meaning | grid rect (px, local) |
|---|---|---|
| 289 | main Options panel sprite (child shape 288, bitmap 287 `OptionsMenu_I11F.dds` 86×103) | x 42.5..47.75, y 13.0..17.0 |
| 304 | checkbox box sprite (shape 303, bitmap 302) | x 9.5..28.5, y 9.5..28.5 |
| 218 | picker `ListBackground_mc` | x 71.75..215.25, y 6.5..7.75 |
| 131 | scrollbar `Track_mc` | x 0..30.05, y 17.0..26.0 |

The panel sprite is placed at scale **(11.126, 6.029)** (968×620 logical px).
Without scale9 that stretches the entire 86×103 atlas, turning its border
ornament into the flame swoosh. With scale9 the border strips keep their
authored local size (left 42.5, right 39.25, top 13, bottom 86 logical px) and
only the 5.25×4.0 centre rectangle stretches to the full panel bounds, giving
a square panel with the small bottom-right corner ornament.

## Implementation

- `src/dao_port/gfx.py`
  - `TAG_DEFINE_SCALE9_GRID = 78`; `Movie.scale9: dict[id, (x0,y0,x1,y1)]`
    populated from the tag (`_read_rect(payload, 2)`; rect twips → /20 px).
  - `_character_local_bounds()` computes sprite local bounds from shapes,
    morphs, text and nested placed children.
  - `_draw_display` renders a scale9 sprite as 9 affine slices: destination
    bounds stay the normal placement-scaled bounds; outer borders keep
    `(grid - bounds) * parent_pixel_scale` thickness; each slice renders the
    untouched sprite frame through a temporary canvas and composites it back.
    Non-axis-aligned/blended placements fall back to the previous path.
- `native/tools/bake_options_menu.py` bases regenerated from the oracle; runtime
  unchanged (it consumes the baked chrome). The panel bitmap fill's negative-x
  matrix mirrors the atlas, so `orient_panel_sprite()` mirrors shape 288's
  placement around the sprite bounds (keeping grid 289 untouched): the tear
  then sits bottom-right and the small curved ornament bottom-left, as in the
  original. Other scale9 targets (checkbox, picker list, scrollbar track) have
  positive fill matrices and need no orientation adjustment.
- Tests added in `tests/test_gfx_render.py`:
  `test_parse_movie_reads_scale9_grid` (tag 78 → panel rect values) and
  `test_scale9_keeps_corner_size_while_center_stretches` (5px corner stays
  5px under a 5× placement scale).

## Validation

- `PYTHONPATH=src .venv/bin/python native/tools/bake_options_menu.py ...` —
  all bases/widgets regenerated (~79 s; bilinear + 9-slice panel).
- 1920×1080 `dao-game --focus OptionsButton --activate --shot` render
  (`native/build/scratch/options_after2.png`) inspected: main panel is a clean
  rectangle with a small bottom-right ornament; tabs, controls, header bars and
  buttons intact.
- `.venv/bin/pytest -q` — 521 passed, 20 skipped.
- `ctest --test-dir native/build --output-on-failure` — 53/53.
