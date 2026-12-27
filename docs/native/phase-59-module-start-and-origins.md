# Phase 59 — Module start, shared module locals, and Dalish/City origin wiring

## Facts used

- `sp_module_start.ncs`, `EVENT_TYPE_MODULE_START` (19): `ReadIniEntry("SkipCharGen", "DebugOptions")`
  returns empty on a fresh install (no user `DragonAge.ini`), so the script runs
  `PreloadCharGen` and the intro-cut path.  It writes module-object locals:
  `CUTSCENE_SET_PLOT = D5301CC1DCC14D9D9E555AD56C05C7A3` (`gen00pt_generic_actions`),
  `CUTSCENE_SET_PLOT_FLAG = 13` (`GEN_START_CHARGEN`), `CUTSCENE_TALK_SPEAKER = ""`,
  `PARTY_PICKER_GUI_ALLOWED_TO_POP_UP = 1`, then calls
  `LoadCutscene("game_intro.cut", ..., TRUE, ...)`.  Observed through the VM:
  594 instructions, `retn`, 4 writes, one cut request.
- DAODecomp `BEGINCONVERSATION` (0x0065.., `src/Scripting/ScriptCommand.cpp:8076`) pops
  target, then speaker, then dialog resource; `LOADCUTSCENE` (0x0066D230, line 14549)
  pops resource, player object, first option, two arrays and last option, and either
  runs the end script immediately (`disableCutscenes`) or enters `GM_CUTSCENE`.
- `bec110ar_players_house.ncs` event 40 (`AREALOAD_SPECIAL`): sets
  `AREA_DO_ONCE_A = 1`, module locals `CUTSCENE_SET_PLOT = 55557EE468084A0C95D4C75D5E0E6D03`
  (`bec110pt_shianni` flag 4 `BEC_SHIANNI_INITIATES_AFTER_INTRODUCTION`),
  `CUTSCENE_SET_PLOT_FLAG = 4`, `CUTSCENE_TALK_SPEAKER = bec110cr_shianni`, and
  calls `LoadCutscene("beccs_intro.cut", ..., TRUE)`.  Event 38 requests
  `BeginConversation(PLAYER, bec110cr_shianni, "")` after `AREA_DO_ONCE_B/A`.
- `bed100ar_forest_clearing.ncs` event 38 requests
  `BeginConversation(PLAYER, bed100cr_tamlen, "")`; event 40/39 do not reference an
  intro cut.  `bed100cr_tamlen.dlg` line 79 embeds `bed100cs_intro.cut`, so the
  Dalish intro cut plays inside the opening conversation (same pattern as Human
  Noble line 61).
- Shared area-script helper at offset 2530 (`GetNearestObjectsByTag` array +
  `readarray[0]`) exposed a VM bug: the `readarray` stack operand is relative to SP
  **before** the index is popped.  Fixing it turned the origin conversations from
  `PLAYER -> PLAYER` into the real targets above.
- Also observed in the same engine pass: `bdn120ar_royal_palace.ncs` event 40 sets
  `CUTSCENE_SET_PLOT=1ABD99914E024CAEBDC4FBB317C61575`, flag 19, speaker
  `bdn120cr_gorim`, cut `bdncs_intro.cut`; `bdc200ar_slums.ncs` event 40 sets
  `2E4DF0DF6E1B474E99AD83502FA444C9`, flag 9, speaker `""`, cut `bdccs_intro.cut`.

## Implementation

- VM (`native/src/content/script_vm.cpp`, `src/dao_port/script_vm.py`): added
  `StringLeft`/`StringRight`, `ReadIniEntry` (empty without a settings ini),
  `PreloadCharGen`, `LoadCutscene` recording `ExecutionResult::cut_requests`
  (`CutRequest{cutscene, player, immediate}`), acknowledged `SetStoryPlot`,
  `SetWorldMapPrimary`, `SetPlaceableHealth`, `PrintResource`, `DestroyObject`,
  invalid-object/inventory/effect/health stubs (`GetItemInEquipSlot`,
  `GetItemPossessedBy`, `EquipItem`, `GetEffectInteger`, `GetMaxHealth`,
  `IsPerceivingHostiles`); fixed `readarray` base SP in both VMs.
- `dao::world::run_module_start_script` runs `sp_module_start.ncs` event 19 and
  returns the updated module locals + cut request.  Trigger/placeable runners now
  take a mutable `GameState&` and copy module-object locals back; the viewer's
  `module_variables` map is shared by module start, area events, dialogue action
  scripts, triggers, placeables and cut end scripts.
- `dao-area-view` interactive startup runs `sp_module_start` for new-game runs
  (and for standalone cut passes), and for `--cut` also runs the area's own event
  40 to acquire origin-cut caller locals when the area script requests that cut.
  Unmatched cuts keep the caller's previous locals (so a caller-specific cut does
  not inherit `game_intro`'s locals); `--script-var` still overrides/seeds them.
- Origin seeds in `dao-game`:
  - Dalish Elf: intro cut `bed100cs_intro.cut`, opening talk `bed100cr_tamlen`,
    `intro_cut_in_opening_conversation = true` (the cut is line 79 of the opening
    conversation).
  - City Elf: intro cut `beccs_intro.cut`, opening talk `bec110cr_shianni`,
    standalone intro cut (area script event 40 calls `LoadCutscene`).
- Minor VM bookkeeping: `ExecutionResult::conversations` keeps the script's
  initiator/target argument order (`oInitiator, oTarget`); host uses the second
  field as the conversation owner/target to start.

## Validation

- `cmake --build native/build -j 8` succeeded; `ctest` 46/46; `.venv/bin/pytest -q`
  490 passed / 17 skipped.
- `native/tools/compare_script_run.py <install>`: 253/253 matched.
- Module start + cut end without `--script-var`: `--area bhn100ar_castle_cousland
  --cut game_intro.cut --cut-once --cut-time 212.95 --interactive --fps 1000
  --frames 5 ... --load-save saves/Characters/Hero/Saves/Slot_1/savegame.das
  --save-out native/build/scratch/cut_module.das` prints
  `script: module sp_module_start event 19 instructions 594 halted retn writes 4 cuts 1`,
  `script: LoadCutscene game_intro.cut player='' immediate 1`, and
  `cut end: script gen00cs_cutscene_end instructions 156 halted retn writes 3`;
  Python oracle saw plot words for `D5301...` change `(0,0,0,0) -> (8192,0,0,0)`
  (`GEN_START_CHARGEN`).
- City Elf cut pass: `--area bec110ar_players_house --cut beccs_intro.cut
  --cut-once --cut-time 43.3 --interactive ... --load-save <fixture> --save-out
  native/build/scratch/city_cut.das` prints `script: area ... event 40 instructions
  139 halted retn cuts 1`, `script: LoadCutscene beccs_intro.cut ...`, and
  `cut end: script gen00cs_cutscene_end instructions 203 halted retn writes 3`;
  plot words for `55557EE4...` become `(16,0,0,0)` (flag 4).
- Dalish gameplay smoke (`--area bed100ar_forest_clearing --limit 12 --interactive
  --frames 3 --width 160 --height 90`, SDL dummy): event 38 prints
  `BeginConversation PLAYER -> bed100cr_tamlen`, opening talk auto-starts, and
  `dialog cut: bed100cr_tamlen line 79 (bed100cs_intro.cut) ... duration=54.27s`.
- City gameplay smoke (`--area bec110ar_players_house --limit 4 --interactive
  --frames 3 --width 160 --height 90`): event 38 prints
  `BeginConversation PLAYER -> bec110cr_shianni`; opening talk auto-starts at
  `bec110cr_shianni` (184 nodes, line 61 `start_wake.cut`).
- `dao-game --menu ... --activate --pick 2/3 --dry-run` still prints Dalish/City
  with the GDA-correct areas, templates and `.mop` presets.

## Remaining limits

- Arrays are still approximated (`GetNearestObjectsByTag` returns first match;
  `readarray` handles index 0 only; `GetTeam` returns 0).  `LoadCutscene` ignores
  the actor-tag/replacement arrays and records only cut name/player/immediate.
- Area-script `LoadCutscene` requests during gameplay are launched inside the
  interactive pass since phase 82 (`--play-cut-requests`): each queued cut plays
  once in the loaded area, runs its EndScript, applies FinalPos/FinalOri and
  resumes gameplay/opening talks. The new-game flow uses one loaded-area pass
  for `game_intro.cut`, the origin intro cut and gameplay (phase 82).
- `SetStoryPlot` / `SetWorldMapPrimary` / journal-side effects are acknowledged
  without a journal/world-map UI model; `ReadIniEntry` returns empty (no user
  `DragonAge.ini` reader yet).
