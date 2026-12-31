# Phase 137 — Chargen identity and head-preset carry into the new game

## What changed

- `chargenmorphcfg.xml` is now loaded by `dao::content::load_chargen_data` into
  `ChargenData::head_presets` (`ChargenHeadPresetSet`, one per `<heads>` section:
  `human_male`, `human_female`, `dwarf_male`, `dwarf_female`, `elf_male`,
  `elf_female`; 9 presets each in the shipped data, e.g. `HM_CPS_P01.mop` .. `HM_PCC_B01.mop`).
  `ChargenData::head_presets_for(race_id, gender_id)` returns the selected race/gender
  list.
- Appearance screen **Preset** is now functional: the selector shows `Preset N` and
  cycles the race/gender head presets with the left/right selector arrows, mouse clicks
  in the arrow hit zones, and Left/Right keys. Up/Down move through the appearance
  group list; non-Preset groups still display the placeholder dash (customisation
  sliders are a later phase). Changing race or gender resets the preset index to the
  first preset for the new race/gender.
- `ChargenSelection::morph` carries the selected head-preset resource name out of the
  character creator. `launch_from_chargen` passes it to the viewer as `--player-morph`
  (replacing the previous always-male origin seed preset), so the character spawned on
  Play uses the chosen preset and the correct gender section.
- The new-game launch now passes the chargen identity to the viewer:
  `--hero-gender male|female`, `--hero-race human|elf|dwarf`,
  `--hero-class warrior|rogue|mage`, and the new `--hero-name <name>`. This:
  - sets the `gen00pt_class_race_gend` computed plot flags correctly for dialogue
    conditions (previously class always defaulted to warrior),
  - makes `InteractiveContext::hero_class` correct for the HUD resource pool/mana bar
    and for save snapshots (`class_id` 1/2/3),
  - makes `dao-area-view` use `--hero-name` as `current_character_name` when starting a
    fresh game (no loaded save), so the HUD/save menu/save metadata show the chosen
    name instead of the `HeroN` folder slug.
  `dao-game` clears/restores these identity variables on the old origin-picker path
  and when returning to the main menu.
- New `ViewerOptions::hero_name` (`--hero-name <text>`) in `viewer/options.*`; the
  viewer-only `--hero-gender/--hero-race/--hero-class` flags already existed.
- New `--hero-background <0..5>` (from `selection.background_id`) threads the selected
  origin id into `SaveSnapshotInput` so a fresh save's `.met` metadata stores the real
  background (`metadata.background`) instead of the hardcoded Human Noble `5`.

## Verification

- `cmake --build native/build` clean.
- `ctest --test-dir native/build --output-on-failure`: 55/55 passed (the
  `chargen-menu` test now covers preset cycling, keyboard/arrow input, race/gender
  reset, count differences and `ChargenSelection::morph`).
- `.venv/bin/pytest -q`: 524 passed / 20 skipped.
- `native/build/dao-chargen-shot <root> ...` printed:
  `head presets race 1 gender 1: 9 (DM_CPS_P01.mop)` ... `race 3 gender 2: 9
  (HF_CPS_P01.mop)`, `preset 1/9: HM_CPS_P01.mop`, `preset after right: 2/9
  HM_CPS_P02.mop`, wrote `03_appearance_preset2.bmp`, and the final selection carried
  through the flow.
- Headless `dao-area-view "$DAO_ROOT" --area bhn100ar_castle_cousland --player
  player_placeholder_human_f --player-morph HF_CPS_P02.mop --hero-gender female
  --hero-race human --hero-class rogue --hero-name "Aedan Cousland" --offscreen ...
  --frames 1` accepted all new flags and loaded the female placeholder + female
  preset (`player player_placeholder_human_f meshes 8 ...`).

## Remaining gaps / next steps

- Attributes, learned skills/talents, difficulty and background are still not written
  into the runtime character stats/script VM; only identity + head preset are wired.
- Slider-group customisation (Skin, Hair, Eyes, Nose, Mouth, Jaw / Cheeks, Neck / Ears,
  Portrait, Voice) and the 3D preview/portrait remain placeholders; Preset only cycles
  the shipped `.mop` head presets.
- The origin header row value for Background and the description behaviour were kept
  from phase 136; no further description changes here.
