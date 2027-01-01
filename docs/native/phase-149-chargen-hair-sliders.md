# Phase 149 — Hair group sliders with live preview

## What changed

- `ChargenData` now parses the remaining chargen-morph catalogue sections from
  `chargenmorphcfg.xml` alongside head presets:
  - `hairs` per race/gender (`hair_presets`: 16 entries human/dwarf/elf male,
    17 female; first entry is the bald `*_blda_0` mesh),
  - `beards` (`beard_presets`: human_male and dwarf_male, 7 entries with index 0
    as empty = no beard),
  - flat colour lists `hair_colors` (9), `brow_stubble_colors` (9),
    `skin_colors` (7), `eyes_colors` (11).
- `viewer/appearance.hpp` adds `HeadMorphOverrides` and
  `apply_head_morph_overrides(manager, overrides, morph)`:
  - replaces the morph's `_har_` mesh slot with the chosen hair mesh;
  - replaces or removes the `_brd_` beard mesh slot (empty XML name = none);
  - overrides `hair_tint` (and facial-hair colour) from the Hair / Beard Color
    tint palette;
  - overrides facial-hair colour from the Eyebrow Color tint palette;
  - sets eyebrow shape weights row 0 from the Eyebrows slider (-1 clears,
    0..3 select one channel) and stubble weights row 1 bits from Stubble (0..15).
- `viewer::build_player_body` accepts an optional `HeadMorphOverrides*` applied
  over the `.mop` preset; existing callers default to unchanged behaviour.
- Appearance group 2 ("Hair") now renders real sliders built from the shipped
  lists and DAODecomp conditions:
  - Hair (0..hair count-1)
  - Beard (male when `beard_presets` exists; 0..count-1, 0 = none)
  - Hair / Beard Color (male with beards) or Hair Color
  - Eyebrows (-1..3)
  - Stubble (0..15, male non-elf)
  - Eyebrow Color (0..brow_stubble_colors count-1)
  Values start as "Preset" (sentinel -2 keeps the preset's own morph data) and
  become explicit once clicked; changing preset/race/gender clears the overrides.
  `ChargenSelection::hair_sliders` exports the six choices; new public
  `appearance_hair_sliders()` getter backs tests and the preview host.
- `dao-game` and `dao-chargen-shot` include all six hair-slider values in the
  cached preview key and build `HeadMorphOverrides` from the selected race/gender
  catalogues, passing them to `build_player_body`. Portrait rendering now also
  treats material names containing `_brd_` as head materials so beard meshes show
  in the circular portrait, not just the full-body preview.
- `dao-chargen-shot` exercises the Hair group and captures `06_appearance_hair_group`
  and `07_appearance_hair_changed`.
- New `chargen-menu/appearance-hair-sliders` test verifies the six-default sentinel
  state, every male slider click, female row layout (no Beard/Stubble), and preset
  cycle reset.

## Verification

- Clean build; `ctest --test-dir native/build` 55/55 passed; `.venv/bin/pytest -q`
  528 passed / 20 skipped; `parity.py --only script_run` 253/253 PASS.
- Real-install `dao-chargen-shot` (~2.6 s) logs
  `hair sliders: hair=15 beard=5 color=0 eyebrows=-2 stubble=-2 brow_color=-2`.
- Vision checks:
  - `06_appearance_hair_group.png`: six Hair sliders labelled Hair, Beard,
    Hair / Beard Color, Eyebrows, Stubble, Eyebrow Color above the portrait,
    values `Preset`, no overlap.
  - `07_appearance_hair_changed.png`: left preview and circular portrait both show
    the selected long white/grey hair, full beard, and Hair / Beard Color 0 (white)
    tint; values updated to 15 / 5 / 0 and layout remains clean.

## Facts used (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23` + XML/TLK)

- `GUI::GUIPaperdoll::BuildSliderEntries` (lines 3350–3455): Hair slider id 41
  (`hairs[race]`, range 0..count-1); Beard id 42 (male, `beards[race]`, range
  0..count-1, index 0 empty); Hair Color id 43 (`hair_colors`, label 0x5b7b2 when
  beards exist else 0x5b7b3); Eyebrows id 37 (-1..3, `SetEyebrowWeight` sets
  `g_vFacialHairWeights` channel); Stubble id 38 (0..15, male non-elf, sets
  `g_vFacialHairWeights` channels 4..7 from bits); Eyebrow Color id 39
  (`brow_stubble_colors`, label 0x5b7b6 male non-elf else 0x5b7b7).
- TLK labels: Hair 0x5b7b0, Beard 0x5b7b1, Hair / Beard Color 0x5b7b2,
  Hair Color 0x5b7b3, Eyebrows 0x5b7b4, Stubble 0x5b7b5, Eyebrow / Stubble Color
  0x5b7b6, Eyebrow Color 0x5b7b7.
- `chargenmorphcfg.xml` (16017 bytes, sha256
  `f8c97983502ee447a7c293e839fb22a418a0c63e8391bca9e711e0dd5482c541`, resolved from
  `packages/core/data/misc.erf`): human_male hairs 16, human_female 17, etc.;
  beards only human_male/dwarf_male (7 each, first empty); hair_colors 9;
  brow_stubble_colors 9; skin_colors 7; eyes_colors 11.
- Presets (`.mop` in `packages/core/data/chargen.rim`): mesh names list 23000 has
  six slots (head, ears, hair index 2, beard index 3..4, lashes 5), texture list
  23001 carries `t1_skn_*`, `t3_eye_*`, `t3_har_*`, makeup and `t1_stb_*` names;
  e.g. `HM_CPS_P01.mop` hair `hm_har_hb4a_0`.

## Still open

- Hair/beard/tint/stubble edits currently drive the creator preview only; the
  launch to the in-game player body and the save (`AppearanceMorphName`) still use
  the selected preset `.mop`, and a save/reload does not yet reproduce custom hair
  or beard choices.
- Other non-Preset groups (Skin, Eyes, Nose, Mouth, Jaw/Cheeks, Neck/Ears) remain
  blank placeholders; facial-shape morph sliders need the morph engine.
- Provisional portrait backdrop palette, non-animated expression, and combat
  scaling from `difficulty.gda` remain later work.
