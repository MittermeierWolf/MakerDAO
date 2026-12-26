# Phase 64 — Loading a save skips area-load event replay

## Bug

Loading any save whose area is the Human Noble opening area replayed the area
script events (SPECIAL 40, PRELOADEXIT 38, POSTLOADEXIT 39).  Event 38 called
`BeginConversation(PLAYER, bhn100cr_father, "")`, queued `bhn100cr_father` as an
opening talk and immediately started Teyrn Bryce's line 38 cutscene every time a
save was loaded, regardless of what had been saved.

## Fix

- Added `viewer::should_run_area_load_events(loaded_save, cut_requested,
  has_area_script)` in `native/src/viewer/area_events.hpp`:
  `!loaded_save && !cut_requested && has_area_script`.
- `native/tools/dao-area-view.cpp` now guards the event 40/38/39 loop with that
  predicate (matching the existing skip of `sp_module_start` when a save is
  loaded).  A save restores its own area/plot/creature state and must not replay
  first-entry events.
- Regression check added to `native/tests/session_state_tests.cpp`
  (`save_load_skips_area_load_events`) covering new-game, loaded-save, cut pass
  and missing-area-script inputs.

## Verification

- Reproduced before the fix with
  `saves/Characters/Hero/Saves/Slot_1/savegame.das`: event 40/38/39 ran,
  `BeginConversation PLAYER -> bhn100cr_father`, `opening talk: auto-starting
  bhn100cr_father` and `dialog cut: bhn100cr_father line 38`.
- After the fix the same load prints only the save restore lines
  (`save: ... plots=1193 placeables=56 creatures=57`,
  `save: applied 57/57 saved creatures to area rows`) with no area events,
  opening talk or dialog cut.
- Build clean, `ctest` 47/47, `.venv/bin/pytest -q` 494 passed / 17 skipped;
  new-game area-load smoke still runs events 40/38/39.
