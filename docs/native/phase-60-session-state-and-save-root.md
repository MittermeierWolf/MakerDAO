# Phase 60 — New-game session carry and launcher save-root forwarding

## New-game session state

- The new-game flow originally ran separate viewer passes: universal `game_intro.cut`,
  origin intro cut (when standalone), then gameplay.  Plot flags and
  module-object locals written in one pass were lost when the next viewer
  process started from a fresh `PlotState`/`GameState`.
- Phase 82 combines those passes into one loaded-area interactive run
  (`--play-cut-requests` + optional `--queue-cut` origin hint); the session
  file remains the carry mechanism across area transitions / later processes.
- Added `viewer/session_state.{hpp,cpp}` and `--session-state <file>`:
  - format: `DAO_NEW_GAME_STATE 1`, sorted nonzero plot words as
    `P <guid> <w0> <w1> <w2> <w3>`, and module locals as `I <hex-name> <int>` /
    `T <hex-name> <hex-text>` (`-` encodes the empty string); written through a
    `.tmp` + rename.
  - `dao-area-view` loads it before seeding `--script-var`, applies saved plot
    words over the base/loaded plot words, and writes the resulting plot words
    and module locals after the interactive pass.  `--script-var` still
    overrides loaded locals for the current pass.
  - `dao-game` computes
    `<documents>/Characters/<character>/new_game_state.dat` for a new game and
    forwards `--session-state` to every cut/gameplay pass; it clears the path
    when loading an existing save or returning to the menu.
- Verified with two fresh viewer runs sharing
  `native/build/scratch/session_test.dat`:
  - pass 1 (`--cut game_intro.cut --cut-once --cut-time 212.95 --script-var
    SESSION_PROBE=hello`): module start 594 instructions, cut end 156
    instructions; file contains `P d5301... 8192 0 0 0` (`GEN_START_CHARGEN`),
    `T ... SESSION_PROBE hello`, and the cleared cut locals.
  - pass 2 (gameplay with the same session file, no `--script-var`): logs
    `session state: loaded 42 plot entries, 5 locals`; after the run the file
    still has `SESSION_PROBE=hello`, line61/area plots from the opening
    conversation, and `d5301... 8192`; a `--save-out` based on the same
    session plus a base save wrote `(8192,0,0,0)` for `D5301...` into the save.
- Tests: `native/tests/session_state_tests.cpp` (`session-state` ctest) checks
  round trip of nonzero plots, empty/int/text locals, and missing-file read.

## Launcher save-root forwarding

- `dao-area-view` gained `--documents <dir>` and forwards it through
  `MenuSaveState`, `SaveSnapshotInput` and `RuntimeSaveOutInput` so in-game
  Save/Load lists, `menu_next_manual_slot`, from-scratch saves and `--save-slot`
  all use the same Documents root as `dao-game --documents/DAO_DOCUMENTS`.
- `dao-game` passes `--documents <dir>` to every viewer pass (cut, new game,
  loaded save) and includes it in the dry-run command.
- Verified `--save-slot Hero/Slot_1 --documents
  native/build/scratch/docs_test` wrote `savegame.das` (122,384 bytes) and
  `savegame.das.met` under
  `native/build/scratch/docs_test/Characters/Hero/Saves/Slot_1/` instead of the
  default portable root.

## Limits kept explicit

- Creature health persistence and journal/codex side effects of
  `SetPlotFlag`/`SetStoryPlot` remain open.
- Session state stores persisted bits and module locals only; computed flags
  above 127, cut finalized actor transforms outside the save snapshot, and
  area-script LoadCutscene requests were unchanged at phase 60; area-script
  LoadCutscene requests in gameplay landed in phase 82 (combined new-game
  loaded-area pass).
