# Phase 139 — Chargen attributes and abilities enter the script runtime

## What changed

- `ChargenSelection` now also carries:
  - `attribute_total[1..6]`: final attribute totals (base 10 + race adjustments +
    class adjustments + points spent in the Attributes screen), matching the values
    displayed by the creator;
  - `abilities`: every starting ability id (hidden roots 4001/4002, race ability
    ids, class `StartingAbility1/2`) plus all purchased skill/talent/spell ids
    (`learned_abilities` remains the purchased-only list).
- `dao-game`'s chargen launch builds the new runtime arguments:
  - `--hero-property <id>=<total>` for attributes 1..6, and
  - `--hero-ability <id>` for each ability in `selection.abilities`;
  these travel alongside `--hero-gender/--hero-race/--hero-class/--hero-name/
  --hero-background` through the `launch_command` dry-run/real invoke path and are
  cleared on the old origin-picker, load-save and menu-return paths.
- `ViewerOptions` parses repeated `--hero-property <id>=<float>` and
  `--hero-ability <id>` into `hero_properties` and `hero_abilities`. `dao-area-view`
  seeds `GameState::hero_properties` / `GameState::hero_abilities` and logs
  `script: hero profile N properties, M abilities`.
- Runtime script VM (`native/src/content/script_vm.cpp`) now implements:
  - `GetCreatureProperty(hero, id [, valueType])` (738): returns the hero's stored
    attribute total for the requested `properties.gda` id (float, 0 when absent or
    target is not the controlled hero);
  - `SetCreatureProperty(hero, id, value [, valueType])` (740): updates the hero map;
  - `HasAbility(hero, id)` (252): true when the id is in `hero_abilities`;
  - `AddAbility(hero, id [, notify])` (253) and `RemoveAbility(hero, id)` (254):
    maintain the hero ability set. Non-hero targets are ignored for mutation and
    read false/0.
  The Python oracle (`src/dao_port/script_vm.py`) mirrors the same `GameState`
  fields and routine semantics. While re-running `script_run` parity, missing
  Python stubs for native-supported routines in `immortals.ncs`, `pc_immortal.ncs`,
  `showeffects.ncs`, `zz_clearfx.ncs`, `zz_clearvfx.ncs` (IsImmortal 219, IsPlot
  217, GetPackageAi 318, GetEffects 712, RemoveEffectsByParameters 593,
  RemoveAllEffects 594, RemoveEffect 598, TakeScreenshot 599,
  UnlockAchievementByID 616, GetHasAchievementByID 603, SetCreatureGoreLevel 720,
  SetPlotGiver 751) were added to the oracle so the VM parity check is clean.

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed
  (new `hero_properties_and_abilities` test in `script-vm`; `chargen-menu` now checks
  core selection totals and starting+purchased ability list).
- `.venv/bin/pytest -q` 525 passed / 20 skipped (new
  `test_hero_properties_and_abilities_from_chargen`).
- `native/tools/parity.py --root "$DAO_ROOT" --native-dir native/build --only
  script_run` → `oracle=253 native=253 matched=253 mismatched=0` (PASS).
- Headless `dao-area-view` with six `--hero-property` and four `--hero-ability`
  flags logs `script: hero profile 6 properties, 4 abilities`, loads the female
  placeholder + `HF_CPS_P02.mop`, and writes the still.

## Gaps / next

- Difficulty selection is still not wired into any runtime difficulty state (the
  viewer has no difficulty system yet).
- Save persistence of the chargen attribute/ability profile is not implemented:
  saving/reloading through the port does not yet restore these `GameState` maps.
- `GetCreatureAttribute` (248) and stats for non-hero creatures remain unpopulated.
- Appearance slider groups (skin/hair/eyes/...), voice and the 3D/portrait preview
  remain placeholders.
