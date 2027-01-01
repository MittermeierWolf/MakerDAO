# Phase 158 — Nose-group shape sliders, UI and persistence

## What changed

- New `ChargenNoseSettings { shape=-2, bridge_depth=-2, bridge_width=-2,
  nose_height=-2, nose_depth=-2, tip_width=-2, nose_size=-2, tip_depth=-2,
  nostril_width=-2 }` on `ChargenSelection` plus
  `ChargenMenu::appearance_nose_settings()`.
- Appearance group 4 (`Nose`) now draws and handles nine rows in retail order:
  Nose Shape (0..nose-shape count), Bridge Depth, Bridge Width, Nose Height,
  Nose Depth, Tip Width, Nose Size, Tip Depth, Nostril Width (signed -1..1,
  0.05 steps; `Preset` when untouched). Nose shape count follows race/gender
  (human m6/f4, dwarf 6, elf m5/f6). Preset cycling/race/gender/background
  resets clear the Nose overrides.
- `HeadMorphOverrides` gained nose shape target/weight plus 8 face morph pair
  weights. `apply_head_morph_overrides` applies them:
  - clears every nose-shape target (all 6 race rows) back into `UH_UHM_BASa_0`,
    then applies the selected target weight (shape 0 = no nose shape target);
  - applies each slider pair via `apply_face_pair_slider` (remove old target
    weights, return sum to the face base, set the signed positive/negative
    target weight, matching `ApplySliderValues`):
    - Bridge Depth `UH_NOS_07` negative / `UH_NOS_08` positive
    - Bridge Width `09`/`10`
    - Nose Height `11`/`18`
    - Nose Depth `36`/`35`
    - Tip Width `13`/`15`
    - Nose Size `33`/`34`
    - Tip Depth `38`/`37`
    - Nostril Width `02`/`01`
- `chargen_overrides.hpp` resolves `ChargenNoseSettings` using the GUIPaperdoll
  `GetMorphSliderScales` tables for slider ids 22..29 and the race/gender nose
  shape name/weight table. `--hero-morph` now supports 35 tokens: the existing
  6 hair + 12 skin + 7 eye fields followed by 10 nose fields
  (`nose_shape_name|shape_weight|bridge_depth|bridge_width|nose_height|
  nose_depth|tip_width|nose_size|tip_depth|nostril_width`). Skin/eye sections
  are emitted as `-` placeholders when only later groups are touched; the parser
  accepts 6/18/25/35 and parses all earlier sections for 35-token specs.
- `dao-game` launch, portrait preview and `dao-chargen-shot` pass
  `selection.nose` / `appearance_nose_settings()` into the override resolver;
  save `DMORPH1|preset|spec` envelopes persist the 35-token spec and reload it.

## Verification

- Real-install `dao-chargen-shot` with `native/build/menu` produced
  `13_appearance_nose_group` / `14_appearance_nose_changed` and logged
  `nose sliders: shape=6 bridge_depth=-1.00 bridge_width=1.00 height=0.00
  depth=1.00 tip_width=-1.00 size=1.00 tip_depth=-1.00 nostril=1.00`; vision
  check confirmed the nine rows/labels/values and an intact plausible nose/portrait
  with the extreme settings.
- Headless save reload of `DMORPH1|HM_CPS_P03.mop|<35-token nose spec>` logged
  `save morph: preset HM_CPS_P03.mop, overrides ...` and applied 32 weights to
  the head (`applied=21`, up from 18 base preset, max delta 0.26194).
- Clean build; `ctest --test-dir native/build` 56/56; new tests
  `appearance-nose-sliders` (rows, values, preset reset) and
  `test_nose_hero_morph_spec_parses` (35-token parse, weight ranges, `none` shape).
  `.venv/bin/pytest -q` remains 529 passed / 20 skipped.

## Still open

- Mouth (4 sliders + Overbite/Underbite), Jaw/Cheeks (11 sliders? cheek/brow/
  chin/jaw) and Neck/Ears (3 sliders) groups remain placeholders; same
  morph-weight override tables/scales pattern now established.
