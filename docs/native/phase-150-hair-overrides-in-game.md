# Phase 150 — Hair-group overrides carried into the new-game run

## What changed

- `ViewerOptions` adds `HeadMorphOverrides hero_morph` parsed from
  `--hero-morph hair|beard|hairtint|browtint|eyebrows|stubble`:
  - `-` means untouched for each slot, `none` in the beard slot removes the
    beard mesh, `-2`/`-` mean untouched for eyebrows/stubble;
  - eyebrows validated -1..3, stubble -2 or 0..15; malformed specs return
    `dao-area-view: --hero-morph expects hair|beard|hairtint|browtint|eyebrows|stubble`.
- `dao-game`'s chargen launch resolves the selected `ChargenSelection::hair_sliders`
  indices against the loaded `ChargenData` catalogues into the six-token spec
  (hair mesh name, beard mesh name or `none`/`-`, hair tint, brow tint,
  eyebrows, stubble), adds `--hero-morph` to the viewer command line, and clears
  the launch variable at the same non-chargen reset sites as the other hero flags.
- `PlayerSetupState` gains `const HeadMorphOverrides* morph_overrides` and
  `setup_player_body` passes it to `build_player_body`, so the in-game gameplay
  body (and the party HUD portrait rendered from that same body) applies the
  selected hair/beard/tint/eyebrow/stubble overrides over the chosen `.mop` preset.
- `dao-area-view` logs active overrides:
  `player morph overrides: hair=<mesh> beard=<mesh> hair_tint=<tint> brow_tint=<tint>
  eyebrows=<n> stubble=<n>`.

## Verification

- Clean build; `ctest --test-dir native/build` 55/55 passed; `.venv/bin/pytest -q`
  528 passed / 20 skipped.
- Headless `dao-area-view --area bhn100ar_castle_cousland --player
  player_placeholder_human_m --player-morph HM_CPS_P01.mop --hero-morph
  'hm_har_hb1a_0|hm_brd_b5a_0|t3_har_wht|t1_stb_wht|0|15'` logs
  `player morph overrides: hair=hm_har_hb1a_0 beard=hm_brd_b5a_0
  hair_tint=t3_har_wht brow_tint=t1_stb_wht eyebrows=0 stubble=15` and builds the
  player body with 9 meshes / 13518 vertices versus 8 meshes / 12887 vertices
  without the overrides (the extra beard mesh is present).

## Save-persistence facts gathered for the next step

The sampled retail save (`Slot_2/savegame.das`) stores the generated character
morph inline in the player-character struct field `SavegamePlayerMorph = 16950`
(uint8 blob, 53,270 bytes): a GFF4 file with type `MORP`, version `V0.1`, top
fields `2 = "Head_Morph"`, `23000` = 6 mesh names, `23001` = 12 texture/tint
names, and `23002` = 42 morph-node structs (`cheek_left`, `tongue1`, `FaceM1` with
texture/vector/float parameter arrays, etc.). Our save model currently leaves
16950 unparsed and fresh saves do not yet emit it, so reloading a port save does
not yet recreate custom hair/beard choices; storing the embedded MORP is the
follow-up.

## Still open

- In-session launch applies Hair-group overrides to the in-game body; saving and
  reloading still uses only the preset `.mop` (no `SavegamePlayerMorph` 16950
  parse/write yet).
- Consider applying the same override spec to cutscene/dialogue player role
  bodies when those use a separate body assembly path.
- Non-Preset Skin/Eyes/Nose/Mouth/Jaw/Neck groups, combat difficulty scaling, and
  the provisional portrait backdrop palette remain open.
