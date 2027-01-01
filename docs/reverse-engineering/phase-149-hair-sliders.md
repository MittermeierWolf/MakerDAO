# Reverse-engineering — Appearance Hair group catalogue and sliders (phase 149)

Sources: `chargenmorphcfg.xml` (resolved from `packages/core/data/misc.erf`, 16017
bytes, sha256 `f8c97983502ee447a7c293e839fb22a418a0c63e8391bca9e711e0dd5482c541`),
TLK core strrefs, and DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`
(`src/GUI/GUIPaperdoll.cpp` BuildSliderEntries 3273–3455 and setters 2360–2445,
`src/GUI/GUICharGen.cpp` 1694–1725 / 1903–1912).

- XML sections used by the creator:
  - `heads`: 6 race/gender sections (head preset `.mop` names).
  - `hairs`: human_male 16, human_female 17, dwarf_male 16, dwarf_female 17,
    elf_male 16, elf_female 17; first entry is `<race><gender>_har_blda_0` (bald).
  - `beards`: only human_male and dwarf_male, 7 entries each; index 0 has empty
    `name` meaning "no beard".
  - `hair_colors` 9 (`t3_har_*`), `brow_stubble_colors` 9 (`t1_stb_*`),
    `skin_colors` 7 (`t1_skn_*`), `eyes_colors` 11 (`t3_eye_*`), plus makeup and
    tattoo lists.
- Slider ids/ranges built by GUIPaperdoll: 41 Hair (0..hairs count-1),
  42 Beard (male, 0..beards count-1), 43 Hair Color / Hair & Beard Color
  (0..hair_colors count-1), 37 Eyebrows (-1..3), 38 Stubble (male non-elf note in
  code: `GetRacialType() != 2`, 0..15, bitmask into g_vFacialHairWeights channels
  4..7), 39 Eyebrow / Eyebrow & Stubble Color (0..brow_stubble count-1).
- TLK labels: 0x5b7b0 Hair, 0x5b7b1 Beard, 0x5b7b2 Hair / Beard Color, 0x5b7b3
  Hair Color, 0x5b7b4 Eyebrows, 0x5b7b5 Stubble, 0x5b7b6 Eyebrow / Stubble Color,
  0x5b7b7 Eyebrow Color.
- MOP preset fields: label 23000 list of mesh resources in fixed slots
  [head, ears, hair, beard1, beard2, lashes] (e.g. HM_CPS_P01: `HM_UHM_BASa_0`,
  `hm_uem_basa_0`, `hm_har_hb4a_0`, empty, empty, `hm_ulm_basa_0`); label 23001
  list of texture names (skin `t1_skn_*`, eyes `t3_eye_*`, hair `t3_har_*`, eye
  makeup, blush, lip, `t1_stb_*`). Our `HeadMorphOverrides` replaces the `_har_`
  and `_brd_` mesh slots, sets hair/brow tints, and sets the two facial-hair
  weight rows (eyebrow channel + stubble bitmask).
- `.mop` files resolve ambiguously across 2 containers (chargen.rim wins; tie
  message logged by the resource manager); they are GFF4 `MOP V1.0` 4390 bytes
  for `HF_CPS_P01.mop` / 4870 for `HM_CPS_P01.mop`.
- Limitation recorded: the retail save stores appearance through
  `AppearanceMorphName`/`.mop`; custom per-slider hair/beard data is not yet
  serialized into the port save or applied to the launched in-game body.
