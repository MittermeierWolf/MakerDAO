# Reverse-engineering — Skin group catalogues, makeup palette fields, tattoo lists (phase 153)

Sources: `chargenmorphcfg.xml` (16017 bytes, sha256
`f8c97983502ee447a7c293e839fb22a418a0c63e8391bca9e711e0dd5482c541`),
`face.mat.xml` (24388 bytes, resolved from `packages/core/textures`/data),
shipped `.tnt` palettes, and DAODecomp commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`
(`src/GUI/GUIPaperdoll.cpp`: exporters/setters 1922, 2123, 2150, 2205, 2216,
2330, 2348, 2432–2505, BuildTattooList 2252–2315, BuildSliderEntries 3270–3450,
init 2800–2825).

## Skin-group XML catalogues

- `skins` (skinComplexions): 6 face diffuse names `uh_hed_fema_0d`,
  `uh_hed_elfa_0d`, `uh_hed_kida_0d`, `uh_hed_masa_0d`, `uh_hed_dwfa_0d`,
  `uh_hed_quna_0d`. `SetSkinComplexion` sets FaceM1 `mml_tDiffuse` to the name
  and `mml_tNormalMap` to a copy with the last character changed to `n`.
- `skin_colors` (skinTones): 7 `t1_skn_*`; `SetSkinTone` puts the chosen id in
  `names2[0]`; tint colour lives in `.tnt` field 14006.
- `eyes_makeup_colors` (31, first entry empty), `blush_makeup_colors` (25, first
  empty), `lip_makeup_colors` (25, first empty): color palette `.tnt` ids; the
  empty first entry disables the layer.
- `tattoo_colors`: 15 `T1_TAT_*` palettes (color at `.tnt` field 14000);
  `tattoos`: 9 generic masks `uh_tat_*` used only as fallback when the
  race/background hardcoded list is empty.
- `face.mat.xml` comment (lines 77–83) defines `mml_vTintMaskColours` as a
  10 x Vector4fArray: vectors 0/1 hold per-channel diffuse/specular opacities
  (components 0..3), vectors 2/3 = lip color/spec, 4/5 = eye shadow color/spec,
  6/7 = blush color/spec, 8/9 = skin color/spec. Published `.tnt` palette fields
  observed:
  - lip palette (e.g. `t1_mul_pi2`): colour at 14000
    `[0.94, 0.46, 0.51, 1]`;
  - eye shadow palette (e.g. `t1_mue_bl1`): colour at 14001
    `[0.15, 0.58, 0.85, 1]`;
  - blush palette (e.g. `t1_mub_ro2`): colour at 14002
    `[0.80, 0.42, 0.45, 1]`;
  - skin tone palette (e.g. `t1_skn_001`): 14006 `[0.83, 0.78, 0.78, 1]`;
  - hair/eyebrow/tattoo/eye palettes: colour at 14000.
  `HF_CPS_P01.mop` preset FaceM1 scalar entries `mml_vTintMaskColours` index
  0/1/2 = 0.85/0.55/0.84 hold the preset lip/eye-shadow/blush opacities; vector
  entries index 2/4/6/8 hold lip/eye/blush/skin colors.

## Slider ranges and conditions (BuildSliderEntries)

- 44 Skin Complexion: 0..skinComplexions.size-1 (all).
- 45 Skin Tone: 0..skinTones.size-1 (all).
- Female only: 46 Blush Color (0..blushColors-1), 47 Blush Intensity (0..1),
  8 Eye Shadow Color (0..eyeShadowColors-1), 9 Eye Shadow Intensity (0..1),
  48 Lip Color (0..lipColors-1), 49 Lip Intensity (0..1).
- 34 Tattoo (0..tattooList.size-1), 35 Tattoo Color
  (0..tattooColors.size-1), 36 Tattoo Intensity (0.4..1.0) (all).
- Tattoos are stored as `mml_tTattooMask` texture + `mml_vTattooParameters`
  (5 x Vector4f). `SetTattoo` zeros the previous channel, sets the mask and
  writes the current intensity to the new entry's channel 0..3; `SetTattooColor`
  writes the same palette into `names2[6..9]`; init sets vectors 1..4 to all
  ones.

## BuildTattooList (2252–2315)

First entry always `("", 0)`. Race/background lists:
- race 3 (human) or race 2 with background != 1: `UH_PCT_H01_0T` channels 0..3,
  `UH_PCT_H02_0T` channels 0..3;
- race 2 with background 1 or 6: `UH_TAT_ED1_0T` channels 2,3,0,1; `ED2`, `ED3`,
  `ED4` channels 0..3;
- race 1 (dwarf): background 5 or 6 `UH_PCT_DN1_0T` channels 0..3; background 2
  or 6 `UH_PMT_001_0T` channel 3 then `UH_PCT_DC1_0T` channels 0..3;
- if only the empty entry remained: XML `tattoos` x channels 0..3.

The port composites tattoos by blending the masked channels toward the palette
colour (`apply_tattoo_layer`); the retail `Face.mat` shader uses the mask with
`mml_vTattooParameters` and per-channel colour/lighting detail, so residual
visual differences are possible and recorded as a gap.
