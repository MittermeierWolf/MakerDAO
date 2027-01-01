# Phase 154 — Skin Tone now tints the head/face as well as the body

## Symptom

Changing the Skin Tone slider in the Appearance Skin group recoloured exposed
body skin but left the face/head at the preset's skin tone (visible in the
full-body preview and the circular portrait).

## Cause

The body uses `HeadMorph::skin_tint` (the `t1_skn_*` palette id, read at
`.tnt` field 14006) as its batch tint in `player.cpp`/`actors.hpp`. The head's
`Face.mat` path instead bakes the `mml_vTintMaskColours` palette
(`bake_morph_face_texture`) and takes the skin-channel colour from slot 8.
Chair presets (`HF_CPS_P01.mop`, `HM_CPS_P01.mop`) store the preset's skin
colour in slot 8 (`[0.83, 0.78, 0.78]` from `t1_skn_001`), so
`apply_head_morph_overrides` updating only `morph.skin_tint` changed the body
tint but left `tint_mask_colours[8]` at the preset colour.

## Fix

In `apply_head_morph_overrides`, when `override_skin_tone` is set, the
selected skin palette is also read with `read_tint(manager, tint, 14006, ...)`
and copied into `morph.tint_mask_colours[8]`, with
`has_tint_mask_colours = true`. Both the walking body's
`bake_morph_face_texture` and the cutscene `ActorBody::finalize` palette bake
consume that slot, so the face now follows the same palette as the body.

## Verification

- Clean build; `ctest` 56/56 passed; `pytest` 528 passed / 20 skipped.
- `dao-chargen-shot` now captures an isolated Skin Tone change before the other
  skin edits:
  - `08_appearance_skin_group.bmp` (all Preset)
  - `09_appearance_skin_tone.bmp` (Skin Tone 6 only)
  - `10_appearance_skin_changed.bmp` (complexion 5, tone 6, tattoo 8, color 14,
    intensity 1.00)
- Pixel diff between `08` and `09`: 2,614 strong-difference pixels in the
  circular portrait region and 905 in the left-preview head crop; vision check
  confirms the face/head is now dark brown matching the changed body skin and
  the circular portrait, while Skin Tone displays 6.
