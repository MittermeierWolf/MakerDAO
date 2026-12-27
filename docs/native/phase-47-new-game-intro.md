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
  empty at this phase (their cut areas are `bed100ar_forest_clearing` /
  `bec110ar_players_house`). Phase 56 later moved the origin areas into
  `background_defaults.gda` and corrected those two areas; their intro cuts
  are still to be wired.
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

## Follow-up 2 (door animation, pose continuity, line-cut placement, cut HUD)

- **Cut clip records (Python + C++):** `_actor_clips` / `actor_clips` keep
  finished clip records until a later non-additive animation track covers
  them; zero-duration base clips hold at Start, finite clips hold at
  `Stop - 0.001`, additive `.f_*`/`mh_o.*` clips never remove records, and
  non-positive weights are skipped.  This fixed father's base pose snap and
  the double-door open hold.  Both canonical digests changed identically
  (`compare_cutplay --limit 40`: 40 checked / 0 mismatches; `compare_cutscene
  --limit 80`: 0 mismatches).
- **Animated rigid cut models (doors):** `dao-area-view` detects a
  skeleton-less cut actor whose cut `.ani` rotation channels name its
  sub-meshes, builds a `DoorBody` leaf renderer bound to the cut actor slot,
  samples the clip/time each frame in `setup_cut_bodies_base`, skips the ARE
  placeable with the same tag, and draws the animated leaves in `draw_scene`.
  `bhn000ip_door_double` logs `cut animated model ... leaves=2
  area_placeable=1`; offscreen t=27.8 shows both leaves partly open at the
  doorway top-down, HUD t=30 shows `proxy_hn_.ddoor` @2.00.
- **Dialogue line-cut final placement:** `end_dialogue_cut()` applies each
  bound creature's stage-transformed `FinalPos`/`FinalOri` to `area.objects`
  and body `home_world` before clearing the cut (PLAYER updates
  player_x/y/z/yaw).  Verified on the Duncan opening talk (`25781_m.cut`,
  stage `bhn100st_intro.stg`): logs `dialog cut-final` for father, Arl Howe,
  OWNER/Duncan with positions (-38.20,-9.01,0.02), (-37.22,-9.13,0.02),
  (-37.91,-8.57,0.02); save writers persist the changed rows as before.
- **Cut debug HUD:** `--cut-hud` / `DAO_CUT_HUD` / `H` toggles a gold text
  overlay showing cut time/duration, camera tag+slot/FOV, and each actor's
  slot/tag/pose/clip time+weight/visibility/position/map/speak strref, drawn
  after fade/subtitles in still, sequence and interactive paths.
- **Validation (follow-up 2):** `cmake --build native/build -j 8` clean;
  `ctest --test-dir native/build` 44/44; `.venv/bin/pytest -q` 478 passed / 17
  skipped; `compare_cutplay --limit 40` 40/0; `compare_cutscene --limit 80`
  80/0.  Offscreen HUD render at t=30 and door render at t=27.8 verified with
  vision; a dummy-SDL `--opening-talk bhn100cr_duncan --talk-node 78 --limit 4`
  run logs the three `dialog cut-final` placements.

## Follow-up 3 (Human Noble opening conversation order and player teleport)

- **Origin opening is the father conversation:** `dao-game` no longer launches
  `bhn100cs_intro.cut` as a separate `--cut` pass for Human Noble.  The
  gameplay viewer receives `--opening-talk bhn100cr_father
  --opening-talk-next bhn100cr_duncan` (new `--opening-talk-next` flag; viewer
  keeps a pending-talk queue and starts the next tag after the current
  conversation closes; Esc clears the queue).  The area's AREALOAD_SPECIAL
  script opens Teyrn Bryce's root61, whose line61 cut is `bhn100cs_intro`
  and whose auto reply180 leads to line62 cut `26080` (where the synthetic
  PLAYER actor appears); embedded cuts and replies continue in the same
  conversation, then Duncan's root78 (`25781_m.cut`) auto-starts.  No loading
  screen exists between the two halves of the Human Noble cutscene; other
  origins keep their standalone origin cut pass.
- **`dao-game.cpp` origins table:** Human Noble now carries
  `intro_cut_in_opening_conversation=true`, `opening_talk=bhn100cr_father`,
  `opening_talk_next=bhn100cr_duncan`; its `--apply-cut-final` is skipped
  before gameplay because line61 cut cleanup applies FinalPos when the
  conversation advances to line62.
- **Dialogue viewer:** `--opening-talk`/`--opening-talk-next` share a FIFO;
  `start_next_opening_talk()` runs at startup and when a conversation closes
  naturally.  `end_dialogue_cut` already applied every bound creature's
  FinalPos/FinalOri and now also teleports the walking capsule via
  `Character::set_position` and settles it, fixing the player snapping back
  to the pre-cut position on first movement.
- **Physics interface:** `dao::physics::Character::set_position` added (Null
  kinematic assignment; Jolt `CharacterVirtual::SetPosition` + zero velocity).
  `physics_world_tests` checks null and Jolt teleport + subsequent movement.
- **Verified logs:** dummy-SDL 160x90 `--limit 4 --player
  player_placeholder_human_m --opening-talk bhn100cr_father
  --opening-talk-next bhn100cr_duncan --fps 1000` with scripted Space/reply
  input shows:
  `dialog cut: bhn100cr_father line 61 (bhn100cs_intro.cut) stage= ...`,
  `dialog cut-final: bhn100cr_father -> ... (-41.27,-5.62,0.40)` /
  Howe `(-37.72,-4.18,-0.02)`,
  `dialog cut: bhn100cr_father line 62 (26080.cut) stage=bhn100st_intro2.stg`,
  `dialog cut-final: PLAYER -> PLAYER pos=(-37.74,-12.40,0.02)`,
  `dialog cut-final: player capsule at (-37.74,-12.40,0.02)`, later
  `talk: end of conversation`, `opening talk: auto-starting bhn100cr_duncan`,
  `dialog cut: bhn100cr_duncan line 78 (25781_m.cut) stage=bhn100st_intro.stg`,
  final placements for PLAYER/father/Howe/Duncan and line79 continuation.
  Movement test after line62 final: `travelled 0.30 m final
  (-37.57,-12.15)` (new position, no snap-back).
- **Validation (follow-up 3):** build clean; `ctest` 44/44 (added physics
  teleport checks); `pytest` 478 passed / 17 skipped.  `compare_cutplay` /
  `compare_cutscene` reader digests unchanged from follow-up 2.

## Follow-up 4 (line-cut doors/soldiers, ambient patterns, skipped line 63)

- **Ambient patterns read from the ARE placement:** `AreaObject::variables`
  is now scanned for `AMBIENT_ANIM_PATTERN` after the `.utc` VarTable, so the
  castle NPCs get their shipped patterns (Duncan 19 arms_crossed, father 34
  hands behind back, Howe 11, guards 24/28/29, ...). The old `cs_crowd`
  tag-hash fallback is gone; unresolved pattern 0 uses `mh_m.p.ani` (`pause`).
  Verified: standalone `--cut bhn100cs_intro.cut --cut-time 44` shows
  background Duncan at the distant fireplace with folded arms; line 78 at
  t=5.0 with `--owner bhn100cr_duncan` shows Duncan upright, arms crossed.
- **Dialogue line cut actors/doors:** `--cut-role` now preloads hidden
  synthetic role bodies even without `--cut` (`cut role preload ...`), hidden
  by `preloaded_role_tags` until a dialogue cut actor binds them and hidden
  again at `end_dialogue_cut`. The dialogue loader builds rigid cut models
  (`dialog cut animated model bhn000ip_door_double template=PLC_DbFerDrB_01_0
  leaves=2 hidden_doors=1`), hides matching `DoorBody`s (`DoorBody::hidden`)
  and clears them at cut end. `dao-game` passes
  `--cut-role CamFollowSoldier=bhn100cr_guard --cut-role
  GatesSoldier=bhn100cr_guard` for the Human Noble area. With all creatures
  loaded, line 61 binds `actors=17 bound=6` (father, Howe, two guards and the
  two soldiers).
- **Skipped conversation lines:** `DialogSession::settle` implements
  `ConversationLineSkip` (12214): run the played-node callback (line action),
  then auto-take the first empty reply without showing text/cut. Verified in
  the scripted father conversation: after line 62 cut (`26080.cut`), the next
  cut is line 64 OWNER 26082; line 63's action `46E4... [0]=1` runs but its
  embedded cut / repeated Howe 26081 never plays. `dialog_session_tests` has a
  new skipped-line test.
- **Validation (follow-up 4):** build clean; `ctest` 44/44; `pytest` 478
  passed / 17 skipped; `compare_cutplay` checked 10 mismatches 0;
  `compare_cutscene` mismatches 0. Scripted full opening chain still reaches
  `talk: end of conversation` → `opening talk: auto-starting bhn100cr_duncan`
  → line 78/79 cuts.

## Follow-up 7 (guard regression with `--limit`)

- **Symptom:** `guards_missing.jpg` in `native/build/scratch/` (line 61
  `bhn100cs_intro.cut` at t=29.09) showed the HUD slots `CamFollowSoldier`
  and `GatesSoldier` (`vis=1`), but the two guards entering the doorway were
  absent from the rendered frame.
- **Cause:** the preloaded `--cut-role` synthetic bodies are appended to the
  area's `creatures` list after its 59 placed creatures. `bind_placed_creatures`
  stopped with `break` when `placed >= limit` (viewer default limit 40), so it
  never reached those synthetic roles; `--limit 4` reproduced the same thing
  (`creatures 59, tried 4, bound 4`). `synthetic_cut_objects` already marks
  them; the limit now applies only to ambient area rows (`creature_slot_within_limit`
  in `dao/world/actor_binding.hpp`), and `cut_role_objects` guarantees stable
  addresses before binding.
- **Verified:** `--limit 4 --cut-role CamFollowSoldier=bhn100cr_guard --cut-role
  GatesSoldier=bhn100cr_guard` now logs `tried 6, bound 6`, `npc animation 6`,
  and line 61 reports `actors=17 bound=6`. A standalone render at
  `--cut bhn100cs_intro.cut --cut-time 29.09 --rooms --props` shows the two
  soldiers (brown/rust figures) in the doorway shadow.
- **Guard:** `actor_binding_tests` checks that synthetic cut roles bypass the
  creature limit (`test_cut_roles_bypass_creature_limit`).

## Follow-up 5 (intro black frames; staged walk-in cut + talk triggers)

- **Black start of `bhn100cs_intro.cut` fixed:** the cut's `da_colorfade`
  track (black alpha 1 0–3.2 s, fade out 3.2–5.2 s) is a framebuffer effect;
  DAODecomp `RenderFrame` renders only the Bink movie while one is playing.
  The viewer had been drawing that fade over the movie. `draw_cut_fade_overlay`
  is now skipped whenever a movie frame was drawn. Verified on the interactive
  line 61: 160×90 frame means 2.4 → 35.7 → 60.5 at t≈0/0.5/1.0 s.
- **Staged cut placement fallback:** standalone `--cut` and `--apply-cut-final`
  now resolve `stage_world_placement` against the current area when the cut's
  `area` field is empty (and append `.are` if needed), matching the dialogue
  path. This fixes `25353_m.cut` (cook scene, `stage=bhn100st_cook.stg`,
  cut area empty) rendering at the origin in standalone/`dao-game` cut runs.
- **Mabari/rat walk-in cut + talk triggers:** `bhn100tr_cook_after_dog` is a
  `gen00tr_talk` trigger (speaker `bhn100cr_cook`, active plot `bhn100pt_cook`
  flag 6 `BHN_COOK_RATS_KILLED`, repeat 0) at the larder door. The interactive
  host now evaluates `gen00tr_talk` variables directly on trigger enter (plot
  active/inactive gating, speaker, dialog override, repeat-once, plot sets)
  and opens the speaker conversation with plot-conditional root selection;
  other EventScripts still use the VM. `--plot <guid> <flag>` sets a flag for
  testing (`dao-trigger-run` grows the same option). With flag 6 set, spawning
  at the trigger starts `bhn100cr_cook` root 52 (strref 25353, "There he is,
  as brazen as you please...") whose cut `25353_m.cut` begins with the GAD
  walk-in (`mh.dg_f_5p_ng__1` −3.15..2.62, player −0.71,0.93 → 0.67,−0.04;
  dog `c_dog.wkf__1` −0.68,1.93 → 1.01,1.02). Verified log: `trigger talk:
  bhn100tr_cook_after_dog speaker=bhn100cr_cook`, `dialog cut: bhn100cr_cook
  line 52 (25353_m.cut) stage=bhn100st_cook.stg ... bound=3 duration=5.50s`,
  `cut line OWNER strref=25353`; sequenced frames show the kitchen stage with
  player/cook bodies (that run's `--limit 10` bound 3: cook + two servants; the
  dog `gen00fl_dog` is placed in the area and binds when loaded). The related
  `dog00cr_main` line 200 `25693_m.cut` (20 s) uses world coordinates and the
  same GAD walk-in for player/Gilmore.
- **Validation (follow-up 5):** build clean, `ctest` 44/44, `pytest` 478
  passed / 17 skipped.

## Follow-up 6 (opening skip regression + load-time optimization)

- **Skipping a line cut no longer breaks the opening chain:** Esc during a
  running conversation line cut skips only that cut (`talk: line cut skipped
  with Escape`) instead of closing the conversation and clearing the queued
  Duncan talk; Space/T skips the cut for any choice count. Esc that does close
  a conversation leaves `--opening-talk-next` queued. Verified with Esc on the
  first frame: line 61 skipped, line 62 `26080.cut` played immediately, line 89
  ended, Duncan auto-started line 78 `25781_m.cut`. Exact dao-game second-pass
  args also reach Duncan without skipping.
- **Container-table cache:** `read_entry_bytes`/`read_entry_payload` in
  `container.cpp` cache the parsed container table (path + size + mtime,
  mutex-protected, max 256) and read entry data from that table instead of
  re-reading/re-decoding it twice per resource. Room `.phy` scenes are cached
  per model and material batches load their MAO/DDS in parallel (up to 8
  threads; serial when `DAO_AREA_DEBUG` for ordered logs). `bhn100ar` room load
  3,269 → 683 ms, materials ~2.9 → ~0.6 s, interactive startup ~15.3 → ~2.5 s
  (limit 4) / ~4.0 s (limit 40); `DAO_LOAD_TIMING=1` prints the breakdown.
- **Movie-only intro skips area load:** `dao-game` runs the universal
  `game_intro.cut` pass with `--creatures-only --limit 0`; viewer accepts an
  empty scene for a requested cut. Loading screen for that pass 3,753 → 867 ms;
  movie frame still renders (cut t=10 mean 8.97 / max 251).
- **Validation:** ctest 44/44, pytest 478 passed / 17 skipped.

## Known limits / next

- Plot flags now advance through dialogue line/end actions (including the
  Duncan conversation's `BHN_TALKED_TO_DUNCAN`); dialogue script actions, area
  load events (`bhn100ar_castle_cousland.ncs`) and cut end scripts
  (`gen00cs_cutscene_end`) execute through the VM (phase 58).
- Dalish Elf / City Elf origin areas were unmatched by their `*cs_intro.cut`
  at this phase; phase 56 corrected both areas from `background_defaults.gda`
  (`bed100ar_forest_clearing`, `bec110ar_players_house`), and phase 59 wired
  their intro cuts/opening talks (`bed100cr_tamlen` embeds `bed100cs_intro.cut`
  in line 79; City's `beccs_intro.cut` is launched by `bec110ar` event 40 and
  opens `bec110cr_shianni`).
- Each new-game intro pass loaded the area once per viewer pass (loading
  screen shown again between the two cuts and before gameplay); phase 82
  combines module-start / area-script `LoadCutscene` requests and gameplay
  into one loaded-area pass (`--play-cut-requests`, `--queue-cut`), so this
  repeated load is gone.
