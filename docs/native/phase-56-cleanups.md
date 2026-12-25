# Phase 56 — Minor cleanups: origin data, docs, reference policy, milestones

Date: 2026-12-25. Scope: the four small review cleanups.

## 1. English-only doc path

`docs/development.md` had a Portuguese placeholder install path instead of the
English `/path/to/Dragon Age Ultimate Edition`; the example now uses the
English path. No other Portuguese placeholder was found in current docs
(historical archive left as history).

## 2. Origin table read from game data

`native/tools/dao-game.cpp` no longer hardcodes the origin display names,
areas, placeholder templates or `.mop` presets. New module
`native/include/dao/content/origins.hpp` / `native/src/content/origins.cpp`
provides `dao::content::load_origin_choices`:

- reads `background_defaults.gda` (`2da.erf`) for StartArea/TEMPLATE and the
  race/background row, and `background_names.gda` for the localized name strref;
- resolves the name through the shell's talk tables (`Human Noble`,
  `Dalish Elf`, `City Elf`, `Magi`, `Dwarf Noble`, `Dwarf Commoner`), with the
  old English labels only as fallback;
- validates every StartArea against `singleplayer.cif`;
- validates the GDA `default_*.utc` template, then derives and validates the
  visible walking placeholder `player_placeholder_<race>_m.utc` (the
  chargen preload templates have generic `Appearance_Type = 2` and are not
  usable as visible bodies);
- reads the first head preset for `<race>_male` from `chargenmorphcfg.xml`
  instead of hardcoding `HM/EM/DM_CPS_P01.mop`. The native XML parser now also
  accepts the file's UTF-8 BOM.

`dao-game.cpp` keeps only the origin identity seeds (race/background pair),
menu order, and story wiring (intro cut / opening talk / next talk). This also
fixes the previously wrong Dalish Elf and City Elf starting areas:
`bed100ar_forest_clearing` and `bec110ar_players_house` (from
`background_defaults.gda`, both present in `singleplayer.cif`).

Evidence and hashes: `docs/reverse-engineering/phase-56-origin-tables.md`.
Unit tests: `native/tests/origins_tests.cpp` (`origins` ctest case) for GDA row
parsing, row selection, name-strref mapping and XML head-preset/BOM handling.

Validation:

- `cmake --build native/build -j 8`: 103/103 targets, warning-free.
- `ctest --test-dir native/build --output-on-failure`: 46/46 passed.
- `dao-game "$ROOT" --menu native/build/menu/title --activate --pick N --dry-run`
  for N=1..6 prints the expected origin, area, placeholder and `.mop`:
  Human Noble / `bhn100ar_castle_cousland` / `player_placeholder_human_m` /
  `HM_CPS_P01.mop`; Dalish Elf / `bed100ar_forest_clearing` /
  `player_placeholder_elf_m` / `EM_CPS_P01.mop`; City Elf /
  `bec110ar_players_house` / `player_placeholder_elf_m` / `EM_CPS_P01.mop`;
  Magi / `bhm500ar_tower_harrowing` / `player_placeholder_human_m` /
  `HM_CPS_P01.mop`; Dwarf Noble / `bdn120ar_royal_palace` /
  `player_placeholder_dwarf_m` / `DM_CPS_P01.mop`; Dwarf Commoner /
  `bdc200ar_slums` / `player_placeholder_dwarf_m` / `DM_CPS_P01.mop`.
- Both corrected areas load and render offscreen with their placeholder:
  `bed100ar_forest_clearing` (12 creatures, 4 bound, 39,751 vertices) and
  `bec110ar_players_house` (4 creatures, 4 bound, 36,907 vertices).

## 3. Reference render policy

`native/tests/data/plc_dwarfcrown_256.bmp` (a 256×256 frame rendered from game
assets) is removed from version control. Policy recorded in
`docs/development.md` "Repository principles":

- no reference frames or binary-derived test fixtures are committed;
- verification references are local artifacts under `native/build/scratch/`
  (gitignored), or any path passed to `--reference`;
- `native/tools/render_scene.py` now has `--write-reference` to capture the
  local baseline once and otherwise compares against it; the default reference
  path is `native/build/scratch/plc_dwarfcrown_256.bmp`;
- `docs/images/` showcase renders produced by our native renderer remain
  allowed as explanatory documentation screenshots, not data sources.

Verified with the real installation: `render_scene.py "$ROOT" --write-reference`
wrote 262,282 bytes and the following compare run printed `match`
(256x256, 262,282 bytes). `docs/native/phase-19-first-scene.md` and the
development command list were updated accordingly.

## 4. Milestone git tags

Annotated local tags were added for historical milestones; see
`docs/milestones.md`. No push is performed from the workspace.

## Tests

- Native: 46/46 ctest (new `origins` test).
- Python oracle: `.venv/bin/pytest -q` stays green (485 passed, 17 skipped).
- Ruff: clean after the script/doc changes.
