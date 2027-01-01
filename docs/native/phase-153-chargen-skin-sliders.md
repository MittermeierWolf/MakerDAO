# Phase 153 — Skin group sliders (complexion, tone, makeup, tattoo)

## What changed

- `ChargenData` parses the remaining Skin-group `chargenmorphcfg.xml` catalogues:
  `skins` (6 skin-complexion face textures), `eyes_makeup_colors` (31),
  `blush_makeup_colors` (25), `lip_makeup_colors` (25), `tattoo_colors` (15),
  `tattoos` (9), plus the existing `skin_colors` (7 skin tones).
- Added `ChargenData::tattoos_for(race_id, background_id)` following DAODecomp
  `GUIPaperdoll::BuildTattooList`:
  - starts with the empty "no tattoo" entry;
  - human (3) or elf (2) with background != 1: `UH_PCT_H01_0T` / `UH_PCT_H02_0T`
    channels 0..3;
  - elf with background 1/6: `UH_TAT_ED1..ED4_0T` channels 0..3;
  - dwarf (1): background 5/6 `UH_PCT_DN1_0T` channels 0..3; background 2/6
    `UH_PMT_001_0T` channel 3 plus `UH_PCT_DC1_0T` channels 0..3;
  - otherwise falls back to the XML `tattoos` list x 4 channels.
- `HeadMorph`/`FaceShadeInputs` now carry `tattoo_mask`, `tattoo_weights[4]`,
  `tattoo_colour`, `has_tattoo`; the `.mop`/`.mor` parser reads
  `mml_tTattooMask` and `mml_vTattooParameters` (both flattened scalar/vector
  and per-node vector forms).
- `HeadMorphOverrides` gains Skin-group fields and `apply_head_morph_overrides`
  applies:
  - Skin Complexion: face diffuse = selected `skins[idx]`; face normal copy with
    last character changed to `n`;
  - Skin Tone: `skin_tint` = selected `skin_colors[idx]`;
  - Lip / Eye Shadow / Blush Color: palette colour from `.tnt` fields 14000 /
    14001 / 14002 into `tint_mask_colours` slots 2 / 4 / 6; an empty palette
    disables that layer (opacity 0);
  - Lip / Eye Shadow / Blush Intensity: opacity components of
    `tint_mask_colours[0]` (components 0 / 1 / 2), matching DAODecomp
    `SetLipIntensity`/`SetEyeShadowIntensity`/`SetBlushIntensity`;
  - Tattoo: mask + selected channel weight into `tattoo_weights`; Tattoo Color
    from `T1_TAT_*` field 14000; Tattoo Intensity (0.4..1.0) updates the active
    channel weight.
- Face rendering composites the tattoo mask layer (`apply_tattoo_layer` called
  from `bake_morph_face_texture` and mirrored in `ActorBody::finalize`) by
  blending the masked channels toward the tattoo palette colour.
- Appearance group 1 ("Skin") now renders real sliders:
  - all characters: Skin Complexion, Skin Tone;
  - female: Blush Color, Blush Intensity, Eye Shadow Color, Eye Shadow
    Intensity, Lip Color, Lip Intensity (six rows);
  - all: Tattoo, Tattoo Color, Tattoo Intensity.
  Colors/complexion/tattoo start as "Preset" (-2); intensities start untouched
  (-1.0), show `Preset`, and are quantized to 0.01. `ChargenSelection::skin`
  exports `ChargenSkinSettings`; `appearance_skin_settings()` backs tests and
  the preview hosts; preset/race/gender/background changes reset them.
- New `native/tools/chargen_overrides.hpp` centralises resolving all Hair/Skin
  slider choices against the catalogues into `HeadMorphOverrides` and
  serialising the `--hero-morph` spec. The spec accepts either the original 6
  hair tokens or 18 tokens (6 hair + 12 skin). `dao-game` and `dao-chargen-shot`
  use the helper for the preview and cache key; `dao-game` puts the full spec on
  the viewer launch line, so the in-game gameplay body and cutscene PLAYER body
  receive Skin overrides as well. `dao-area-view` logs the skin fields in
  `player morph overrides: ...`.

## Verification

- Clean build; `ctest --test-dir native/build` 56/56 passed; `.venv/bin/pytest -q`
  528 passed / 20 skipped.
- `chargen-menu/appearance-skin-sliders` test covers male row set and clicks,
  female 11-row set with makeup clicks, values, and preset-cycle reset.
  `viewer-options` now parses an 18-token spec and rejects out-of-range
  intensities.
- Real-install `dao-chargen-shot`:
  - `skin sliders: complexion=5 tone=6 tattoo=8 tattoo_color=14 tattoo_intensity=1.00`;
  - `08_appearance_skin_group.bmp`: five clean male rows (Skin Complexion,
    Skin Tone, Tattoo, Tattoo Color, Tattoo Intensity), all `Preset`;
  - `09_appearance_skin_changed.bmp`: values `5, 6, 8, 14, 1.00`; left preview and
    circular portrait both show changed complexion, warmer skin tone, and clear
    pink/magenta tattoo markings.
- Headless `dao-area-view ... --hero-morph
  '-|-|-|-|-2|-2|uh_hed_fema_0d|t1_skn_001|t1_mub_ro2|0.8|t1_mue_bl1|0.9|
  t1_mul_pi2|1.0|-|-|-|-'` logs the skin overrides and builds the player body.

## Still open

- Tattoo alpha compositing is an independent layer blend toward the palette
  colour; retail `Face.mat` shader detail/normal masking and per-channel tattoo
  colour pairings may differ slightly.
- Save persistence (`SavegamePlayerMorph = 16950`, documented in phase150) still
  does not store custom chargen skin/hair/makeup/tattoo changes; a relaunch from
  a saved character uses the selected `.mop` preset.
- Remaining non-Preset groups: Eyes (eye color belongs there), Nose, Mouth,
  Jaw/Cheeks, Neck/Ears (facial-shape morph target weights), plus provisional
  portrait backdrop palette and difficulty combat scaling.
