# Phase 147 — Retail-nested ability lists and save patch updates for stats/lists

## What changed

- Fresh-save writer now stores the three ability lists (`SavegameSpellList` 16305,
  `SavegameTalentList` 16306, `SavegameSkillList` 16307) inside
  `SavegameCreatureStats` (16209), matching the retail layout sampled in phase141;
  the player-character template no longer carries duplicate list fields.
  The parser keeps reading the stats struct first and falls back to the
  player-character root for older port-written saves.
- Both writers continue to parse/emit nested lists for followers/creatures with
  empty ability lists (templates share `SavegameCreatureStats`).
- Native and Python `patch_save_bytes` now update player stats and ability lists
  when they differ from the parsed base save:
  - property list rewritten as a `SavegameCreatureStats` list block using
    index/base/modifier/current(has_current?current:base+modifier)/regen/comregen
    (C++ `PatchContext::write_stat_list`, Python `write_structured_list`);
  - spell/talent/skill lists rewritten only when changed via the new scalar-list
    block writer (C++ `write_int_list`, Python `write_int_list`), choosing the
    stats struct when present else the player-character root.
- C++ creature-list patching now writes `0xFFFFFFFF` for every non-struct list
  field in nested structs (fixes the earlier nested-ability-list follower patch
  failure).
- Save goldens updated for the nested template change (fresh save stays 2548 bytes;
  follower save grows +12 bytes to 2750 because its stats struct gains the three
  list pointers; journal/group saves unchanged in size; all hashes refreshed).
  `compare_savegame` on the sampled Aedan save remains 1239/1239 lines and
  byte-identical patch.
- Tests: Python `test_player_portrait_round_trip` now also verifies nested stats
  and ability list patching; native adds
  `test_player_stats_and_abilities_patch_update` (unchanged base self-patch,
  rewritten stats + lists, reparse equality, patched self-patch equality).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed;
  `.venv/bin/pytest -q` 527 passed / 20 skipped.
- `PYTHONPATH=src .venv/bin/python native/tools/compare_savegame.py
  native/build/scratch/portable_test/Characters/Aedan/Saves/Slot_2/savegame.das`:
  `oracle=1239 native=1239 matched=1239 mismatched=0`, `OK ... byte-identical patch`.
- `parity.py --only script_run`: 253/253 PASS.
- Headless load of the sampled Aedan save still restores the hero profile (25
  properties, 9 abilities) and parses portrait defaults.

## Notes

- The phase141/146 caveat that fresh port saves emitted ability lists at the
  player root is resolved for new saves; old port saves remain readable through
  the documented fallback.
- Save snapshot still reads stats/abilities from the existing runtime game state;
  a loaded base save is patch-updated when those collections change.

## Still open

- Difficulty runtime state, non-Preset face/body morph sliders, and the
  provisional portrait background palette / non-animated expression remain later
  phases.
