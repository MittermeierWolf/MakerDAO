# Phase 168 — Contact/cast shadow grounds the chargen character on the stage floor

## What changed

- Added `composite_chargen_preview(preview_rgba, backdrop_rgba, width, height)` in
  `viewer/chargen_backdrop.hpp/.cpp`:
  - Measures the rendered character silhouette (opaque bbox center/width and the
    bottom foot band of the lowest opaque rows) so the shadow follows the live
    idle pose, class outfit and drag rotation automatically.
  - Before straight-alpha compositing over the fixed `char_stage` backdrop,
    paints a soft two-layer floor shadow: a tight contact pool under the boots
    plus a wider soft cast pool on the flagstones, shifted slightly right/back
    to match the studio key light from the upper left.
  - Works on the existing 340x700 preview without extra allocations per frame;
    only the composite pixel pass changed.
- `dao-game` and `dao-chargen-shot` now call the shared helper instead of their
  duplicate alpha-composite loops (so both CPU and GPU menu paths get the
  shadow).
- Shadow sizing/strength tuned after visual checks: ellipse width ~0.84x the
  opaque body bbox, height ~0.25x width, contact layer up to ~54% darkening and
  broad layer up to ~34% (capped at 74%), fading to zero at the rim.

## Verification

- Real-install `dao-chargen-shot` screenshots (`00_race_initial`,
  `05_appearance`) inspected: the character now appears planted on the stone
  floor with a soft dark patch under/right of the boots; floor texture remains
  visible through the penumbra, no black blob, no misplaced darkening, no halo
  around the sprite.
- Checked on human male noble warrior and female rogue probes; shadow derives
  from the actual silhouette so boots/outfit changes track it.
- `DAO_CHARGEN_TIMING=1` still reports ~5.3–6.5 ms per 340x700 preview render +
  composite in the shot tool (one-time backdrop build remains outside per-shot
  timing).
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped.

## Notes / next

- The shadow is a screen-space floor blob derived from the character silhouette,
  not a projected cast shadow from the room geometry/light rig; a true ground
  plane projection would require sharing one camera with the room render, which
  remains a larger optional fidelity step.
- All remaining chargen appearance/portrait/voice/outfit/weapon/stage items are
  functional; further work shifts toward gameplay/cutscene expression polish.
