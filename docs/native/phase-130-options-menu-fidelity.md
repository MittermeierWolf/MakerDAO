# Phase 130 — Options menu fidelity pass

Follow-up to phase 129 (GPU layered Options presentation). The user compared
`options_original.jpeg` (GOG 1.05 original) against the reimplementation and
called out the visual gap. This pass closes the concrete, data-backed sources
of that gap without replacing the layered renderer.

## Findings

1. **Wrong typefaces.** `OptionsMenuRenderer` loaded system serif fallbacks
   (Noto Serif / DejaVu Serif / Liberation Serif) because the menu directory
   had no font files. The shipped UI faces are the install's `nogard.ttf`
   (GFX `font32`, `$TitleFont`: headers, labels, picker text) and
   `nogard_text.ttf` (GFX `font13`, `$BodyFont`: slider values, key-binding
   labels and buttons). FreeType at the same nominal pixel height reproduces
   the GFX vector advances almost exactly, e.g. GFX vs `nogard.ttf`:
   `Options` 86.7 vs 87 px @24, `Gameplay` 72.3 vs 71 px @16,
   `Difficulty` 50.7 vs 51 px @12, `Normal` 41.6 vs 42 px @12.
   `bake_options_menu.py` now copies both install faces next to the
   baked art; `load_serif_face` prefers them and only falls back to system
   fonts.
2. **Nearest-neighbour bitmap sampling.** `src/dao_port/gfx.py::_draw_image`
   sampled source pixels with `int(u/w*iw)`. The Options panel shadow atlas
   (`OptionsMenu_IJ5` 86x103) and tab/control chrome are stretched ~11x into
   the 1024x768 stage and baked at 2x, so nearest sampling produced visible
   blocky stair-steps (the "banded/blocky" artifact seen on the panel,
   dropdowns and checkboxes). `_draw_image` now does bilinear sampling at
   texel centres, matching the GPU linear sampler of the original runtime.
3. **Selected tab highlight was inverted.** The tab sprite `Down_mc` has two
   frames: shape 262 / bitmap 261 (normal, brighter trim) and shape 264 /
   bitmap 263 (darker trim). The bake selected frame 1 for the active tab and
   left frame 0 on the others, making the active tab the dull one. Frame 0 is
   now active and frame 1 inactive. The GFX timeline also puts a 50% alpha
   color transform on `Down_mc -> ButtonText_MC` in the unselected state
   (`Down_mc` frame 0 subtree); inactive tab captions now use that dimmed
   colour and the active tab keeps full `#ceb874`.
4. **Dropdown values were left-aligned.** GFX `Picker Text` (text 200,
   `align=2`) is centred at local x=167 inside the 355px field (placement
   x=14 + bounds centre 152.95). The runtime drew at `def.x + 16`; it now uses
   centred text at `def.x + 167`.
5. **Artificial text shadows.** Dynamic picker/slider/key text was rendered
   with a 1px dark offset that the GFX `_draw_text` path does not have (the
   original only fills glyph polygons). Removed; plain centred/right helpers
   replace the shadowed ones.
6. **GFX colour transforms now retain RGB.** `_read_color_transform` parsed
   and discarded the RGB multipliers/addends (kept only alpha). `Placement`
   now stores `mult_rgb` / `add_rgb` and merges them; alpha-only behaviour of
   the existing renderer is unchanged. This is required groundwork for
   matching animated/hover states from the same timelines.

## Files

- `native/tools/bake_options_menu.py` — copies `nogard.ttf` /
  `nogard_text.ttf`; active tab `Down_mc` frame 0, inactive frame 1;
  inactive tab label colour dimmed; docstring updated.
- `src/dao_port/gfx.py` — bilinear `_draw_image`; RGB colour-transform
  parsing/storage/merge.
- `native/src/ui/options_menu.cpp` — install font loading (title/body faces
  mapped to GFX `font32`/`font13`, sizes 12/14/16/24 etc.); picker value
  centred; plain text instead of artificial shadows; key header/label faces.
- `native/build/menu` is regenerated build output (art + `options_labels.txt`
  + two font copies); nothing from the install is committed.

## Validation

- `cmake --build native/build -j 8` — clean.
- `.venv/bin/pytest -q` — 519 passed, 20 skipped.
- `ctest --test-dir native/build --output-on-failure` — 53/53.
- Render at 1920x1080 via `dao-game ... --frames 90 --focus OptionsButton
  --activate --shot` and inspect against `options_original.jpeg`: DAO
  typography now matches, panel/dropdown/checkbox chrome edges are smooth,
  active Game tab is brighter than the dimmed inactive tabs, dropdown values
  are centred.
- Options GPU presentation remains the phase-129 layered path: per-frame
  `build_options_frame(animation_dt)` + `present_quads`, tab switches remain
  GPU texture-pointer swaps; frame spikes and 3 fps stall stay fixed.

## Remaining notes

- The original screenshot was taken in a different aspect/window and with a
  different animated title frame behind the 20% scrim; comparing aligned 4:3
  crops shows the UI geometry, labels and control states line up, while
  background brightness/warmth differs because the animated title frame is
  not the same instant.
- Positional label placement still comes from FreeType metrics rather than
  GFX glyph run bounds (within ~1px at 2x); subpixel kerning could be refined
  later by consuming the GFX glyph shapes directly.
