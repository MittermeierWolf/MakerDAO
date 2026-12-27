# Phase 82 — Combined new-game pass and live LoadCutscene requests

Objective: play the new-game intro cuts inside one loaded-area viewer pass and
honour script `LoadCutscene` requests during gameplay instead of only logging
them.

## Implementation

- `dao-area-view` gained two options:
  - `--play-cut-requests`: queues `LoadCutscene` requests made by
    `sp_module_start` (module start event 19) and the area load-event scripts
    (events 40/38/39), plays them once each in request order inside the
    interactive process, runs each cut's `EndScript` (`gen00cs_cutscene_end`),
    applies `FinalPos`/`FinalOri` to bound area bodies/player and their ARE
    rows, then resumes gameplay. Opening talks queued by the same area events
    wait until all startup cuts have finished.
  - `--queue-cut <name.cut>`: queues an extra startup cut after script
    requests, deduped case-insensitively against them. `dao-game` uses it for
    origin intro cuts whose area script does not itself issue
    `LoadCutscene` (observed for Magi; `bhm500ar_tower_harrowing.ncs` is
    absent from the install), while City/Dwarf area scripts already request
    theirs and are not duplicated.
- New viewer module `native/src/viewer/script_cut.{hpp,cpp}`:
  - `script_cut_start` loads a requested cut into the already-loaded area via
    the existing cut parser/stage/cub/sampler path, rebinds that cut's sample
    slots to matching live area bodies (by mapping tag, actor tag, suffix,
    `PLAYER`, or creature template), hides the walking player body when the
    cut binds `PLAYER`, and initializes cut audio.
  - `script_cut_end` applies the cut's FinalPos/FinalOri to bound bodies,
    player position/walk capsule and matching ARE creature rows, restores
    ambient body state, and clears cut data/maps.
  - `load_cut_playback` now clears cut stage/sample/cub/maps before reuse so
    multiple queued cuts can load sequentially in one process.
- `interactive_loop`:
  - handles Escape on a script-requested cut as skip-to-end and advance to the
    next queued cut/gameplay (not viewer exit);
  - on reaching the cut duration, settles the final frame, runs `EndScript`,
    and advances at the top of the next frame;
  - blocks opening talks while a cut is playing and prevents movement/UI
    interaction during script cuts.
- `dao-game` new-game flow (`run_viewer`) now runs one interactive pass per
  area:
  - passes `--play-cut-requests` on the first gameplay pass;
  - passes `--queue-cut <origin intro>` for standalone origin intro cuts
    (`!intro_cut_in_opening_conversation_for_area`), leaving Human Noble /
    Dalish intro-to-open-talk line cuts in the opening conversation;
  - keeps `--opening-talk`/`--opening-talk-next` and the Human Noble
    `--cut-role` soldier preloads;
  - removes the separate `--cut game_intro.cut --cut-once`, separate origin
    cut pass and pre-gameplay `--apply-cut-final` pass. The same
    `--session-state` file continues to carry cut/module plot state through
    the pass.

## Validation

- Build clean; ctest 48/48; pytest 505 passed / 17 skipped; ruff clean.
- Combined City Elf headless pass
  (`--area bec110ar_players_house --play-cut-requests --queue-cut
  beccs_intro.cut --opening-talk bec110cr_shianni`, SDL dummy, sim Escape):
  module start requests `game_intro.cut`, area event 40 requests
  `beccs_intro.cut`, both start in the same area; the hint is deduped;
  skipping both runs both `gen00cs_cutscene_end` scripts and then
  `opening talk: auto-starting bec110cr_shianni`; save session contains the
  cut plot flags (`55557ee4... 16`, `83ca... 256`).
- Combined Human Noble pass (`--play-cut-requests --opening-talk
  bhn100cr_father --opening-talk-next bhn100cr_duncan` with the two cut-role
  preloads): one area load, universal cut played/skipped, then
  `bhn100cr_father` auto-starts and line 61 `bhn100cs_intro.cut` loads.
- Magi hint pass (`--queue-cut bhmcs_intro.cut`): plays `game_intro.cut`
  then `bhmcs_intro.cut` (61.17 s, 14 actors), skips cleanly to gameplay
  (`bound=4` with `--limit 4`; full default limit binds all existing bodies).
- Dwarf Noble and Dwarf Commoner area event 40 requests load
  `bdncs_intro.cut` / `bdccs_intro.cut` in the same pass (bound existing
  bodies, 22/52 cut actors respectively).
- `dao-game --dry-run` for Dalish shows the single combined command with
  `--play-cut-requests --opening-talk bed100cr_tamlen` and no separate
  cut passes.

## Limits kept explicit

- Script-cut actor binding uses live area bodies for matching tags; cut-only
  synthetic creatures and cut-only static animated door/prop models that
  standalone `--cut` preloads via `setup_cut_roles` are not spawned during a
  script cut. Existing origin cuts are movie/camera cuts or mostly match area
  bodies; duplicate tag cast slots bind the last matching body.
- Dialogue line cuts (`dialogue_cut.cpp`) remain the separate embedded-line
  path; runtime script cuts do not carry dialogue stageAtCurrentLocation
  semantics.
- Protected V2.2 cuts stay skipped; no DLC payload decryption.
