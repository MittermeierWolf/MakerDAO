# Phase 161 — Neck / Ears group sliders (last placeholder appearance group)

## What changed

- New `ChargenNeckSettings { ear_height=-2, ear_size=-2, neck_thickness=-2 }`
  and `ChargenMenu::appearance_neck_settings()`.
- Appearance group 7 (`Neck / Ears`) draws/handles three signed -1..1 (0.05 step)
  rows: Ear Height, Ear Size, Neck Thickness; untouched rows show `Preset`;
  preset cycling/race/gender/background resets clear them.
- `HeadMorphOverrides` gained three neck/ear morph-pair weights;
  `apply_head_morph_overrides` applies them on `UH_UHM_BASa_0`:
  - Ear Height: negative `UH_EAR_01a_0` / positive `UH_EAR_06a_0`
  - Ear Size: negative `UH_EAR_05a_0` / positive `UH_EAR_03a_0`
  - Neck Thickness: negative `UH_NEC_02a_0` / positive `UH_NEC_03a_0`
- `chargen_overrides.hpp` resolves them using the GUIPaperdoll scales for ids
  31..33; Ear Size uses the **unsigned** `SliderWeightFromValue(0x20, ...,
  signed=false)` mapping (`(v+1)*0.5*(lo+hi)-lo`), while Ear Height and Neck
  Thickness use the signed low/high mapping.
- `--hero-morph` now accepts 53 tokens: the 50-token jaw spec plus
  `ear_height|ear_size|neck_thickness`. Placeholder `-` sections let earlier
  groups parse alongside later ones; `dao-game`, preview cache and save
  `DMORPH1` envelopes persist/reload the 53-token spec.
  All ten Appearance groups now have functional controls.

## Verification

- Real-install `dao-chargen-shot` with `native/build/menu` produced
  `19_appearance_neck_group` / `20_appearance_neck_changed` and logged
  `neck/ears sliders: ear_height=1.00 ear_size=-1.00 neck_thickness=1.00`; vision
  check confirmed the three labeled rows/values and an intact face/portrait and
  stocky neck (ears/neck partly occluded by hair/beard/armor).
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. Added `appearance-neck-sliders` and
  `test_neck_hero_morph_spec_parses` (53-token spec/weights).

## Still open

- Save reload of the full 53-token spec into the running game is parsed through
  `parse_hero_morph_spec` (same path as shorter specs); a dedicated full-group
  save round-trip verification would be the next regression check.
- Facial expressions, portrait expression playback and non-player creature
  appearance morph recipes remain separate work.
