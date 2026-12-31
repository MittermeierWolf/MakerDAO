# Phase 142 — Live Appearance portrait from the selected head preset

## What changed

- `ChargenMenu::set_portrait(rgba, width, height)` accepts a straight-alpha RGBA head
  snapshot; `reset()` clears it, empty/invalid buffers clear it, and a successful
  change bumps `revision()` so hosts redraw their overlay.
- On the Appearance screen, a valid portrait is blitted into the baked circular
  portrait placeholder (stage rect x=669, y=482, 128x128; centered at 733,546,
  matching the grey disk measured from `chargen_base_appearance.rgba`). The existing
  gold frame/rim stays from the baked chrome and the circular alpha mask comes from
  the portrait renderer.
- `dao-game` now loads the portrait tables once at startup (`apr_base.gda`
  `AppearanceTable` + `VariationTables`, with a dedicated ResourceManager that stays
  alive for the chargen session). A cached `update_chargen_portrait()` runs at the
  start of `build_chargen_gpu_quads()` / `render_chargen_screen()` (so both Vulkan
  overlay and CPU SDL paths and `--shot` captures see it):
  - key = `race:gender:preset` (from the current ChargenMenu selection);
  - on a key change it builds the matching `player_placeholder_<race>_<m|f>` body via
    `viewer::build_player_body(..., head_morph_override = selected .mop)` and calls
    `viewer::render_head_portrait(..., 128, ...)`;
  - no work is done on hover or while the key is unchanged; the portrait is only
    computed when entering Appearance or changing race/gender/preset.
- `dao-chargen-shot` now links `dao-area-view-lib` when SDL/viewer build is available
  (`DAO_CHARGEN_SHOT_VIEWER=1`) and uses the same render path inside its `shot`
  helper, so real-install screen captures include the portrait.
- `chargen-menu` adds `appearance-portrait`: a synthetic 4x4 red image fills the
  portrait center pixel in `render_overlay`, and clearing removes it.

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed
  (including the new `appearance-portrait` test); `.venv/bin/pytest -q` 526 passed /
  20 skipped; `parity.py --only script_run` 253/253 PASS.
- Real-install `native/build/dao-chargen-shot "$DAO_ROOT" ...` (2.1 s total):
  `02_appearance.bmp` now shows a rendered fair-skinned, dark-haired human head in
  three-quarter view cleanly masked inside the gold circle; `03_appearance_preset2.bmp`
  differs inside the portrait area (crop diff bbox (38,22)-(104,125) relative to
  (660,475)), proving preset cycling refreshes the portrait while the chrome stays.
- Vision check on `02_appearance.png`: rendered head visible, circular clip clean,
  no oversized rectangle/background bleed.

## Still open

- The 3D full-body preview on the dark left half of the Appearance screen is still
  absent (only the portrait is live).
- Non-Preset appearance sliders, voice preview button/audio, difficulty runtime
  state and the fresh-save nested ability-list layout remain later phases.
