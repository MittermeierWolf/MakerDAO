# Phase 160 — Jaw/Cheeks-group shape sliders, UI and persistence

## What changed

- New `ChargenJawSettings` and `ChargenMenu::appearance_jaw_settings()`.
  Appearance group 6 (`Jaw / Cheeks`) draws/handles eleven rows in retail order:
  Cheekbone Depth, Cheekbone Width, Cheek Shallow / Full (0..1), Cheekbone
  Height, Cheek Width (0..1), Brow Depth, Brow Height, Chin Height, Chin Depth,
  Chin Width, Jaw Width (signed -1..1, 0.05 steps; `Preset` when untouched).
  Preset/race/gender/background resets clear the overrides.
- `HeadMorphOverrides` gained 11 jaw/cheek morph-pair/positive weights;
  `apply_head_morph_overrides` applies them on `UH_UHM_BASa_0`:
  - Cheekbone Depth `UH_CHK_01`/`06`
  - Cheekbone Width `02`/`03`
  - Cheek Shallow / Full positive-only `07` (`apply_face_positive_slider`)
  - Cheekbone Height `13`/`08`
  - Cheek Width positive-only `04`
  - Brow Depth `UH_BRW_02`/`01`
  - Brow Height `05`/`04`
  - Chin Height `UH_JAW_02`/`06`
  - Chin Depth `03`/`04`
  - Chin Width `05`/`07`
  - Jaw Width `09`/`10`
- `chargen_overrides.hpp` resolves the group with the GUIPaperdoll
  `GetMorphSliderScales` ids 11..21 tables. Cheek Shallow / Full uses the
  inverted signed mapping (`weight = hi - hi*value` for value 0..1, matching
  `SliderWeightFromValue(0xd, ..., invert=true, signed=true)`); other rows use
  the standard signed low/high scale.
- `--hero-morph` now accepts 50 tokens: 39-token mouth spec followed by 11 jaw
  weights (`cheekbone_depth|cheekbone_width|cheek_shallow_full|cheekbone_height|
  cheek_width|brow_depth|brow_height|chin_height|chin_depth|chin_width|jaw_width`).
  Placeholder `-` sections preserve earlier group parsing (skin/eye/nose/mouth
  still parsed when a later group is active). `dao-game`, preview cache and save
  `DMORPH1` envelopes persist/reload the 50-token spec.

## Verification

- Real-install `dao-chargen-shot` with `native/build/menu` produced
  `17_appearance_jaw_group` / `18_appearance_jaw_changed` and logged
  `jaw sliders: cheekbone_depth=1.00 cheekbone_width=-1.00 shallow_full=0.00
  cheekbone_height=1.00 cheek_width=1.00 brow_depth=-1.00 brow_height=1.00
  chin_height=-1.00 chin_depth=1.00 chin_width=-1.00 jaw_width=1.00`; vision
  check confirmed all eleven labels/values and an intact, plausible
  face/portrait without tearing or collapsed geometry.
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. Added `appearance-jaw-sliders` (all rows/reset) and
  `test_jaw_hero_morph_spec_parses` (50-token spec, weights).

## Still open

- Neck / Ears group (Ear Height, Ear Size, Neck Thickness) remains the last
  placeholder appearance group.
