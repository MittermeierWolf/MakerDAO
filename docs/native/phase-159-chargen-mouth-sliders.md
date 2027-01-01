# Phase 159 — Mouth-group shape sliders, UI and persistence

## What changed

- New `ChargenMouthSettings { height=-2, lip_size=-2, width=-2,
  overbite_underbite=-2 }` on `ChargenSelection` plus
  `ChargenMenu::appearance_mouth_settings()`.
- Appearance group 5 (`Mouth`) now draws/handles four signed (-1..1, 0.05 step)
  rows: Mouth Height, Lip Size, Mouth Width, Overbite / Underbite; untouched rows
  show `Preset`; preset cycling/race/gender/background resets clear them.
- `HeadMorphOverrides` gained four mouth morph-pair weights; `apply_head_morph_overrides`
  applies them with `apply_face_pair_slider` on the face base mesh
  `UH_UHM_BASa_0`:
  - Mouth Height: negative `UH_MTH_05a_0` / positive `UH_MTH_14a_0`
  - Lip Size: negative `UH_MTH_08a_0` / positive `UH_MTH_07a_0`
  - Mouth Width: negative `UH_MTH_11a_0` / positive `UH_MTH_17a_0`
  - Overbite / Underbite: negative `UH_MTH_12a_0` / positive `UH_MTH_13a_0`
- `chargen_overrides.hpp` resolves Mouth sliders using the GUIPaperdoll
  `GetMorphSliderScales` tables for ids 0..3. `--hero-morph` now supports 39
  tokens: the 35-token nose spec followed by four mouth weight fields
  (`mouth_height|lip_size|mouth_width|overbite_underbite`). Earlier sections are
  emitted as `-` placeholders when later groups are touched, and 39-token
  parsing still parses the earlier skin/eye/nose fields.
- `dao-game` launch/preview, `dao-chargen-shot` and save `DMORPH1` envelopes
  persist/reload the 39-token spec.

## Verification

- `dao-chargen-shot` with `native/build/menu` produced
  `15_appearance_mouth_group` / `16_appearance_mouth_changed` and logged
  `mouth sliders: height=1.00 lip_size=-1.00 width=1.00 overbite=-1.00`; vision
  check confirmed all four labels/values and an intact face/portrait (mouth area
  partly under the beard, no distortion).
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. New tests: `appearance-mouth-sliders` (rows/values/reset)
  and `test_mouth_hero_morph_spec_parses` (39-token parse/weights).

## Still open

- Jaw/Cheeks group (cheekbone depth/width/height, cheek shallow-full, cheek
  width, brow depth/height, chin height/depth/width, jaw width) and Neck/Ears
  group (ear height/size, neck thickness) remain placeholders.
