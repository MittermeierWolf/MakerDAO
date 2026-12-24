# Phase 47 native: new-game intro cutscenes and final actor placement

The new-game path now plays the two intro films/cuts and carries the bound
actors' post-cutscene positions into gameplay and saves.  Implementation:

## Cutscene movie track (type 42 / field 0x166C)

- `dao_port/cutscene.py` and `native/include/dao/world/cutscene.hpp` /
  `native/src/world/cutscene.cpp`: `CutTrack.movie` (`CutsceneActionPlayMovie`)
  is parsed and included in the Python/C++ canonical digest.
- `native/tools/dao-area-view.cpp` gained Bink movie decoding through the
  existing FFmpeg dependency (added `libswscale` to the CMake `DAO_FFMPEG`
  check and `#include <libswscale/swscale.h>`):
  - `bink_movie_path` resolves a PlayMovie name (`.bik` appended when no dot)
    under `modules/single player/data/movies` and
    `packages/core/data/movies` (then a few fallbacks);
  - `BikMovie` opens the `.bik`, seeks/decodes frames at a local time and
    converts to RGBA with libswscale;
  - `decode_bink_audio` decodes the Bink audio track to interleaved stereo
    S16 at 48 kHz (queued through `VoiceAudioOutput::enqueue`);
  - `active_cut_movie` picks the covering PlayMovie track with the latest
    Start whose movie has not ended, matching engine reuse of one player;
  - `CutMovieOverlay` renders the RGBA frame as an opaque screen-space quad
    (aspect-preserving letterbox) over the 3D cut scene, advances/restarts on
    cut time loops, and handles movie audio.  In interactive playback the cut's
    SpeakLine VO triggers are suppressed while a PlayMovie track is active
    (the movie carries the narration audio; the Speak tracks still drive
    subtitles).
- Movie overlay is wired into all three cut render paths: sequential
  `--cut-frames` BMPs, the single still path, and the interactive cut loop.
- New option `--cut-once`: the interactive cut loop stops when the cut reaches
  its `duration` instead of wrapping to 0 (used by the intro passes).

Verified:

- `dao-area-view ... --cut bhn100cs_intro.cut --cut-time 10.0 --offscreen
  native/build/scratch/cutref/hn_pt01_t10.bmp --width 1280 --height 720`
  produced a frame that is pixel-identical to `ffmpeg -ss 10 ... hn_intro_pt01.bik`
  (ImageMagick `-metric RMSE -compare` = 0; 1280x720).
- `--cut game_intro.cut --cut-time 25.0` matched the `game_introduction.bik`
  frame at 3.2667 s (25.0 - 21.7333) with RMSE 0, verifying the second
  PlayMovie track supersedes the first at 21.733 s.
- `--cut bhn100cs_intro.cut --cut-time 35.0` renders the in-engine courtyard
  (no movie overlay; the movie has ended at 27.67 s) and logs the father's
  line (`strref=138702`).
- Interactive movie-audio log:
  `cut movie hn_intro_pt01 audio frames=1328640` (1,328,640 stereo frames
  = 27.68 s at 48 kHz).

## Post-cutscene actor placement

- New `--apply-cut-final <name.cut>` option: after the area/save creature rows
  are restored but before bodies are built, the cut's `mapping_tag`/`tag` is
  matched to `creature` rows and `FinalPos`/`FinalOri` are transformed by
  `stage_world_placement(manager, scene.area, scene.stage)`:
  `position = stage.position + rotate(stage.orientation, final_pos)`,
  `orientation = stage.orientation * final_ori`.  Placeables are skipped
  (engine cleanup excludes `CCPlaceable`; `bhn000ip_door_double` must not
  move).
- Both `dao-area-view` save writers (interactive `--save-out`/`--save-slot`
  and the New Game from-scratch writer) now synchronize creature/placeable
  positions and orientations from `area.objects` back into the saved area rows
  by tag, so a save written after the intro keeps the moved actors.

Verified with the real Hero Slot_1 save (`saves/Characters/Hero/Saves/Slot_1/savegame.das`)
and the `bhn100cs_intro.cut` cut:

```
env SDL_VIDEODRIVER=dummy native/build/dao-area-view "$ROOT" \
  --area bhn100ar_castle_cousland \
  --load-save saves/Characters/Hero/Saves/Slot_1/savegame.das \
  --apply-cut-final bhn100cs_intro.cut \
  --interactive --frames 2 --width 640 --height 480 --no-hud \
  --save-out native/build/scratch/cutfinal_save.das
```

Log: `cut-final: applied 4 placements from bhn100cs_intro.cut`
(father, Arl Howe, the two Howe guards).  Parsing the output save shows
father at (-41.27, -5.62, 0.40), Arl Howe at (-37.72, -4.18, -0.02),
Howe guard at (-37.20, -5.24, 0.06) and guard2 at (-37.31, -3.59, 0.01)
with their `FinalOri` quaternions; Duncan stays at his pre-cut position
(-18.13, -2.98, 0.38).  (Earlier run also moved the door placeable; fixed by
restricting to creature rows.)

## New-game chain wiring (`dao-game`)

- `Origin` gained `intro_cut` with the extracted origin intro resref:
  Human Noble `bhn100cs_intro.cut`, Mage `bhmcs_intro.cut`, Dwarf Noble
  `bdncs_intro.cut`, Dwarf Commoner `bdccs_intro.cut`; Dalish/City Elf are
  empty until `kOrigins` areas are corrected (their cut areas are
  `bed100ar_forest_clearing` / `bec110ar_players_house`).
- On a New Game launch, `run_viewer` first plays `game_intro.cut` (through
  `dao-area-view --cut game_intro.cut --interactive --cut-once`), then the
  origin intro cut if present, then starts the normal gameplay viewer with
  `--apply-cut-final <origin_cut>`.  Each pass uses the shared window and
  loading handoff (the existing VulkanOverlay/loading infrastructure).
- The cut passes pass `--area <launch_area>` so the origin cut can bind ARE
  creatures; `--cut-once` makes each pass return to `dao-game` at the cut's
  duration.
- Verified launch wiring (`--activate --pick 1 --area bhn100ar_castle_cousland
  --width 320 --height 180 --software`, dummy SDL, 45 s timeout): log shows
  `playing new-game intro cut game_intro.cut`, the cut movie log
  `cut movie game_intro_head audio frames=1044480`, and after the timeout
  signal (SDL maps SIGTERM to SDL_QUIT) the viewer returned and dao-game
  advanced to `playing new-game intro cut bhn100cs_intro.cut`.
  `dao-area-view --cut game_intro.cut --cut-time 211 --interactive --cut-once`
  exited cleanly after 40 frames, confirming the non-looping ending.
  The full ~4-minute two-cut run was not played to completion on screen in
  this session; the two cut passes, movie overlay, cut-once return, and final
  placement/save were each verified independently.

## Commands and validation

- Build: `cmake --build native/build -j 8` (clean)
- `ctest --test-dir native/build --output-on-failure` — 44/44 passed
- `.venv/bin/pytest -q` — 478 passed / 17 skipped (added movie-field digest
  assertions in `tests/test_cutscene.py`)
- `compare_cutscene.py "$ROOT"` — checks 3,156, mismatches 0 (542 V2.2 skipped)
- `compare_cutplay.py "$ROOT" --limit 40` — checked 40, mismatches 0

## Follow-up fixes (T-pose, plot actions, Duncan auto-talk, Esc skip)

- **Zero-duration cut animation tracks:** `cutscene_playback` (Python + C++)
  treats `Start == Stop` animation tracks as persistent from `Start` instead
  of active only at one instant; `dao-area-view` cut actors also get their
  mapped creature's ambient idle as the base layer.  Offscreen renders of
  `bhn100cs_intro.cut` at t=30/40/50 show father/Howe in normal idle poses;
  `cut actor bhn100cr_father clips=2` (not bind pose).
- **Dialogue plot actions:** `DialogLine` and `DialogFile` in Python and both
  C++ readers now parse and canonical-digest the line action slot (12209) and
  conversation-end action (12003).  `DialogSession` now exposes a line-played
  callback, invoked for `NTRY` lines in `settle()` and for chosen/auto-taken
  `RPLY` replies in `choose()`/`advance()` (mirroring `PlayLine`/`TakeReply`).
  The viewer applies the action via `PlotState::set_flag` and logs
  `dialogue line action: plot <GUID>[flag] = value`; conversation end actions
  are applied in `close_conversation()`.  Verified with
  `--opening-talk bhn100cr_father --talk-node 62`: prints
  `dialogue line action: plot 4B60DEDA4A6F44049ECE62C49C4D1482[4] = 1`.
  The plot state words are persisted by the save writers as before.
- **`--opening-talk <tag>`:** after setup/`--apply-cut-final`, the viewer finds
  the creature by tag and calls `start_talk_with` directly; `dao-game` passes
  `--opening-talk bhn100cr_duncan` on the Human Noble gameplay pass (new
  `Origin::opening_talk` column).  Verified in a dummy-SDL run:
  `opening talk: auto-starting bhn100cr_duncan`, `talk: bhn100cr_duncan (250
  nodes)`, `cut line OWNER strref=25781 ...`.
- **Esc skips cut-only passes:** in the interactive handler, when `cut_once`
  is active, `Escape` stops cut audio/movie, prints
  `cut playback: skipped with Escape`, and exits the pass cleanly.  Verified
  with `DAO_SIM_INPUT='5:esc:1,6:esc:0'` (6 frames) and through `dao-game`
  for both `game_intro.cut` and `bhn100cs_intro.cut`.
- **Validation after follow-up:** build clean; `ctest` 44/44 (added
  `dialog_session` line-played callback test and updated canonical format
  tests); pytest 478 passed / 17 skipped; `compare_dialog` 50 checks / 0
  mismatches; `compare_cutscene --limit 80` 80/0; `compare_cutplay --limit
  40` 40/0.

## Known limits / next

- Plot flags now advance through dialogue line/end actions (including the
  Duncan conversation's `BHN_TALKED_TO_DUNCAN`); script actions in dialogue
  slots and area/cut trigger scripts (`bhn100ar_castle_cousland.ncs`,
  `gen00cs_cutscene_end`) are still not executed by the VM.
- Dalish Elf / City Elf `kOrigins` areas do not match their `*cs_intro.cut`
  areas yet (phase 47 leaves their intro cut empty).
- Each new-game intro pass currently loads the area once per viewer pass
  (loading screen shown again between the two cuts and before gameplay);
  combining the passes would remove the repeated load.
