# Phase 58 — Script actions, area load events and cut end scripts

## Goal

Run the VM for the scripts that drive new-game/dialogue/cut state changes so
plot flags written by them go through `PlotState` and reach the save writer.

## Facts used

- DAODecomp `GameModeCutscene::Leave` (0x00692450,
  `src/GameModes/GameModeCutscene.cpp:254`) runs the cut's end script with
  `RunScript(script, -1, 0, -1)`; `CutscenePlayer::GetEndScript`
  (0x00691CF0) returns the cut's `CutsceneEndScript` field.
- DAODecomp `LOADCUTSCENE` (0x0066D230, `src/Scripting/ScriptCommand.cpp:14584`)
  runs a cut immediately if `disableCutscenes` is set; otherwise it hands the
  cut to `GM_CUTSCENE`.
- `sp_module_start.ncs` sets module locals `CUTSCENE_SET_PLOT`,
  `CUTSCENE_SET_PLOT_FLAG` and `CUTSCENE_TALK_SPEAKER` before calling
  `LoadCutscene("game_intro.cut", ...)`.  `gen00cs_cutscene_end.ncs` reads those
  locals from `GetModule()` and calls `SetPartyPlotFlag` when the plot is
  non-empty and the flag is non-negative.
- Area load order in DAODecomp `GameModeLoading::AreaLoadSteps`: SPECIAL (40)
  is raised first, then PRELOADEXIT (38), then POSTLOADEXIT (39)
  (`src/GameModes/GameModeLoading.cpp:2024,2075`;
  `src/World/CCArea.cpp:2220`).
- `bhn100ar_castle_cousland.ncs` on event 38 resolves
  `bhn100cr_father` through `UT_GetNearestObjectByTag` and calls
  `BeginConversation(PLAYER, bhn100cr_father, "")`; the VM now records that
  request and the viewer queues it as an opening talk.

## Implementation

- VM (`native/src/content/script_vm.cpp`, `src/dao_port/script_vm.py`):
  module-object locals (`GameState::module_variables`), target-aware
  `GetLocal*`/`SetLocal*` plus `GetLocalFloat`/`SetLocalFloat`; common
  routines needed by shipped dialogue actions, area events and cut end scripts
  (`GetFollowerState`, `HasDeathEffect`, `ResourceToString`, `Fabs`, `Abs`,
  `GetLowResTimer`, `Effect`, `SetEffectInteger`/`Creator`, `GetTeam`,
  `ClearAmbientDialogs`, `SetCreatureProperty`, `BeginConversation`,
  `UT_GetNearestObjectByTag`, `GetNearestObjectsByTag`, command/timer/accepted
  stubs, `SetEventInteger`, `RandomFloat`).  `BeginConversation` records
  `ExecutionResult::conversations`; `GetNearestObjectsByTag` returns an array
  and opcode `0x32` (`readarray`) indexes it (phase 61, see
  `docs/native/phase-61-script-arrays.md`).
- New `dao::world::run_named_script`, `run_area_event_script`,
  `run_cut_end_script` (`native/include/dao/world/script_runner.hpp`,
  `native/src/world/script_runner.cpp`) join a script resource, area variables,
  placed object tags and a `GameState` (plot state + module locals).
- Viewer (`native/tools/dao-area-view.cpp`, `viewer/dialogue.cpp`):
  - interactive area load runs the area script for events 40, 38, 39 and queues
    `BeginConversation` targets as opening talks (no duplicate for an explicit
    `--opening-talk`); the Human Noble opening conversation now starts from the
    shipped area script.
  - dialogue line/end action scripts execute through the VM instead of logging
    "not executed yet"; they share the viewer's module-local table.
  - `--cut-once` leaving a cut (`finish_standalone_cut` in the interactive
    context) runs the cut's `end_script` with the module locals.
  - `--script-var NAME=VALUE` seeds module-object locals for headless tests
    (cut caller parameters).

## Validation

- `cmake --build native/build -j 8` clean (only pre-existing warnings in
  `dao-trigger-run.cpp` / `dao-script-run.cpp` were emitted); ctest 46/46;
  `.venv/bin/pytest -q`: 488 passed / 17 skipped.
- `native/tools/compare_script_run.py <install>`: 253/253 scripts matched.
- Human Noble interactive smoke (`--area bhn100ar_castle_cousland --limit 4
  --interactive --frames 3`, SDL dummy) prints:
  `script: area ... event 40 instructions 192 halted retn`;
  `event 38 instructions 410 ... conversations 1`;
  `script: BeginConversation PLAYER -> bhn100cr_father dialogs=''`;
  `event 39 instructions 1478 ... writes 13`; `opening talk: auto-starting
  bhn100cr_father`.
- Cut end/save round trip: `game_intro.cut` (`--cut-time 212.95 --cut-once
  --interactive --fps 1000 --frames 5 --width 160 --height 90`, with
  `--script-var CUTSCENE_SET_PLOT=4B60DEDA4A6F44049ECE62C49C4D1482`,
  `--script-var CUTSCENE_SET_PLOT_FLAG=3`, fixture
  `saves/Characters/Hero/Saves/Slot_1/savegame.das` and `--save-out
  native/build/scratch/cut_save.das`) printed
  `cut end: script gen00cs_cutscene_end instructions 156 halted retn writes 3`
  and wrote 122,384 bytes.  Python oracle `read_save`: fixture plot words
  `(0,0,0,0)` -> saved `(8,0,0,0)`; reloading that file through
  `--load-save ... --save-out ...` kept `(8,0,0,0)`.
- Repro commands and scratch outputs stay under `native/build/scratch/`.

## Remaining limits (closed in phase 59 unless noted)

- Arrays from `GetNearestObjectsByTag` / `GetPartyList` and `readarray`
  indexing are modelled in phase 61 (`docs/native/phase-61-script-arrays.md`);
  the registry still has at most one object per tag, nearest lists are not
  distance-sorted, and `GetTeam` still returns 0.
- Trigger/placeable scripts, cut callers and `sp_module_start.ncs` now share the
  viewer's module-object locals and run through the VM (phase 59); area-script
  `LoadCutscene` requests during gameplay are printed but not launched, and
  no base-save new-game pass yet carries cut plot flags between viewer processes.
