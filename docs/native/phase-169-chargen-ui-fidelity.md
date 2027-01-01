# Phase 169 — Chargen 1:1 polish: bust portrait, retail sliders, stage composition, face zoom

## What changed

- **Circular portrait is now a bust, not a floating head**
  - `HeadPortraitOptions::bust` (enabled for the chargen medallion, HUD
    portraits unchanged) renders all body items with the live/expression skin
    palette and frames head + shoulders + upper-chest armor (~0.8 m tall).
  - Uses each material's own `alpha_test` flag so female clothing atlases are
    not discarded; lower body is clipped naturally by the medallion circle.
- **Retail slider row style**
  - Shared `draw_appearance_slider_row` used by all Appearance groups (Skin,
    Hair, Eyes, Nose, Mouth, Jaw/Cheeks, Neck/Ears, Portrait):
    - outward-pointing arrow buttons at both ends,
    - thin unfilled bronze track with end caps,
    - cream/gold diamond handle at the current value,
    - attribute label to the right of the right arrow,
    - no numeric readout, no filled bar.
  - Updated hit geometry (`x 584..772`) and click behaviour: clicking an arrow
    now steps the value by one slider step; clicking the track sets the
    continuous value. Slider track now `x 608..746` (138 px wide).
  - Slider tests and `dao-chargen-shot` click coordinates updated to the new
    track; `format_portrait_slider` removed (unused).
- **Face zoom on the Appearance sliders section**
  - `render_paperdoll(..., bool bust, double screen_offset_x)` accepts a bust
    camera preset. Chargen passes `bust = (screen == Appearance)` so entering
    the sliders screen zooms the live preview to head/shoulders/upper chest
    (matches retail `AppearanceSoundSetScene.StartScene -> SetCameraPreset 1`)
    and returns to full body on Previous/RaceGender (`SkipScene/Previous ->
    SetCameraPreset 0`).
  - Portrait expression palette still drives the bust head/chest pose.
  - Contact shadow is skipped when the silhouette touches the bottom of the
    panel (bust crop), so no bogus floor blob appears in close-up.
- **Stage/character placement closer to retail Race/Gender**
  - Backdrop camera aims `0.78 m` right of the char_player waypoint, placing
    the left column/plinth in the left third and the wall/ledge/flagstone floor
    behind the character (retail stage balance).
  - Full-body preview is centered using the body silhouette (weapon hilt only
    expands vertical framing), fills more of the panel height (`fit 1.02`), and
    shifts `0.17` of frame width toward the right so the character stands
    right-of-center against the left column, boots on the floor.
  - Default preview yaw changed from `-0.6` to `-0.25` rad (~-14°): near-frontal
    with slight three-quarter turn like the retail stage; drag-orbit still works.
  - `dao-chargen-shot` cache key now includes the screen so switching from
    Race/Gender to Appearance re-renders the preview in the shot tool.

## Verification

- `dao-chargen-shot` on the real install investigated:
  - circular portrait medallion: head/face + shoulders + pauldrons/chest armor
    inside the gold ring, head unclipped, lower chest cropped by the circle;
  - Appearance screen (e.g. Hair, Portrait): 340x700 preview is waist-up bust
    with face large and readable, shoulders/upper-armor in frame, no mesh
    clipping; return to Race/Gender restores full body;
  - Race/Gender full body: right-of-center, full height, boots grounded with
    contact shadow, left column + plinth + stone wall + ledge + flagstone floor;
    no clipping at either edge;
  - slider crop: outward arrows, thin track with end caps, diamond handle,
    right-side label text, no numeric/fill; labels fit and spacing is even.
- `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529 passed /
  20 skipped.

## Notes

- Camera composition values mirror the retail paper-doll presets
  (`GUIPaperdollScene.cpp`: full-body FOV 45°, height 1.9, pitch -10°, yaw
  180°; head preset cameraHeadDistance 0.65, height offset -0.05, side offset
  -0.19) adapted to our 340x700 narrow panel and Z-up model space.
- Remaining fidelity gaps: right arrow/handle edge margin is tight, stage
  backdrop lighting is still a software approximation (no dynamic paperdoll
  lights / true projected cast shadow), and category selected-banner artwork
  is text+arrows rather than the retail ribbon art.
