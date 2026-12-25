> Historical archive of the pre-shrink `PROJECT_STATE.md` (superseded 2026-12-25). Kept for narrative detail; live state is the root `PROJECT_STATE.md` and phase docs in `docs/native/` / `docs/reverse-engineering/`.

# Project State

## Current state (handoff — read this first)

The port plays the beginning of the game: real menu → choose origin → loading screen → area with textured
actors → walk with nav+collision → talk and choose replies; using a transition
placeable (or a scripted trigger) now loads the destination area at the named
waypoint (phase 42.30). Real physics is in place
under `dao::physics` (**Jolt Physics**, MIT) fed by our own `.phy`/`.opf`/`.arl`
readers: the area's static collision, the `CharacterVirtual` walking character and
the area's creatures as dynamic compound bodies from their `.phy` (phase 42).
The decision and the plan are in `docs/native/phase-42-physics-and-state.md`.

Numbers for this state: `ctest` 44/44, `pytest` 478 passed / 17 skipped, VM parity
253/253. `compare_plot_table` 1193/1193 plots (0 only/mismatch; 186 protected
V2.2 skipped). `compare_savegame` 4 sampled real saves 0 mismatches
(1,129/1,131/11,011/12,810 lines) plus byte-identical patch-writer output.
`compare_saves_discovery` 23 slots / 25 lines (0 mismatches).
Portable save root: `<repo>/saves` (`DAO_SAVES` / `DAO_DOCUMENTS` /
`--documents` overrides; `.gitignore` excludes `saves/`, `*.das`, `*.das.met`).
Software frame at 1080p with 40 creatures: 19.6 ms (`draw` 2.8 + `resolve` 15.9).

Commands (fish):

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
cmake --build native/build
.venv/bin/pytest -q                    # oracle
ctest --test-dir native/build          # runtime
./native/build/dao-game "$ROOT" --menu native/build/menu/title
```

Windowless check (opens nothing on the desktop):

```fish
SDL_VIDEODRIVER=dummy ./native/build/dao-area-view "$ROOT" --area bhn100ar_castle_cousland \
    --limit 40 --offscreen native/build/scratch/check.bmp --width 1920 --height 1080
```

Latest work (phases 42.30–42.35, 44, 45, 46 and 47; details in the Work State sections below):

- **New-game intro cutscenes + final actor placement (phase 47):** `CutTrack`
  now parses/action type 42 PlayMovie (`CutTrack.movie`, field `0x166C`), and
  `dao-area-view` decodes `.bik` video/audio through FFmpeg (libswscale) to
  draw the movie full-screen over the cut timeline (second PlayMovie track
  supersedes the first; SpeakLine VO suppressed during movie, subtitles kept).
  Verified pixel-identical to `ffmpeg` frames at `game_intro`/`game_introduction`
  (t=25) and `hn_intro_pt01` (t=10), and 3D courtyard renders after 27.67 s.
  New `--cut-once` stops at cut duration; `dao-game` New Game now plays
  `game_intro.cut` then the origin cut (`bhn100cs_intro.cut` for Human Noble,
  plus Mage/Dwarf Noble/Dwarf Commoner mappings), then starts gameplay with
  `--apply-cut-final`, applying bound creatures' stage-transformed
  FinalPos/FinalOri (father, Arl Howe, two guards) to ARE rows; both save
  writers sync moved creature/placeable rows into saves.  Verified real Hero
  slot save + `bhn100cs_intro.cut` produced a save with father at
  (-41.27,-5.62,0.40), Howe (-37.72,-4.18,-0.02), guards (-37.20,-5.24,0.06)
  and (-37.31,-3.59,0.01).  Wiring starts both passes and returns to
  gameplay; full ~4min run not played to completion in-session.  Docs:
  `docs/native/phase-47-new-game-intro.md`,
  `docs/reverse-engineering/phase-47-new-game-intro.md`.  Validation:
  build clean, ctest 44/44, pytest 478 passed / 17 skipped,
  compare_cutscene 3,156/0 (542 V2.2 skipped), compare_cutplay 40/0.
  **Follow-up (same phase):** cut animation playback keeps zero-duration
  (`Start == Stop`) base clips active from their Start (plus ambient fallback
  for cut actors), fixing the father T-pose in `bhn100cs_intro.cut` (renders
  t=30/40/50 normal); dialog line action (12209) and conversation-end action
  (12003) plot GUID/flag/value/script fields are parsed, canonical-digested
  and applied on `NTRY` play and chosen/auto `RPLY` replies, so Duncan's exit
  reply sets `BHN_TALKED_TO_DUNCAN` (and father line62 sets
  `BHN_TALKED_TO_FATHER`); `dao-area-view --opening-talk <tag>` auto-starts
  Duncan's conversation after `--apply-cut-final` (log starts `talk:
  bhn100cr_duncan`, cut line strref 25781); `Esc` skips a `--cut-once` pass
  (`cut playback: skipped with Escape`), verified skipping both intro cuts in
  `dao-game`.  Validation: ctest 44/44, pytest 478/17, compare_dialog 50/0,
  compare_cutscene 80/0, compare_cutplay 40/0.  Details in phase-47 docs
  "Follow-up" sections.
  **Follow-up 2 (same phase):** cut clip records now persist until a later
  non-additive animation track removes them, fixing the double doors
  (`bhn000ip_door_double` becomes an animated two-leaf rigid body; offscreen
  t=27.8 partly open) and Bryce's idle→hands-behind-back snap; `end_dialogue_cut`
  now applies every bound creature's stage-transformed `FinalPos`/`FinalOri`
  when a line cut is destroyed (Duncan `25781_m.cut` moves father/Howe/Duncan
  to (-38.20,-9.01,0.02)/(-37.22,-9.13,0.02)/(-37.91,-8.57,0.02) and persists
  the ARE rows); cut debug HUD added via `--cut-hud`, `DAO_CUT_HUD=1`, or
  `H` during playback (time, camera tag/slot/FOV, every actor's pose/clip/
  weight/visibility/position/map/speak).  Validation: ctest 44/44, pytest
  478/17, compare_cutscene 80/0, compare_cutplay 40/0; dummy-SDL Duncan
  opening-talk logs three `dialog cut-final` placements.  Details in
  phase-47 documentation "Follow-up 2" sections.
  **Follow-up 3 (same phase):** Human Noble no longer runs `bhn100cs_intro.cut`
  as a separate cut pass; `dao-game` launches gameplay with
  `--opening-talk bhn100cr_father --opening-talk-next bhn100cr_duncan`
  (area script AREALOAD_SPECIAL auto-starts Teyrn Bryce root61, whose line61
  cut is `bhn100cs_intro` and line62 cut is `26080` where the PLAYER appears),
  then queues Duncan's root78 (`25781_m.cut`) so the two Human Noble halves
  play back-to-back in one loaded area with no loading between them.  Added
  `--opening-talk-next`/pending-talk queue and `Character::set_position`
  (Jolt/Null) so dialogue line-cut FinalPos moves the walking capsule too and
  the player no longer snaps back on first movement.  Verified with scripted
  dummy-SDL runs: line61 -> final placements -> line62 -> PLAYER capsule
  (-37.74,-12.40) -> embedded cuts -> `talk: end of conversation` ->
  `opening talk: auto-starting bhn100cr_duncan` -> line78 cut/placements,
  and W movement from the new position (`travelled 0.30 m final
  (-37.57,-12.15)`).  Validation: ctest 44/44 (added physics teleport tests),
  pytest 478/17.  Details in phase-47 docs "Follow-up 3" sections.
  **Follow-up 4 (same phase):** Castle ambient patterns are read from each
  ARE creature placement's own VarTable (`AMBIENT_ANIM_PATTERN`): Duncan 19
  arms_crossed, father 34 hands-behind-back, Howe 11, guards 24/28/29, etc.;
  the old `cs_crowd` hash fallback is replaced by `mh_m.p.ani` for missing
  pattern 0, fixing Duncan's background arms-crossed pose in the first cut
  and the repeated small step-back idle.  Dialogue line cuts now reuse the
  standalone cut pipeline: `--cut-role` preloads hidden `CamFollowSoldier` /
  `GatesSoldier` (`bhn100cr_guard`) bodies and the line-cut loader builds
  cut-animated door leaves (`bhn000ip_door_double` / `PLC_DbFerDrB_01_0`),
  hiding the ARE door during the cut, so the Human Noble line 61 cut has its
  soldiers and opening doors again (`actors=17 bound=6` with all creatures).
  `DialogSession` implements `ConversationLineSkip` (12214): line 63 runs its
  action but is not displayed, auto-taking its empty reply, so Howe's 26081
  is not spoken twice.  Line 78's stop now resolves to Duncan's arms-crossed
  ambient base instead of the arms-down `crbck01` pose.  Validation: ctest
  44/44 (added dialog-session skipped-line test), pytest 478/17,
  compare_cutplay 10/0, compare_cutscene 0 mismatches.  Details in phase-47
  docs "Follow-up 4" sections.
  **Follow-up 5 (same phase):** the black opening of `bhn100cs_intro.cut` was
  the cut's `da_colorfade` drawn over the Bink movie; the movie-only engine
  render path now skips the fade while a movie frame is drawn (interactive
  line 61 frame brightness rises 2.4 → 35.7 → 60.5 by t=1.0 s).  Standalone
  `--cut` and `--apply-cut-final` resolve a cut stage against the current area
  when the cut's area field is empty, so `25353_m.cut` (`bhn100st_cook`) no
  longer renders at the origin.  The interactive host now runs
  `gen00tr_talk` triggers from merged ARE+.utt variables (plot active/inactive
  gating, speaker, override, repeat-once, plot sets), opening the speaker's
  conversation; `--plot <guid> <flag>` and `dao-trigger-run --plot` set plot
  flags for testing.  Verified with `bhn100pt_cook` flag 6 at
  `bhn100tr_cook_after_dog`: the larder trigger starts cook line 52 and
  `25353_m.cut`, whose GAD walk-in walks the player/dog into the kitchen;
  `dog00cr_main` line 200 `25693_m.cut` is the related world-space walk-in.
  Validation: ctest 44/44, pytest 478/17.
  **Follow-up 6 (same phase):** skipping a running dialogue line cut with Esc
  used to close the conversation and clear the queued opening talk, dropping
  the player-appearance cut (26080) and Duncan cut (25781_m); Esc/Space now
  skip only the running cut while the chain continues, and Esc closing a
  conversation keeps the queued Duncan talk.  Verified line 61 skip → line 62
  immediately → line 89 end → `opening talk: auto-starting bhn100cr_duncan` →
  line 78 cut.  Loading time: parsed container entry tables are cached by
  path+size+mtime in `container.cpp` (avoiding double full-table reads per
  resource), room `.phy` collision scenes are cached per model, material
  MAO/DDS batches load on up to 8 threads, and the movie-only `game_intro.cut`
  pass runs with `--creatures-only --limit 0` (skipping full area loading).
  Measured `bhn100ar_castle_cousland`: room load 3,269→683 ms, materials
  ~2.9→~0.6 s, interactive startup ~15.3→~2.5 s (limit 4), intro-pass loading
  3,753→867 ms.  Validation: ctest 44/44, pytest 478/17.

- **Area viewer module split (phase 48):** reusable viewer subsystems moved out of
  `native/tools/dao-area-view.cpp` into `native/src/viewer/` (audio/movie, LookAt,
  material/DDS, effects, scene geometry + Accumulator, appearance/face shading, room
  layouts, camera, character lighting, collision + walk body, triggers/doors,
  actors/door bodies, player body, dialogue/talk tables, HUD/cut overlays, input replay).
  The tool keeps CLI/area loading and `run_area_view` orchestration; CMake compiles the
  modules as separate units in `dao-area-view-lib`.  `dao-area-view.cpp` dropped from
  17,610 to ~10,000 lines; details in `docs/native/phase-48-viewer-modules.md`.
  Follow-up moved CLI options (`viewer/options`), ambient/idle pattern resolution
  (`viewer/ambient`) and cut lookup helpers (`viewer/cut_binding`) out as well;
  `dao-area-view.cpp` was 9,438 lines, then the cut face resolver, pose/layer
  binder, LookAt simulation runtime and cut weapon spawner moved into
  `viewer/cut_binding`, bringing it to 8,600 lines.  The 1,588-line interactive
  event loop then moved to `viewer/interactive_loop.hpp` as a template over an
  `InteractiveContext` of reference fields bound to `run_area_view`'s state;
  `dao-area-view.cpp` is 7,511 lines.  Remaining in the shell: CLI validation,
  area/entity loading, cut role-setup state machine, dialogue/menu lambda wiring
  and frame presentation.  Validation: clean build, ctest 44/44, pytest 478
  passed / 17 skipped, interactive smoke 0 (including simulated F mode toggle).

- **In-game pause / save / load / exit menu (phase 46, updated):** `Esc` in the area
  viewer opens the `mainmenu.gfx` pause menu over the paused live frame. Pause
  hit-testing uses the authored 294x57 plaques and Scaleform topmost-depth
  order; PC starts with no focused item (first arrow picks Resume, navigation
  clamps, no wrap). Save/load rows use the 500x352 mask, 32 px OptimizedList
  stride, authored HitArea rectangles and 300 ms double-click; labels/date/
  Last played follow SaveLoadProxy and DateTimeLocalization. Save-name and
  exit popups use the popuplayer DiagPop_2_m layout with baked art and
  localized strings. `save_menu_layout.hpp` records the extracted rectangles;
  details and source hashes are in `docs/native/phase-46-pause-menu.md` and
  `docs/reverse-engineering/phase-46-pause-menu.md`. Latest validation:
  ctest 44/44, pytest 478 passed / 17 skipped, plus headless `DAO_SIM_INPUT`
  @x/y click/hover runs (commit `054225f`). Load-save relaunch now recreates
  the SDL window per viewer/loading pass (no crash after a saved New Game);
  Escape from Save/Load closes all menus; see phase-46 docs sixth playtest.
  **From-scratch New Game saves**
  now write a complete `SAVE V1.1` GFF4 + `SVMT` `.met` (build 13263, 1,193
  plot flags, live ARE objects, typed save name) via
  `build_save_bytes/write_new_save` in both Python and C++ (byte-identical;
  fixture FNV64 locked); headless save/load replay verified (`Slot_1`,
  122,384 bytes, 57/57 creatures restored).
- **Pause button art and state, MangoHud load fix, character saves (phase 46,
  latest):** the RollOver tween brightens plaques, and the gold outlined
  `MainMenu_I20` plaque now appears on hover and keyboard focus as well as
  while pressed; labels stay `#ceb874`.  Held clicks follow `PushButton.as`
  (action on release; roll-out cancels).  Escape from Save/Load closes all
  menus; the next Escape opens Pause again.  In-game Load crash fixed:
  systemd coredumps showed `SDL_CreateRenderer` entering MangoHud's OpenGL
  hook (`eglGetProcAddress`) after a Vulkan viewer, and a persistent SDL
  renderer sharing the Vulkan window crashed inside SDL3
  (`SDL_RenderSetLogicalSize`); `dao-game` now presents loading screens and
  the returned main menu/save screen through a Vulkan overlay
  (`VulkanOverlay`, fullscreen textured quad) once the startup SDL renderer
  is released, so no SDL renderer is created or used after Vulkan.  Baked
  `title_enabled` ungreyed
  Load Game is selected whenever saves exist.  New Game allocates a fresh
  `Characters/HeroN` folder passed as `--character`; saves are stored and
  filtered per character (in-game Load Game only shows the current
  character).  `dao-game` passes `--walk`, so sessions start in walk
  character mode, not fly (F still toggles).  Headless runs confirm hover/
  held outlines, enabled/dimmed title, repeated loads under MangoHud Xvfb,
  Exit Game -> main menu cleanly, `camera mode: walk`.  `dao-vulkan-tests`
  locks mutable UI texture revision/resize re-upload.  Found while
  verifying against the files: `dao_port/gfx.py` `_apply` dropped
  PlaceObject2 move color transforms.
- **Save-select menu layout (phase 45.6):** Load Game now opens a save-select
  screen built from `saveload.gfx` coordinates/labels: title top right, save
  list left with gold gradient selected row, screenshot thumbnail from
  `screen.dds`, player name/class icon, metadata (Location / Time played /
  Last played), story paragraph, and Switch Character/Load Game/Delete
  Save/Cancel buttons on the 1920x1080 title backdrop.  `dao-game` uses it
  from `LoadGameButton`; Up/Down selects, Left/Right/Tab cycles characters,
  Enter loads via `--load-save`, Esc returns.  `--load-menu`/`--focus` added
  for headless tests; `bake_menu --mode start` also bakes the save art.
  In-game paused-game backdrop is supported by `SaveMenuRenderer` but the
  viewer pause menu itself is not wired yet.

- **Portable saves (phase 45.5):** default save root is `<repo>/saves`
  (Documents-shaped `Characters/<name>/<name>.xml` + `Saves/<slot>/`),
  resolved by walking up to `PROJECT_STATE.md`; `DAO_SAVES` overrides the root,
  `dao-game` also honours `DAO_DOCUMENTS` / `--documents`.  `saves/`, `*.das`,
  `*.das.met` are gitignored.  `dao-saves` defaults to it and has
  `--print-root`; `dao-save --portable-slot <character>/<slot>` imports/writes
  into it (copies `.met` + character XML); `dao-area-view --save-slot
  <character>/<slot>` writes runtime state there.  Verified via `DAO_SAVES` in
  scratch: Aedan identity import, XML copy, 2 listed slots, viewer save, game
  discovery.  Existing Proton saves untouched; import on demand.

- **Save-slot discovery + `dao-game` loading (phase 45.4):** `CharacterXml`
  parses `Aedan/Aedan.xml` (Hero lacks XML; fallback name from `.met`),
  `discover_save_slots` finds 23 slots (2 Aedan + 21 Hero), `dao-saves` /
  `compare_saves_discovery.py` match 25 canonical lines exactly.
  `dao-game --load-save <das>` launches the viewer with a real save;
  `--documents` / `DAO_DOCUMENTS` discovers saves and Load Game launches the
  newest slot (status `Load Game: Character/Slot`); dry-run verified.

- **Save writer + saved creature restore (phase 45.3):** viewer applies saved
  creature rows (57/57 on Aedan); Python/native `patch_save_bytes`/`write_save`
  patches existing GFF4 saves (player pose, party ids/money, plot words,
  placeable states, creature pose/active/rank/group/team) while preserving
  templates/layout; unchanged model round-trips byte-for-byte on 4 real saves.
  `dao-area-view --load-save ... --save-out <das>` writes current player yaw/
  position, plot words and door states plus copied `.met`; verified Aedan
  AutoSave moved to (-30,5) produces a parseable 359,404-byte save.

- **Real save reader + --load-save (phase 45.2):** fixed GFF4 fixed-struct
  `tlkstring` decoding (8-byte strref + relative UTF-16 pointer), added
  Python/native `savegame` readers for raw GFF4 `SAVE V1.1` `.das` + `SVMT`
  `.met` + `Psav` `Profile.dap`, and `dao-save`/`compare_savegame.py` tools.
  Four sampled user saves (Aedan Auto/Quick, Hero Slot_1/Slot_21) match 0
  mismatches across 1,129/1,131/11,011/12,810 canonical lines; all 23 local
  saves parse. `dao-area-view --load-save` seeds area, player pos/yaw/
  placeholder template, saved plot words and door open/locked/useable state;
  Aedan AutoSave renders Castle Cousland at (-37.9,-10.0). `Profile.dap`
  has profile/addin/offer lists only, no save references; character XML is
  per folder. Docs: phase-45-persistent-state.md.

- **Persistent-state foundation / real plot tables (phase 45.1):**
  `plot_table.py` and native `plot_table.{hpp,cpp}` load all shipping `.plo`
  (`PLTS V1.0`) resources: 1,193 plots parsed, 186 protected V2.2 addin
  resources skipped; comparator `compare_plot_table.py` matches 0/0. `PlotState`
  holds the engine's four 32-bit flag words per GUID (bits 0..127; flags above
  127 read host-computed values because plot scripts are not executed yet).
  `GameState.plots` and both VMs now implement `GetPartyPlotFlag` (660),
  `SetPartyPlotFlag` (661), `GetPlotEntryName` (665, plot name strref),
  `GetPlotResRef` (742), `GetPlotFlagName` (743), `GetPlotFlagRewardId` (181)
  and `GetPlotGUID` (853). The viewer loads the real plot table and uses it
  for dialogue conditions and trigger/placeable scripts; the character-creation
  plot flags 256..263 stay host-computed from `--player` /
  `--hero-gender|race|class` (they are >127 and script-driven). Docs:
  `docs/reverse-engineering/phase-45-persistent-state.md`,
  `docs/native/phase-45-persistent-state.md`. Validation: ctest 42/42,
  pytest 469/17, compare_plot_table 1193/0, compare_dialog 200/0,
  compare_cutplay 30/0.
- **Dog cut stage placement fix (phase 44.40):** `dog00cr_main.dlg` line 200
  (`25693_m.cut`) has an empty cut StageResRef but line stage tag
  `zz2p_100_dog`; engine `SetStageByTag` returns immediately when the cut has
  no stage resref, leaving identity placement, while the viewer used the line
  tag to look up `zz2p_100_dog`'s area placement and transformed world-space
  cut/camera coordinates off-map (beige void). Stage lookup/load is now
  gated on both cut stage resref and line stage tag; line 200 renders the
  kitchen room with camera (-64.95,41.44,4.36); line 201 with
  `dog_intro.stg` still renders. Docs: phase 44.40.
- **All-dialogue/all-cut pose audit (phase 44.39):** added read-only
  `src/dao_port/cut_audit.py` + `native/tools/audit_cuts.py` (parallel,
  JSON/TSV, skips protected V2.2) covering every `.cut` and `.dlg` embedded /
  CUTR cut. Full sweep audited 3,156 cuts, 1,754 dialogues, 32,534 embedded
  cuts, 288,431 actor slots, 35,306 cubs: 92,216 `pose == -1` (all handled by
  shared ambient fallback; mostly camera/master), 384 authored empty cubs
  (skipped node checks), 4 missing pose ids (`pose_100`/`pose_134`),
  382 missing transition nodes (authored; engine clears them), and 14,417
  unbound-actor candidates split into 9,808 `.utc` templates, 3,891 helper
  actors, 167 non-creature placeables, 551 genuinely unmatched tags.
- **Cut actors with `pose == -1` keep ambient idle (phase 44.38):** the
  bind-pose/A-pose seen in Duncan's wide hall shot (dialogue line 78,
  external cut `25781_m.cut`) came from actors whose cut pose is `-1`
  (`OWNER` Duncan and `bhn100cr_father`; that line's `bhn100cr_arl_howe` has
  pose 0). `EC::Cutscene::Actor::UpdatePose` returns immediately when
  `!usesPose` (`usesPose = pose != -1`), leaving the mapped creature's
  ambient blendtree playing; the shared layer mixer now uses the body's
  ambient idle clip as a looping base layer for pose `-1` (and as fallback
  when a named pose node is absent from the cub), fixing the class for all
  conversations/cuts rather than per scene. Added
  `--talk-node`/`DAO_TALK_NODE` and `DAO_LAYER_DEBUG` QA hooks; verified
  line 78 renders arms-down ambient idles. Docs: phase 44.38.
- **Hover glow, talk range, persistent head LookAt (phase 44.37):**
  hovering a walk-mode NPC applies the engine's exact friendly glow
  (`{120,100,50}/255`, hostile `{130,40,40}/255`; `CCCreature::SetGlow`) via
  the character shader's `mml_vTintColor` formula
  `(1 - tint.a) * saturate(colour / (1 - tint.rgb))` (CTAB c29/c48), implemented
  in `DrawItem.glow` on both software and Vulkan. Right-click conversation now
  requires the player within 3.0 m of the NPC (the engine's
  `StartConversationStart` stop distance `max(3.0, radius + 1.0)` with default
  radius 0.6); farther clicks print `talk: ... is too far` and do nothing.
  The creature's `LookAt`/head-tracking state persists across dialogue line
  cuts instead of resetting at each line (`Actor::Reset` only resets neutral
  when there is no conversation participant); `DAO_LOOKAT_DEBUG=1` shows
  line-11 `state=1` carried from line 0. Docs: phase 44.37 in the two phase-44
  files.
- **Dialogue graph roles and smooth line transitions (phase 44.36):**
  `.dlg` node kinds (`NTRY` spoken entry / `RPLY` reply) are parsed and the
  `DialogSession` is role-aware. `RPLY` nodes are never shown as lines or
  choices: an empty `RPLY` such as Duncan node 223 routes to its first
  available `NTRY` child, so the son/daughter "If I might be so bold…" lines
  are spoken by `bhn100cr_duncan` (male: "your son"/"my sons"; female: "your
  daughter"/"my daughter"), not offered as player choices. Conversation pose
  state (`poseId`/`poseTime`) persists across line cuts as in
  `Cutscene::Actor::UpdatePoseTransition`, so consecutive same-pose lines
  continue the looping pose clip instead of resetting and pose changes blend
  through `transition_<prev>_<cur>`. `DAO_POSE_DEBUG=1` logs carried
  pose clocks. Docs: phase 44.36 in the two phase-44 files.
- **Plot/continuous dialogue UX (phase 44.35):** `.dlg` line conditions
  (12208 plot GUID/flag/test/script) now filter replies and roots through
  `DialogSession`; the viewer populates `gen00pt_class_race_gend` from
  `--player` / `--hero-gender|race|class`, so a male hero sees "Your
  daughter is interested in me?" and a female hero "Your son..." (and the
  matching Delilah/Thomas line-11 replies). Single empty replies and terminal
  lines auto-continue (`TakeReply(0)` / `TakeReply(-1)`), so Arl Howe lines
  12→16→17 play without Space/T. The held line cut keeps its clock advancing
  past `CutsceneRunTime`, so `pose_<N>`/.dlb loops and ambient NPC loops keep
  animating while replies wait. Docs: phase 44.35 sections in the same two
  files.
- **Walk conversation UX (phase 44.34):** hover over a walk-mode creature shows
  its name via the Floaty layer (`FloatyStats`, game body font `Dragon Text`,
  rank colour from `creatureranks.gda`, no box); right mouse button starts that
  creature's conversation (RMB = `PerformPrimaryAction` in the decomp input
  map; `T` remains debug). The dialogue box no longer has a speaker header:
  `conversation.gfx` draws the current line on top over a 50 % black strip
  and up to six replies at the bottom-left over a 50 % black band (Dragon Text,
  `#ceb874`, outline). `--subtitles 0|1|2` selects none / conversations /
  conversations+ambient; with subtitles off a voiced line hides and returns
  after 5 s (`Conversation.as::OnNPCLineFinished`). The viewer now loads
  `nogard.ttf` / `nogard_text.ttf` from `gui.erf` (`FontFace::load_bytes`).
  Docs: `docs/native/phase-44-cutscene-playback.md` phase 44.34,
  `docs/reverse-engineering/phase-44-cutscene-playback.md` phase 44.34.
- **Area transitions load the destination** (`DoAreaTransition`): both VMs now
  have the stack/self fixes and the engine calls `placeable_core` and the
  transition scripts use (`GetPartyLeader`, `GetArea`, `IsHero`, `GetPlaceableAction`,
  `GetMainControlled`, conversions, deterministic `Random`, etc.);
  `run_placeable_use_script` runs USE event 14 with creator = hero, self = the
  placeable. `dao-area-view --use <tag>` and interactive `E` run the script;
  `--waypoint <tag>` spawns at the destination ARE waypoint. `den360ip_to_alienage`
  (compound door) exits at `den300wp_from_compound` beside the compound doorway;
  `den360ip_to_map` is the world-map exit and still uses the `wmw_den_alienage_ne`
  gate waypoint until world-map travel exists. Data/hashes:
  `docs/reverse-engineering/phase-43-area-transitions.md`.
- **Debug-only noclip:** `--debug` unlocks `N` (fly through objects, no collision/nav,
  `E` still uses), `--debug-noclip` starts active. Normal play has no noclip key.
  `--player` omitted now prints a note explaining the camera starts at the first
  placed creature instead of silently looking like a slave in a cell.
- **Lifecycle fixes:** standalone `dao-area-view` now reuses one SDL/Vulkan window
  across areas like `dao-game`, releases the Vulkan backend before any SDL window
  teardown, and clears `door.collision_bodies` whenever the Jolt world is rebuilt
  (toggling noclip off) so a later door open never removes stale body ids and crashes.
- **VO lip-sync and cut playback in the viewer (phase 44.4):**
  `ActionSpeakLine` (23) / `ActionAnimateFace` (44) now drive FaceFX
  (`src/dao_port/facefx.py` and `native/.../facefx.cpp`, BIOE 1710 `.fxa` /
  `.fxe`, shared canonical digests and `dao-facefx` / `compare_facefx.py`).
  The `.mmh` field `6248` names the face blueprint (`humanfemale.fxa`,
  `humanmale.fxa`, ...), the viewer binds it to the skeleton from `Neck` /
  `headBase` / `mouthBase` and applies evaluated bone poses; interactive
  `--cut ... --interactive` plays the cut loop with voice from the loose FSB
  bank decoded by FFmpeg (MP3), subtitles (`--cut-subtitles`), stripped
  `fa_head_move`/`no_vo_in_game` fields. 32 FaceFX parity pairs 0 mismatches;
  `compare_cutplay.py` unchanged 0 mismatches; `113410_hannah_bless.cut` audio
  `113410_m.wav` decodes to 513,792 stereo 48 kHz frames, peak 16947.
- **Cutscene playback data path (phase 44):** `.cut` now decodes the complete
  action-track schema (top-level area `0xbc2`, `0x1399` `.stg` stage, FPS,
  resources; actor origin/final transforms and mapping tag; action types 4
  PlayAnimation, 11 MakeActiveCamera, 13 CameraFOV, 17 MoveSpline, 18 Rotate,
  23 SpeakLine, 25 JumpToPlace, ... with clip/speed/offset/weight curves, named
  FX params, camera ids, strrefs). The `.stg` (`STG V1.0`) reader supplies named
  placements/cameras; the ARE stage object gives the stage's world placement.
  `CURV` evaluation is exact (base value/clamp/key epsilon; kind 0 cubic Bezier
  by 20-step bisection eps 1e-5, kind 1 linear, kind 2 step, float32).
  `cutscene_playback.py` / `cutscene_playback.hpp|cpp` sample at `t`: active
  camera + FOV, actor world transforms (origin + MoveSpline/Rotate; JumpToPlace
  override; JumpToCamera `.stg` camera rig override; stage transform), active
  animation clips (cub node name, clip time
  `speed*clamp(t-start,0,stop-start-0.001)+offset`, weight curve/100), with a
  shared digest (`dao-cutplay`). `dao-area-view --cut <cut> --cut-time T` now
  renders a headless cutscene frame: authored camera/FOV, rooms+props on, cut
  actors matched to area creatures by tag, transforms overridden and clips
  posed through weighted per-channel layers; role actors are spawned via
  `--cut-role <tag>=<utc>` (`--player <utc>` alias for PLAYER). 113900.cut
  frames: t=1 MCU Lloyd front from the `lloyd_pc_mcu` rig, t=2.5 full-body
  clip, t=3.1 `cam_pc` over-the-shoulder two-shot with PLAYER template, t=4
  wide `cam_flee`. Parity: `compare_cutscene.py` 120/120 cuts,
  `compare_cutplay.py` 60 cuts × 5 times + stage digests = 0 divergences;
  `ctest` 40/40, `pytest` 439. Docs:
  `docs/reverse-engineering/phase-44-cutscene-playback.md`,
  `docs/native/phase-44-cutscene-playback.md`.
- **Known script gaps:** world-map travel and plot gating (`GetPlotEntryName`, 665)
  are still open; normal door `EventScript`s (`placeable_core`) stop at unimplemented
  `GetCurrentScriptName` (145) but doors open normally. Tests: `ctest` 40/40,
  `pytest` 431, VM parity 253/253.

Next steps, in order:

1. ~~`dao-physics-probe`: dump `.phy`/`.opf`/`.arl` to JSON and compare with the
   oracle (phase 42, step 1).~~ **done** — `dao-physics-probe` +
   `compare_physics_probe.py`, parity in `lak401d` and `den510c` (phase 42.1).
2. ~~`dao::physics::World` interface with a null backend + Jolt backend (step 2).~~
   **done** — Jolt vendored (MIT), null/Jolt backends, hermetic box-fall
   test (phase 42.2).
3. ~~Area static geometry in Jolt and the box test in `lak401d` (step 3).~~
   **done** — `dao-physics-drop` drops the box onto the collision floor and it sleeps
   within <1 cm of the oracle's `height_at` (phase 42.3). The "floor 1.256 vs 3.83" was
   a ramp + two coordinate systems, coherent since phase 39.2.
4. Character controller with `CharacterVirtual` (step 4) — **done**:
   `Character`/`add_character`, Z-up capsule, ramp/wall/edge tests,
   `dao-physics-walk --to` following the nav route (phases 42.4/42.5), and the
   shell now walks on the capsule instead of `WalkGate` (phase 42.8).
5. Dynamic bodies per actor (step 5) — **done**: `dao-physics-walk --push`
   pushes a dynamic capsule (3.0 m on the clean floor at `(0, 235)`), and
   `dao-physics-actors` loads the 79 real creatures of
   `urn200ar_ruined_temple` from their body-part `.phy` into dynamic compound
   bodies (1,437 shapes) and pushes an ash wraith 0.83 m (phase 42.7). Placed
   props are resolved too (phase 42.9): 64 placeables / 128 shapes enter the
   world as static bodies in the shell (5,318 bodies) or as dynamic compound
   bodies with `dao-physics-props --dynamic`. PhysX `skinWidth` is 0.05 in the
   `.opf` data, equal to Jolt's default convex radius (phase 42.10). Next:
   decide how scripts/gameplay react to physics (the player is still a camera
   capsule, not a creature).

## Objective

Build a native, cross-platform reimplementation of Dragon Age:
Origins Ultimate Edition, initially for Linux x86_64 and later Windows
x86_64, using the legitimate installation provided by the user only as a source
of reference and data.

## Requirements

- The original game installation is strictly read-only; never modify,
  rename, delete, replace or create files inside it.
- Do not distribute executables, DLLs, assets, saves or proprietary dumps.
- Do not run DLC installers as part of the port.
- Keep the original code separate from the proprietary implementation.
- Use REA/Ghidra for reverse-engineering facts.
- Validate changes with tests and against the local installation.
- Preserve compatibility with Addins, Offers, DLCs, saves and mods once the
  runtime is implemented.

## Decisions

- First target: Linux x86_64.
- **Physics**: ready-made engine, not rewritten. **Jolt Physics (MIT)** as the solver, fed
  by our readers of the game's cooked data (`.phy` GFF4 `PHY V0.1` with chunks
  `NXS`/`MESH`, `.opf`, the `NXUSTREAM` blob of the `.arl`) — no current PhysX reads that
  2.8 serialization, so the reader is ours anyway. PhysX 5 (BSD-3) stays
  documented as an alternative; its advantage (GPU/CUDA) does not solve the measured bottleneck,
  which is rasterization. See `docs/native/phase-42-physics-and-state.md`.
- Future architecture: cross-platform core with Linux/Windows backends.
- REA: 6.9.0; Ghidra: 12.2; Temurin JDK: 25.0.5.
- The launcher and the Windows installers will not be ported literally.
- All analysis and catalog tools must open the original installation
  read-only and produce outputs outside it.
- The content catalog will be separate from the runtime.
- `AddInItem` and `OfferItem` are distinct types.
- `State` and `RequiresAuthorization` remain metadata; their full
  meanings have not been proven yet.
- ERF/RIM containers are handled by version and signature encoding.
- ERF V2.0, V2.1 layouts and the V2.2 structural table are confirmed for
  limited reading; protected payloads are not interpreted.
- Resource resolution applies layer, `Priority`, language, `Enabled` and Addin
  scope. Layer + `Priority` tie in 63.6% of the collisions and the
  remaining tie-break depends on the search order inside the package, still not modeled.
  **Update (phase 39)**: the engine does not use "priority 150" for patches —
  `/patch` is `0x40000000 | patch number` and `/override` is
  `0x40000000 | (patch + 499)` (xoreos, `dragonage.cpp`/`game.cpp`). Re-measure the
  7,795-name defect against this rule before touching the ordering.
- External reverse-engineering sources (DAODecomp, xoreos, nwnxee) serve only
  as **facts**: names, field ids, enums, constants. No code is copied;
  each reader is reimplemented and validated against the install. See
  `docs/reverse-engineering/phase-39-external-oracles.md` and `THIRD_PARTY.md`.
- **Project license: GPLv3** (user's decision, phase 39). That makes it possible to
  reuse **original** code from copyleft projects (xoreos, nwnxee) with a record
  in `THIRD_PARTY.md`. **Decompilation** code (DAODecomp, fnv_decomp) remains
  forbidden: the GPL/CC0 of those repositories does not reach the game binary.
  Caveat (phase 39): the restriction on copying code applies to **decompilations**
  (DAODecomp, fnv_decomp), whose license does not reach the game binary. Original
  code from a copyleft project (xoreos, nwnxee) is reusable **if** the project
  adopts GPLv3 — open decision; today the project has no license.
- Game media is **loose files**, not container entries: 57 `.bik`,
  2,449 `.fsb`, 2,417 `.fev` on disk (`Addins/*/core/data/movies`,
  `*/module/audio/{sound,vo}`) and **zero** in the container index. A directory
  source is missing in the resolver before video/voice. Decoding planned via
  FFmpeg (LGPL): `binkvideo`/`binkaudio` + `fsb` demuxer verified on the machine.
- The port is **C++20**; Python is the reverse-engineering and validation oracle and
  will not be embedded in the runtime.
- The migration to C++ is layer by layer: containers, GFF3 (`ARE`), GFF4
  (`ARL`/`RML`/`PHY`), `.opf`/`.phy`, resource index, area loader and
  only then renderer/loop.
- Container payloads are read in memory; V2.1 entries compressed with
  zlib are inflated, and protected V2.2 ones stay opaque until the
  protection layer.
- GFF3 validation compares an FNV-1a 64 digest of the whole tree per file
  between C++ and Python, plus the counts per object list.
- GFF V4.0 is read in two layers: structure (header, templates and
  field declarations) and values; the structure is validated by digest before
  decoding large lists.
- The GFF4 depth limit is 64 levels in both readers. The largest real
  depth in the installation is 37 (model hierarchies in
  `modelhierarchies.erf`); the limit is protection against cycles, not a limit of
  the format.
- PC formats were independently confirmed by the Xbox 360 recomp: GFF4
  `PC  ` little-endian with UTF-16LE strings, ERF V2.0/V2.2 with
  UTF-16 signature and 72/76-byte tables, V2.2 with encryption in
  `(flags >> 4) & 0xF` and compression in bit 29.

## Work State

### Completed

- REA configured in OpenCode.
- Ghidra 12.2 and JDK 25 installed and verified.
- `DAOrigins.exe` identified and analyzed with REA.
- Launcher and DLC installers analyzed statically.
- Addins/Offers catalog implemented.
- ERF/RIM header inventory implemented.
- Limited V2.0/V2.1 table parser implemented.
- Bounds validator and V2.0/V2.1 table index implemented.
- V2.2 metadata and structural table implemented without decryption.
- Resource candidate index implemented with explicit heuristic
  precedence for packages/packages_patch/modules/modules_patch/Addins/override.
- Real index: 225,128 unique resources, 309,667 candidates and 48,337 collisions.
- `abi_gxa.gda` case: present in `DAO_PRC_GIB`, `DAO_PRC_STR` and
  `packages/core_ep1`, all with the same uncompressed size (47,938). Since
  GIB and STR are independent campaigns, it looks like duplication between modules and not an
  override; confirming it would require comparing payloads.
- `ExtendedModuleUID` interpreted as an extended module, not just a dependency.
  Titles confirm it, e.g. `DAO_PRC_STR_EP1` = "Witchcraft (for Awakening)" with
  `ExtendedModuleUID=DAO_PRC_EP_1`. `Single Player` covers 16,122 candidates;
  `DAO_PRC_EP_1`, 36; independent campaigns are left with no destination.
- Complete container→AddIn mapping: 0 `addins` candidates without
  `content_module`.
- Attribute pool in the binary at `0x00AEC700`: `AddInItem` at `0x00AEC7C0`,
  `Priority` at `0x00AEC94C`, `single player` at `0x00AEC95C`,
  `ExtendedModuleName` at `0x00AEC968`, `ExtendedModuleUID` at `0x00AEC97C`.
  No absolute pointer to `ExtendedModuleUID` was found; the parser
  probably uses computed offsets or its own index.
- `modules/single player/singleplayer.cif` identified as GFF V4.0 type
  `CIF V0.1` (48,136 bytes), with `CMPN`, `VARS` and `RIM ` records and field
  data starting at `0x1F0`.
- GFF V4.0 layout implemented in `src/dao_port/gff4.py`: 16-byte
  templates, 12-byte fields, flags `0x8000` list, `0x4000` struct and `0x2000`
  reference, string lists and `generic` fields.
- `CIF` labels confirmed by the public GFF4 table and the xoreos reader:
  `RimTreeRootNode` (3290), `RimTreeRimList` (3291), `RimTreeChildList`
  (3292), `RimTreeNodeTag` (3293), `RimTreeNodeResRef` (3294),
  `ScriptVarTable` (17000) and `CampaignCIF*` (17100–17124).
- Campaign model in `src/dao_port/module_config.py`: start area
  `default_start_area`, `sp_module` script, 130 variables, 431 RIM nodes,
  238 areas, 152 unique environments and 191 unique layout RIMs.
- Each area points to an environment in
  `packages/core/env/<environment>/<environment>.rim` and a layout in
  `modules/single player/data/<layout>.rim`. Real resolution: 0 environments
  missing, 1 layout missing (`al_char_stage`, debug area) and 1 case
  mismatch (`Den201d` in the CIF, `den201d` on disk).
- Path resolution must be case-insensitive per component on Linux.
- Main hypothesis: override scoped by active module, not global. Needs
  confirmation in the binary.
- Separate layers in the index: `override`, `Addins`, `modules_patch`,
  `modules`, `packages_patch`, `packages` and `other`.
- There is no `override` directory in the installation; the layer is supported for
  future mods. There are real patches in `modules/single player/patch`,
  `packages/core/patch` and `packages/core_ep1/patch`.
- Per-layer collision report implemented.
- Candidate distribution: packages 139,277, Addins 85,568, modules
  74,177, packages_patch 8,131, modules_patch 1,351, other 1,163.
- Language detected in the path: 74,528 localized candidates; en-us 58,886,
  de-de 4,075, fr-fr 4,053, pl-pl 3,851, ru-ru 3,663.
- 4,153 collisions are only language variation; 4,092 disappear when collapsing
  the language segment, leaving 44,184 collisions unrelated to language.
- `select_for_language` and `--language` implemented as selection helpers,
  without asserting the engine's fallback order.
- `resolve_candidates` implemented: excludes `Enabled=0`, applies language and sorts
  by layer, `Priority` and path. Resolution without language: 176,791 resources with
  a single candidate and 48,337 with two or more. With `en-us`, 180,168 with one,
  44,198 with two or more, 762 without a candidate and 3,531 winners changed.
- FaceFX: 59,634 `*.fxe` candidates, all in `audio/vo/<language>/`. `_m.fxe`
  exists in every language (en-us 58,886); `_f.fxe` exists only outside
  en-us (289 names, all with an `_m` counterpart). The 762 resources without a candidate
  in `en-us` are `_f.fxe` without an English variant, not orphan resources.
- Current real validation: 10,506 supported tables, 309,667 valid entries,
  0 problems.
- Aggregated summary of `area_resources` over the 238 areas: 152 environments, 191
  layouts, 23,758 unique resources, 16,513 environment entries, 17,758 layout
  entries, 1,991 room RIMs, 2,338 `gpu.rim` variants and 212 `gpu.rim` without a
  room RIM. Runs in under 1 s.
- `ARL` mapped: GFF V4.0 type `ARL V4.0`, 13 templates (`AREA`, `SPT `,
  `WIND`, `ATMO`, `CLDS`, `ROOM`, `FBEP`, `FBE `, `SECT`, `SPHY`, `NAVI`,
  `ARPA`, `LSUB`). `AREA` points to `ARPA`, which points to `NAVI`.
- Selective reading in `gff4.py`: `read_gff4_selected` accepts `include` and
  `skip`, allowing the `ARL` metadata to be read without decoding giant lists.
  `read_gff4_bytes`, `read_gff4_selected_bytes` and
  `read_gff4_structure_bytes` allow payloads in memory to be analyzed without
  temporary files.
- 158 `.arl` read: 3,431 rooms, 157 with a `NAVI` grid; largest grid in
  `ost000c` (1,158 × 1,429 = 1,654,782 cells). In `lak100d`, the grid is
  1,012 × 1,062 and one list reaches 1,633,930 elements.
- `.rml` identified: GFF V4.0 type `RML V4.0`, templates `ROOM`, `UPAR`,
  `LMAT`, `MDL `, `SCAT` and `SPT `. The environment's main RIM contains one
  `.rml` per room/chunk (95 in `lak100d`); each `MDL ` names the model in
  `EnvModelFile`.
- `src/dao_port/resource_container.py` reads one ERF/RIM entry by name, in
  memory, with a size limit; `src/dao_port/room_layout.py` reads the metadata
  of a `.rml` without decoding scatter instances.
- `gff4.locate_list` locates a list block without decoding elements;
  `src/dao_port/navigation.py` reads the `NAVI` lists in bulk with `array.array`.
  In `lak100d`, `AreaGridData`, `AreaGridHeight` and `AreaGridRoomID` have one
  entry per cell (1,074,744).
- `NAVI` coverage: 157 of the 158 `.arl` have a grid; `den510c` has no pathfind
  export. Total of 28,423,059 cells; largest grid in `ost000c` (1,654,782).
  All lists match `columns × rows`. `AreaGridLinkID` is empty
  in every environment.
- Resolution of the `.rml` models through the global index: 6,027 RMLs, 129,499
  references, 8,906 unique models, 9,600 empty references. Only 113
  unique names (201 references) do not resolve, in 29 environments, mainly
  `_ll` suffixes and DLC props.
- Of the 608 rooms without their own RIM: 222 have an RML without model instances, 299
  resolve all models and 87 reference only `_ll` without a resource. No
  base model (`<room>.msh`) is missing.
- Room RIMs normally contain `.mao`, `.mmh`, `.msh` and `.phy` of a
  model. Example: `lak100d_0_1_0.rim` provides `lak100d_13_0.*`, referenced
  by the `.rml` of the same room.
- `gpu.rim` contains only DDS textures: lightmaps, `_a`/`_a2`/`_v` variants
  and LODs. `lak100d_0_1_0.gpu.rim` has 4 DDS; `lak100d.gpu.rim` has 80 DDS
  (~30.9 MB). There is no geometry in those containers.
- `.opf` is a PhysX `NxuStream2` collection (`NxuPhysicsCollection`,
  `sdkVersion=272`, `nxuVersion=103`) with `NxTriangleMeshDesc`,
  `NxShapeDesc` and groups. The XML ends with `</NXUSTREAM2>` and is followed by a
  binary "cooked" block. `src/dao_port/physics_scene.py` reads only the XML.
- `.opf` coverage: 132 files, 0 errors, 9,176 meshes, 1,464,248 vertices,
  2,506,410 triangles, 65,896 actors and 98,996 shapes (62,784 box, 24,751
  capsule, 9,176 mesh, 2,285 sphere). All actors are static
  (`hasBody=false`). Full read in ~7 s.
- `src/dao_port/collision_scene.py` composes `globalPose × localPose` and produces a
  `TriangleSoup` in world space, with groups and primitives. Each mesh is
  instanced once (9,176 instances, 2,506,410 triangles). In `lak100d`, the
  collision box (23.2..528.1, −1.0..528.7, −12.5..103.4) is contained in the
  extent of the `NAVI` grid; that holds for 116 of the 132 environments, and the 16
  remaining have only primitives.
- `AreaGridHeight / 16` corresponds to Z in world units: in the 116
  environments with triangle geometry, the `.opf` Z limits are within a
  few meters of `min/max(AreaGridHeight)/16` (48 within 1 m).
- `AreaGridData` only takes 1, 9 and 10 in the whole installation. In `lak100d`, the
  value 10 is flat floor, 9 appears in sloped/narrow bands and 1 in
  flat patches; the exact semantics have not been confirmed yet.
- `.phy` identified as GFF V4.0 type `PHY V0.1`: 10,838 files, 4,532
  with geometry, 6,774 `NXS`/`MESH` blobs and 169,788,434 bytes of blob.
- `NXS MESH` layout decoded: `NXS\x01` + `MESH`, version at +8, flags at
  +12 (8/10/18), scale at +16, vertices at +28, triangles at +32, vertex
  count at +36 (12 bytes) and indices after that; width `u8` up to 0x100 vertices,
  `u16` up to 0x10000, otherwise `u32`. `OPC\x01`/`HBM\x01` chunks are ignored.
- `src/dao_port/phy_scene.py` reads the 10,838 `.phy` without errors: 7,839 shapes
  (6,774 mesh, 958 capsule, 106 box, 1 sphere), 8,510,158 triangles and
  4,942,697 vertices. `6240` is `SHAPE_PARAMETER` (0.0 in meshes, 0.0017..0.02
  in primitives) and is not a geometric scale; `6076` is a PhysX build scale
  and is not applied either.
- `src/dao_port/model_collision.py` composes
  `T(room) . R(room) . T(model) . R(model) . S(model) . T(shape) . R(shape)`
  and places meshes and primitives in world space.
- Placement validated against the `.opf`: 584/584 model actors with 0.0 error in
  translation and rotation; 954/954 meshes with identical vertices (maximum error
  3.05e-05); raw `.phy` points = `.opf` byte for byte. The `.phy` is
  self-contained and composing `.phy` + `.rml` is equivalent to `globalPose ∘ localPose`.
- `src/dao_port/area_collision.py` joins the `.opf` static geometry and the `.phy` of
  all the area's models into a world `TriangleSoup`; `.opf` triangles
  keep the group, models get `MODEL_GROUP = -2`. Shared models
  are resolved through the global index (`packages/core/data/modelhierarchies.erf`)
  as a fallback for the environment's local index.
- In `lak100d`: 95 layouts, 1,684 model entries (383 without a file), 1,301
  instances, 218 models, 67,333 static triangles + 130,738 from the models =
  198,071, 1,588 primitives and 147 instances with an empty `.phy`; 0 models without
  `.phy`. In `den510c` (no `NAVI` and no `.opf`): 2,009 instances, 610
  models, 159,310 triangles and 2,183 primitives, with no error.
- `area_collision` validation over the 158 environments: 0 failures, 129,292
  instances, 32,919 with an empty `.phy`, 8,701,512 triangles summed, 145,082
  primitives and 124 model names without `.phy` (almost all `_ll`), in 847 s
  including the global index.
- `.phy` precedence: the 6,195 candidates from `packages/core/env` do not
  share a name with any `modelhierarchies.erf`; the 1,688 `.phy` name
  collisions are between modelhierarchies of modules/DLCs. The
  local-first order changes no result in core.
- `src/dao_port/area_scene.py` loads an area as `AreaScene`: `ARL` metadata,
  `NAVI` grid, room `.rml` and area collision. Accepts an environment name,
  directory, `.arl` or `.opf`; navigation and collision are optional.
- In `lak100d` the loader returns 95 rooms, 1,684 instances, 1,012 × 1,062
  cells and 198,071 triangles; in `den510c`, 513 rooms, 2,116 instances and
  `navigation=null` (area without pathfind, accepted).
- `src/dao_port/resource_manager.py` is the runtime-facing lookup: normalizes the
  name, applies layer, `Priority`, language, `Enabled` and Addin scope, and reads the
  winning payload from the container in memory. Exposes `Resolution`, `resolve`,
  `path`, `read`, `read_resolution`, `list_extension` and the CLI
  `dao-resource-manager`.
- Validation on the installation: 225,128 names, 48,337 with more than one container,
  30,767 tied in layer + `Priority` (63.6% of the collisions) and 17,570
  decided by layer/`Priority`. The ties are internal: 15,698 in
  `packages/core` (e.g. `anims.erf` against `abilities/bearform.rim`), 7,240
  inside the same Addin (texture packs `high`/`medium`, `core` against
  `module`), 6,854 in `modules`, 656 in `modules_patch`. No tie is between
  different Addins.
- Without Addin scope, `abi_gxa.gda` and `ace_arch01_0.phy` resolve to
  `Addins/dao_prc_gib`; with `--addin dao_prc_cp_1` they resolve to
  `packages/core_ep1/data`. The 19,090 `.phy` names in the index and the 3,488
  `.gda` were read without error.
- `DAOrigins.exe` is protected by the Steam DRM wrapper: `.text`
  (7.18 MB) has entropy 7.997 per 64 KB block, the entry point RVA
  `0x009ED2EE` is in `.bind`, and the stub copies 776 bytes from `0x00DEEAEC` to
  the stack with `rep movsd` before decrypting. The imports remain intact
  (d3d9, PhysXLoader, SpeedTreeRT, umbra, binkw32, fmodex...), which rules out a
  classic packer. Ghidra recovers only 120 procedures in `.text`.
- `src/dao_port/runtime.py` is the runtime skeleton: it keeps root,
  `ResourceManager` and area loader in the same object, builds the index a
  single time, records timings per stage and exposes the `dao-runtime` CLI.
- Real runtime validation: index with 225,128 names in 22.9 s; `lak100d` in
  8.5 s (95 rooms, 1,684 instances, 1,074,744 cells, 198,071 triangles) and
  `den510c` in 8.4 s (513 rooms, 2,116 instances, 159,310 triangles), both
  reusing the same index. Area without collision loads in 0.17 s.
- `src/dao_port/index_cache.py` persists the index as gzipped JSON outside the
  installation (`$DAO_PORT_CACHE`, `$XDG_CACHE_HOME/dao-port` or
  `~/.cache/dao-port`), with atomic writes, pruning to three caches and
  invalidation by fingerprint (name, size and mtime of each file).
  On the real installation: 3.3 MB for 309,667 candidates, 21.5 s to build against
  1.6 s from cache.
- `Runtime.load_campaign` reads `singleplayer.cif` (238 areas, 0.01 s) and
  `Runtime.load_area_by_name` resolves an area name to an environment directory
  via `locate_area_files`. The CLI gained `--campaign`/`--cif`.
- The area→environment relation is many-to-one: `lak100d` serves four areas
  (`arl100ar_redcliffe_village`, `zz_redcliffe_day_cutscene`,
  `cli100ar_redcliffe_village`, `epi200ar_players_funeral`). The layout RIM
  has no `.rml`; rooms and instances come from the environment RIM.
- `src/dao_port/gff3.py` reads GFF V3.2 (`ARE `, `V3.2`): 56-byte header,
  struct/field/label tables, field data blob and field/list indices.
  In GFF3, `DataOrDataOffset` is a direct field-table index when the
  struct has one field; with more than one field it is a byte offset into the
  field-indices table. List offset and field-index/list-index counts in the
  header are in bytes. The initial template reading revealed and corrected
  the earlier hypothesis that all struct offsets were bytes. Strings use a
  length prefix: `CEXOSTRING` = `u32` + bytes, `RESREF` = `u8` +
  bytes, `CEXOLOCSTRING` = `total_size`/`string_ref`/`count` + entries
  `(language, length, bytes)`, without NUL.
- `src/dao_port/area_objects.py` reads the layout RIM's `.are` and exposes
  metadata (`Tag`, `Layout`, `MusicPreset`, `NoTeleport`, `North`),
  variables and objects with position, orientation, `TemplateResRef`, `Tag` and
  specific fields (`RoomID1`, `Sound`, `Group`). CLI `dao-area-objects`.
- Validation of the `.are` under `modules/`: 605 files in 194 containers, 71,706
  objects (17,869 creatures, 16,004 placeables, 9,910 triggers, 12,988
  waypoints, 11,912 sounds, 3,023 stages), 151 distinct layouts and 0 errors in
  12.5 s.
- `Runtime.load_area_objects` resolves the `.are` through the layout RIM returned
  by `locate_area_files`; the `--objects` CLI includes the summary in the output.
- A sample of 12 areas from `singleplayer.cif` loaded without error, all with
  navigation and objects. Three with collision: `bhm100ar_tower_level_1` (1,882
  triangles, 7.5 s), `ran240ar_forest_ds_2` (55,932, 0.5 s) and
  `lot100ar_lothering` (119,028, 11.1 s). `brc501d` and `hrt000d` have no
  `.opf`; the collision comes only from the `.phy` and the runtime warns without failing.
- Native C++20 core started in `native/`: ERF/RIM container reader
  V2.0/V2.1/V2.2 (`native/src/content/container.cpp`), scanner
  `dao-container-scan` and 9 native tests.
- Native validation against the installation: 10,506 containers, 309,667 entries
  (V2.0 10,142/263,011; V2.1 18/730; V2.2 346/45,926), 0 errors in 0.65 s.
  Names, offsets and sizes were compared line by line with Python in
  samples of the three versions, with no differences.
- Native GFF V3.2 reader (`native/src/gff3/gff3.cpp`) with structs, fields,
  labels, locstrings, lists and all scalar types; repeated-label semantics
  the same as Python. One-field structs use a direct index into the field
  table; structs with several fields use a byte offset into the
  field-indices table, per table 3.3 of the BioWare GFF format. The previous
  implementation applied the second case to all and rejected valid offsets like 37.
- Payload reading per entry with zlib inflate for compressed V2.1 RIMs.
  V2.2 entries of `designerareas.erf` stay opaque (protected payload).
- `dao-area-scan` reads 680 `.are` (10,506 containers) and finds 81,220 objects;
  `modules/` reproduces the 605 files and 71,706 objects of the previous validation.
- FNV-1a digest per file compared with the Python oracle on the 680 `.are`,
  including nested structs, lists and locstrings: identical output.
- GFF3 fix validated after the single-field case: the 680 readable `.are`
  keep identical digests between C++ and Python; the 52 errors remain
  only the protected V2.2 `.are`. The Python read also decoded 6,399
  winning `.utc`/`.utp`/`.utt`/`.utm` templates; 868 V2.2 winners were
  kept opaque (420 UTC, 347 UTP, 95 UTT, 6 UTM). The templates show
  `LocName` as a locstring, not a generic `LocalizedName` field.
- GFF V4.0 structure reader (`CIF`/`ARL`/`RML`/`PHY`) with header,
  templates, field declarations, big-endian labels and flags.
- `dao-gff4-scan` reads 29,767 files (451,275 templates, 3,040,932 fields),
  ignores 2,359 entries that are not GFF4 and has no errors; the per-file digest
  is identical to the Python oracle on the 29,767 files.
- Native GFF V4.0 value decoder (`Value4`, `FieldValue4`,
  `Struct4`, `GFF4File`) with scalars, UTF-16/ASCII strings, talk strings,
  vectors, matrices, references, lists and inline/list/reference `generic`.
- `dao-gff4-values` reads 29,767 files, 1,547,144 structs and 6,784,384 fields,
  ignores 2,359 entries and has no errors in 20.5 s. The FNV-1a digest per file
  is identical to the Python oracle in all 29,767 files.
- The GFF4 depth limit went from 32 to 64. The 50 `.phy` of
  `packages/core/data/modelhierarchies.erf` and
  `packages/core_ep1/data/modelhierarchies.erf` failed equally in Python
  and C++ (`generic nesting exceeds the depth limit`); the greatest depth
  measured is 37 (`c_mtenclea_0.phy`). With 64, the 50 pass and the sweep
  has no errors.
- Facts from the Xbox 360 recomp recorded in
  `docs/reverse-engineering/phase-9-xbox360-recomp.md`: PC formats
  (GFF4/ERF/CURV/mesh/model/DDS), engine behavior (lookup by label
  with defaults, listable `override`, occlusion query flag, presentation
  interval, options table) and what does not apply to the port.
- All 346 V2.2 containers in the installation have flags `0x21`: encryption
  `2`, no compression. They are under `Addins/` and explain the 52 opaque `.are` as
  encrypted DLC content, not zlib.
- Native physics layer in `native/src/physics/`: minimal XML parser
  (`native/src/xml/xml.cpp`), pose math (`pose.cpp`, 3x4 row-major
  pose, normalized `(x,y,z,w)` quaternion), `.phy` reader
  (`phy_scene.cpp`, GFF4 `PHY V0.1` + `NXS MESH`) and `.opf` reader/converter
  (`opf_scene.cpp`, `NxuStream2`, actors, shapes and world `TriangleSoup`).
- `dao-phy-scan` reads 19,451 readable `.phy`, ignores 2,359 V2.2 entries, has no
  errors and decodes 34,838 shapes, 7,398 meshes, 4,972,258 vertices and
  8,555,202 triangles in 20.8 s. The FNV-1a digest per file, including
  mesh vertices and indices, is identical to the Python oracle.
- `dao-opf-scan` reads 132 `.opf`, has no errors and produces 9,176 meshes, 1,464,248
  vertices, 2,506,410 triangles, 65,896 actors and 2,506,410 instanced
  triangles in 4.0 s. Counts, soup limits and digest are identical to the
  Python oracle.
- `.opf` primitive dimensions are rounded through `float` (Python `f` array)
  to match the collision digest.
- `RML V4.0` room layout reader in `native/src/world/room_layout.cpp`:
  room position/orientation, `MDL` list with model, scale, position,
  orientation, bounds, `instance_id`, default animation and blend tree, plus fog
  and `scatter_prototype`/`scatter_msi_data`.
- `dao-rml-scan` reads 9,870 `.rml` from 216 containers, with 226,710 models and
  0 errors in 1.4 s. The FNV-1a digest per layout is identical to the Python oracle on the
  9,870 files.
- Native content catalog in `native/src/content/catalog.cpp`: reads the
  `Addins` and `Offers` manifests with the core XML parser, extracts
  `AddInItem`/`OfferItem` (UID, name, extended module, priority, `Enabled`,
  `State`, authorization, presentation, format, `BioWare`, title and
  dependencies) and produces dependency-first order. In the installation there are 28 items
  (19 Addins, 9 Offers, 19 enabled), 0 errors and 0 warnings.
- Native resource index in `native/src/content/resource_index.cpp`: 225,128
  names, 309,667 candidates and 48,337 collisions in 0.5 s, with the same layers,
  precedences, languages and Addin metadata as the Python oracle. The 309,667
  lines were compared line by line and are **identical**.
- Native resolution (`candidate_is_loadable`, `resolve_candidates`,
  `select_for_language`) applies `Enabled`, language and the order
  precedence → `Priority` → path.
- Native area layout reader in `native/src/world/area_layout.cpp`:
  `ARL V4.0`, `AREA` (id, name, layout, start point, skydome, wind, center,
  minimap, cut, light subset, chunk) and `ROOM` list (id, file,
  bounds). `include` limits only the top; `skip` removes the bulky navigation
  lists at any depth.
- Native navigation reader in `native/src/world/navigation.cpp`: locates
  `AREA_PATHFIND_EXPORT`/`ARPA_AREA_GRID` and reads `NAVI` with `locate_list`,
  storing `data` (`u8`), `height` (`i16`), `room_id` (`i8`), `link` (`u8`) and
  `link_id` (absent in the sampled areas) as a little-endian byte `TypedArray`.
  The limit is 4,000,000 cells; `HEIGHT_SCALE = 16`.
- `dao-area-layout-scan` reads 216 `.arl`, 5,465 rooms and 35,830,775 cells in
  1.3 s, without errors. The 216 lines, including counts, ranges and the
  FNV-1a digest of each tree, are **identical** to the Python oracle.
- Native model collision in `native/src/world/model_collision.cpp`: poses each
  `PhyScene` by the `RML` (`T(room)·R(room)·T(model)·R(model)·S(model)` and the
  local pose of each shape), transforms the vertices to `float`, computes
  bounds and locates `<model>.phy` in the `RML` container and in the sibling
  `.rim` files, without `.gpu.rim`, comparing names case-insensitively.
- Native area collision in `native/src/world/area_collision.cpp`: indexes the
  local `.phy` (first wins), resolves missing models through the global index,
  records missing/unreadable `.phy` in `missing`, joins the static `.opf` (original
  group) to the model meshes (`kModelGroup = -2`) and recomputes the bounds. The
  resource index is resolved with the canonical root and can be reused.
- `dao-area-collision-scan` reads 216 `.arl`, 176,574 instances and 12,469,031
  triangles in 92 s, 0 errors. The full sweep of the 216 areas, including
  all soup digests, instances and container resolution, is
  **identical** to the Python oracle (comparison after `LC_ALL=C` sorting).
- Native resource manager in `native/src/content/resource_manager.cpp`:
  normalizes the index case-insensitively, applies Addin scope, layer precedence,
  `Priority`, language and `Enabled`, returns candidates in the oracle's order,
  detects ambiguity/ties, reads the stored bytes of the winner and lists names
  by extension. Identical comparison to Python for names in `packages`, modules
  and Addins, with `--read`, `--list-ext utc` (3,456 names), language +
  `--include-disabled` and active/absent Addin scope.
- Native area scene loader in `native/src/world/area_scene.cpp`:
  resolves name/directory/`.arl`/`.opf`, validates `.arl` and `<env>.rim`, reads layout,
  optional navigation (absence becomes a warning), rooms and optional collision with a
  shared index. The areas `arena`, `lak100d` and `brc000d`, including the room
  list, are **identical** to the Python oracle.
- Native area objects in `native/src/world/area_objects.cpp`: read the
  `ARE V3.2` and extract the six object lists in the oracle's order
  (creature, placeable, trigger, waypoint, sound, stage), position/orientation,
  `Active`, `RoomID1`, `Group`, `Sound`, metadata and the `VarTable` with the raw
  GFF3 value. Zero and `-0.0` are normalized to `+0.0`, as in Python. The
  reader inflates zlib entries; the sweep reads 680 `.are`, 81,220 objects and
  31,280 variables, with 52 errors from encrypted V2.2 DLC, and is **identical** to
  the Python comparator.
- Native campaign configuration in `native/src/content/campaign.cpp`: reads the
  `CIF V0.1`, builds the RIM tree in pre-order (a repeated name keeps the
  last), script variables with raw GFF4 values, start area, localized
  names/descriptions and packages. Resolves paths case-insensitively (`resolve_path_ci`),
  locates an area's RIMs and validates environment/layout against the installation.
  The 28 CIFs in the installation (27 from Addins/Offers and `singleplayer.cif`) were
  compared in campaign, summary and validation: **84 checks, 0 failures**.
- Native runtime shell in `native/src/runtime/runtime.cpp`: owns the canonical
  root, `ResourceManager` (index shared with collision), campaign and
  area loader; times each stage and logs INFO/DEBUG to `stderr`. The JSON
  of configuration, area scene and objects follows the oracle, and `describe()` is
  serialized after the areas, as in Python. Five scenarios (description,
  navigation/rooms, campaign/objects, collision and language/Addin) are **identical**
  to the oracle.
- Native talk tables in `native/src/content/talk_table.cpp`: read `TLK V0.2`
  (GFF4) with the `STRN` template, preserve order and text as stored
  (including NULs), treat `0xFFFFFFFF` as an empty reference and resolve
  duplicates by the last value. The FNV-1a 64 digest covers `(id, UTF-8 text)`.
  The 811 `.tlk` in the installation (557,037 entries) were compared with the
  oracle: **820 checks, 0 failures**. `singleplayer_en-us.tlk` has
  194,753 entries, 146,066 unique ids and digest `e5278de08f6ccc98`.
- Native object templates in `native/src/world/area_templates.cpp`:
  read GFF3 `.utc`/`.utp`/`.utt`/`.utm`, preserve the whole tree and project
  `TemplateResRef`, `Tag`, `LocName`/`Description` locstrings, conversation,
  `DialogResRef` and `EventScript`. `LocName` is the real label (not
  `LocalizedName`); the reader does not choose a language nor invent a resref
  fallback. The sweep compares **6,399 trees** (full digest) with Python,
  **0 differences**; 868 V2.2 winners stay opaque (420 UTC, 347 UTP, 95 UTT,
  6 UTM), with no attempt at decryption. Four projections (one per type)
  also match. The Python `read_entry_payload` now inflates recognized zlib and
  is used both by the templates and by the `.are` reader.
- Runtime: `--templates` opt-in joins `.utc`/`.utp`/`.utt` to each matching
  `.are` object, preserving one binding per index and a deduplicated catalog.
  Absent, protected V2.2 and type without mapping have distinct states;
  ambiguous/tied containers stay marked. In Redcliffe: 346 bindings,
  222 resolved, 22 triggers without a resref, 102 types not covered and 102 unique
  templates; 76 catalogs have a heuristic tie/ambiguity.
- Talk table sets and locstrings in `native/src/content/talk_table_set.cpp`: select
  tables by campaign packages, active module and enabled Addins, with an exact
  language and a separate `_f` variant; Offers only enter on explicit request. Repeated
  ids with identical text aggregate sources; different texts become `conflict`
  without an assumed winner. `--resolve-locstrings` links templates'
  `LocName`/`Description` to that set and `--offer` includes an Offer. Of the 5,532
  `LocName` refs, 5,521 resolve in the default set; 10 are from Offers and 1 (id 458760)
  does not exist in any English `.tlk`. In Redcliffe, 97 `LocName` and 48
  `Description` resolve.
- Conversation/script references in `native/src/world/area_templates.cpp`:
  `DialogResRef`/`Conversation` point to `.dlg` and `EventScript` to `.ncs`,
  as existence only. Each resolved template carries `resolved`,
  `not_found`, `protected_v22` or `missing_resref`, with container and flags
  `ambiguous`/`tied`. The association is empirical: 916/918 script refs and
  1,497/1,520 dialogue uses match; there is no `.nss`-only and no payload is read
  or executed. `--template-references` exposes this in the runtime without changing
  the default output. The comparator now covers eight scenarios, including
  `campaign-references`: **8 checks, 0 failures**.
- GFF4 correction: struct lists with the reference flag (`0x2000`) use a
  single indirection (the field points to the block with the count; each element is a
  relative pointer to the struct). Python (`_struct_field`, `locate_list`) and
  C++ (`struct_field`, scalar list path, `locate_list`) treated it as
  two indirections, which emptied the `.msh` chunks and blew up reads in
  `blk_*`. Generic lists by reference (`0xA000`) were already right; `.phy`
  `6077` and `.mmh` `6999` did not change.
- `MESH V0.1` mesh reader in `src/dao_port/mesh.py` and
  `native/src/world/mesh.cpp` (`native/include/dao/world/mesh.hpp`): top
  `2`/`8021`/`8022`/`8023`/`8032`/`8033`; `chnk` chunk with `8000` stride,
  `8001`/`8008` vertex count, `8002` index count, `8006`
  vertex offset in bytes (aligned to 16), `8009` index start in
  elements, `8020` bounds, `8025` Direct3D 9 declaration and `8034` index
  width (`1` = 16 bits). Observed PC types: `2` float3, `15` float16_2 and
  `16` float16_4; uses position/normal/texcoord/tangent/binormal/color; strides
  40/24/28/8. Buffers are filled up to the next multiple of 16. Indices are
  local to the chunk. `CURV` is **not** in `.msh`: it lives in `.cut` (`CUT V1.0`,
  `5350`/`5351`/`5352`, `VERT` `5370`/`5371`, `TRAN` `5380`/`5381`/`5382`,
  `n_tran = n_vert − 1`, types 0/1/2). Tool `dao-mesh` (file,
  `--resource`, `--scan`) and comparator `native/tools/compare_meshes.py`.
  Real sweep: 800 meshes, 0 errors, 0 out-of-range indices, 0 diverging
  bounds; 1,500 meshes with 132 valid multi-chunk ones (up to 414 chunks);
  a sample of 300 identical digests between Python and C++.
- First rendered scene (`.mao`/`.dds`/`.mmh` + `dao-view`): material
  (`.mao` XML), texture (`.dds`, DXT1/3/5 + uncompressed 16/32-bit,
  decoding validated byte by byte against Pillow) and model hierarchy
  (`.mmh`, linking sub-mesh to material via `mshh` `6000`/`6001`) readers in
  `src/dao_port/{material,dds,model}.py` and `native/src/{world/material.cpp,
  world/model.cpp,render/dds.cpp}`. `build_render_model` decodes vertices
  (exact IEEE float16→float32) and indices. `dao-view` renderer (SDL2,
  software z-buffer) loads the model, material and texture and writes a BMP
  (`--offscreen`) or opens a window; the runtime stays headless. Comparators
  `compare_{dds,material,model}.py`: 200 textures, 300 materials and 200
  models identical, 0 failures. Real scene `plc_dwarfcrown` (2,830 vertices,
  2,172 triangles, DXT5 diffuse) rendered; reference render
  `native/tests/data/plc_dwarfcrown_256.bmp` and headless verifier
  `native/tools/render_scene.py` (compares byte by byte, exits 0 only on equality).
  `docs/native/phase-19-first-scene.md`.
- Scene composition in `dao-view`: `--model` is repeatable; each model is
  loaded with its material/texture, normalized to unit height and
  lined up side by side in a single `Scene` (shared camera and z-buffer),
  allowing several assets to be rendered together. The single-model path does
  not change and the reference render `plc_dwarfcrown_256.bmp` stays identical.
  E.g.: `dao-view <root> --model c_chickena_0 --model c_doga_0 --model plc_dwarfcrown`.
- Skeleton and skinning (`.mmh`): node tree reader (`node` `6000`/`6254`,
  `trsl` `6047`, `rota` `6048`, parent by depth-first traversal) and per-vertex bone
  weights/indices (`blend_weight` usage 1 float16_4, `blend_indices` usage 2
  short4) in `src/dao_port/model.py` and `native/src/world/model.cpp`. Binding fix:
  the chunk binds to `mshh` by `6006` (sub-mesh name), not `6000` (mesh
  group) — a bug that broke material/palette in multi-sub-mesh models like
  `c_dog_0`. `ModelSubmesh` gains `name`/`group`/`material`/`suffix`/`bone_palette`;
  `read_skin_data` extracts raw indices that index the palette (`6255`). Note:
  `c_chicken` has 17 bones but 15 nodes; bones `4`/`8` (toes) exist only in the
  palette. Tool `dao-skeleton` and comparator `compare_skeleton.py` (200
  models, 0 failures). `docs/native/phase-20-skinning.md`.
- Skinning deformation (linear blend): `src/dao_port/skinning.py` and
  `native/src/world/skinning.cpp` compose the bind pose per node
  (`world = parent · local`), compute `pose_world · inverse(bind_world)` per
  bone and deform `v' = Σ wᵢ · Mᵢ · v` (double → float32, reusing
  `physics::Pose`). Bones without a node inherit the lowest-index bone with a
  node (`4→3`, `8→7` in `c_chicken`), validated by vertex symmetry across the
  bones. At bind the deformation reproduces the mesh (max error `2e-4`). Comparator
  `compare_skinning.py` (FNV-1a64 digest of names, counts and deformed
  positions at bind + demo pose): 300 models, 0 failures. `dao-view` gains
  `--pose bind|demo`. `docs/native/phase-20-skinning.md`.
- Animation (`.ani`, GFF4 `ANI V0.1`): `src/dao_port/animation.py` and
  `native/src/world/animation.cpp` read the per-bone channels (rotation/translation),
  decode the compressed 32-bit quaternion ("smallest of three": 3×10 bits,
  omitted component reconstructed by norm; `f(k)=(k-512)·√0.5/512`) and sample
  poses over time (lerp/nlerp; time = `uint16`/65535 · duration). Nodes
  without a channel keep the bind; the channel name matches the node case-insensitively.
  Comparator `compare_animation.py` (digest of name, duration and each frame): 400
  clips, 0 *byte* failures. **However** the visual check showed that the
  reconstruction picks the wrong branch in some frames (e.g. `neck01` jumps ~180°
  between neighboring keyframes), so the animated pose is still garbled — an
  open item (sign/branch of the omitted component). `dao-view --anim/--time` already composes
  the local poses into world ones and deforms the normals, but must not be taken as a
  valid pose until the sign is resolved. Humanoid rigs use a **64-bit**
  quaternion (`kind=4`, `uint64`), also not decoded. `docs/native/phase-22-animation.md`.
- GFF3 correction: `DataOrDataOffset` of structs with `FieldCount == 1` is a direct
  index into the fields table; only structs with several fields point by
  byte offset into field-indices (BioWare GFF, table 3.3). The Python/C++
  parsers rejected valid cases like offset 37 before this fix. The
  680 `.are` keep identical digests after the change.
- Test suite: 220 Python tests + native suite (22 executables: container,
  GFF3, GFF4, GFF4 values, physics, room layout, content/index, area
  layout/navigation, collision, area scene/resource manager, area
  objects, templates, campaign, runtime, talk table, talk table set, meshes,
  DDS, material, model, skinning and animation)
  passing. The suite covers catalog,
  containers, payload, index, GFF4, campaign, area resources, area layout,
  room layout, navigation, physics, collision, `.phy`, model placement,
  area collision, area loader, resource manager, index
  cache, runtime, campaign, GFF3, area objects, native containers, native
  GFF3, native GFF4 structure, native GFF4 values, native physics, native room
  layout, native catalog/index, native area layout/navigation,
  native model/area collision, native area scene/resource manager,
  native campaign, native runtime, talk table, templates, talk table set,
  template references and native meshes.
- Local commits:
  - `7257d16 Add content catalog prototype and REA findings`
  - `ff0a157 Add resource container header inventory`
  - `6ba3fb4 Parse confirmed ERF V2.0 and V2.1 tables`
  - `9469b3e Record project state and V2.2 investigation`
  - `2e90db4 Validate ERF and RIM entry tables`
  - `ba27951 Parse ERF V2.2 metadata and tables`
  - `3eeed5b Build metadata-only resource index`
  - `1593dfb Correlate resource index with Addin metadata`
  - `b3fc7b4 Separate patch resource precedence layers`
  - `aed405c Report resource layer collisions`
  - `8bb48a4 Checkpoint current project state`
  - `1dc8a9a Detect language-scoped resource candidates`
  - `c88303a Add heuristic candidate resolution`
  - `6c36beb Map resources to target content modules`
  - `c1f91fb Document manifest string pool and GFF module config`
  - `25627b7 Parse GFF4 campaign configuration and validate area RIMs`
  - `9dd182a Map area layout metadata and environment resources`
  - `0dcd708 Read room layouts and container payloads in memory`
  - `5e41486 Read ARL navigation grids in bulk`
  - `a0f6ac9 Read PhysX opf collision scenes`
  - `1542f0c Convert opf collision scenes to world triangles`
  - `40b35fe Read phy model collision and place it in world space`
  - `47a5e94 Merge opf and phy collision for whole areas`
  - `af322df Quiet per-model warnings in area collision`
  - `f6e1ea7 Record campaign-wide collision validation`
  - `bb30b9c Record phy name precedence evidence`
  - `ebc26d8 Record bounded ARL literal search`
  - `08c8da7 Add runtime-facing area scene loader`
  - `f2f06c1 Read area objects from GFF3 ARE files`
  - `94f3d4b Record area object work in project state`
  - `342f734 Record runtime sample across campaign areas`
  - `7e73f29 Start native C++20 core with ERF/RIM container reader`
  - `0e20172 Port GFF V3.2 ARE reader to the native core`
  - `068b196 Add GFF V4.0 structural reader to the native core`
  - `2e3be3f Decode GFF V4.0 values in the native core`
  - `6e2a687 Port PhysX .phy and .opf collision to the native core`
  - `b1d2629 Port room layout RML reading to the native core`
  - `4959bc8 Port content catalog and resource index to the native core`
  - `1881169 Port ARL area layout and navigation to the native core`
  - `ca28cd0 Port area collision, area scenes and resource manager to native core`
  - `1b531d8 Port area object extraction to the native core`
  - `807b1d1 Port CIF campaign configuration to the native core`
  - `7a91854 Port the runtime shell to the native core`
  - `ca004a4 Port talk table reading to the native core`
  - `a090a57 Fix single-field GFF3 struct offsets`
  - `77158fc Record GFF3 singleton offset correction`
  - `5580c4e Port area object template reading to native core`
  - `d028381 Record area template validation in project state`
  - `6f2f083 Expose resolved object templates in the runtime`
  - `ccd8019 Record runtime template binding validation`
  - `f953d4f Resolve template locstrings from talk table sets`
  - `2c10ad0 Record talk table set validation`
  - `6c6b661 Resolve template conversation and script references`
  - `fa8d340 Record template reference validation`

- Dialogs (`.dlg`, GFF V4.0): Python oracle `src/dao_port/dialog.py` reads name,
  roots and the line graph (speaker, listener, `strref`, links, 5 flags,
  `.dlb`/`.stg`/ACTR staging and `IMAP` map) without interpreting curves or
  conditions. `scan_dialog.py` sweep: 1,754 files, 124,925 lines, 707 with
  staging, 36850 lines with IMAP, 0 invariant failures, 81 V2.2 skipped.
  Side finding: 42 V2.1 entries arrived compressed (`zlib`) because the
  oracle's `ResourceManager` read them raw; fixed to inflate via
  `read_entry_payload` (same as the native tools) and revalidated in all
  comparators + reference render. `docs/reverse-engineering/phase-23-dialog.md`.

- Cutscenes (`.cut`, GFF4 `CUT V1.0`): top = *stage* (tag `0x1389`, `.cub`
  `0x138f`, duration `0x1388`, flag `0x1398`, curves `0x1393`) with `0x1450`
  actors; each actor has tag/template/index and tracks (`0x1456`: type `0x14b4`,
  start `0x14b5`, end `0x14b6`, keyframes `0x14b7`, name `0x1591`). Python
  reader `src/dao_port/cutscene.py` and native (`native/src/world/cutscene.cpp`,
  `native/tools/dao-cut.cpp`) with identical FNV-1a64 digest. Invariant
  start<=end 9,437/9,437 in 120 files; 200-file sweep 0 errors;
  `compare_cutscene.py` 3,156 checks / 0 divergences (542 V2.2 skipped).
  `docs/reverse-engineering/phase-24-cutscene.md`. Curves (`CURV`) decoded
  (`VERT` points + `TRAN` tangents); interpolation and events pending.

- Cutscene blend trees (`.cub`, GFF4 `ANBT V1.0`): flat node list
  (`0xfb5`) with name `0xfb8`, `.ani` clip `0xfb9`, weight `0xfba` and four
  links `0xfbb`–`0xfbe` (node indices, `-1` = none); tree name `0xfb6` = file
  stem. Python reader `src/dao_port/cub.py` and native
  (`native/src/world/cub.cpp`, `native/tools/dao-cub.cpp`) with identical FNV-1a64
  digest. 150 files: 103,338 nodes, clips always `.ani` (or empty at the root node),
  links always in `[-1, node_count)`, 0 name divergences;
  `compare_cub.py` with 0 digest divergences.
  `docs/reverse-engineering/phase-25-cub.md`.

- Cutscene assembly (`.cut`→`.cub`→`.ani`): `src/dao_port/cutscene_assembly.py`
  and `native/src/world/assembly.cpp` resolve the stage, the blend tree and each clip,
  build a plan (nodes with clip/weight/links, actors, `missing`) and sample the
  channels at an instant `t`. Two FNV-1a64 digests (plan and samples@0.5 s)
  identical between Python and native. `dao-assemble` (`--cut`/`--scan`) and
  `compare_assembly.py`. Example `100082_morrigan_enters.cut`: 63 nodes, 62 clips,
  0 missing, 7 actors, 7,129 samples@0.5, `plan=0475b5ed5e9441cb`,
  `samples=e9d5929601196718`. `docs/native/phase-26-cutscene-assembly.md`.
- Cutscene frame render: `dao-view --model <m> --cut <cut> [--node i]`
  takes the `.cub` clip, composes it over the bind and deforms (same path as
  `--anim`). Verified example: `100082_morrigan_enters.cut`, node 11
  `transition_80_2` → `c_dog.tailwag_exit.ani` (0.667 s) over `c_doga_0.mmh` +
  `c_dog_0.msh`; 4 continuous frames, without tearing/collapse. The model is chosen
  outside the `.cut` because the actors are `tools_null` placeholders.

- Native `.dlg` reader: `native/include/dao/world/dialog.hpp` +
  `native/src/world/dialog.cpp` mirror `dao_port.dialog` with the same
  `canonical`/FNV-1a64 digest (free text outside the digest). The line list
  (`0x2ee2`) is a generic list (`0xffff`, `list|ref`), read as an indexed struct
  or a flat list. `dao-dialog` (`--dlg`/`--scan`), `compare_dialog.py`
  and `tests/dialog_tests.cpp`. Full sweep: **1,754 checks / 0
  divergences**, 81 V2.2 skipped, 0 errors (`alistair_main.dlg`: 3,327 lines,
  `digest=bd52c223f03c15c4`).

- Title screen (toward 1:1): `native/tools/menu_shell.py` does not invent layout —
  it uses the `.gfx` **timeline** (`*_mc` instance names) and injects the labels
  from the **talk table** into the same text fields that the AS2 fills with
  `SetText`. Verified on `mainmenu.gfx` (pause menu): six buttons
  Resume Game / Save Game / Load Game / Options / Player Profile / Exit Game.
  Also fixed the unit error (matrix in twips vs. points in pixels).
  Title screen (`startmenu2.gfx`, `--mode start`): scenery (clouds,
  cliff, sword), logo, gold list right-aligned on the bars, "Load
  Game" disabled (no save) and focus glow on "New Game" — all from the
  timeline + talk table. `ClipDepth`, `BlendMode`, tiling and fill MATRIX
  masks implemented; `Cloud2_mc` (cloud matte without blend) is hidden in the
  profile, per the retail screenshot.
- GUI inventory (Scaleform `.gfx`): the interface is 68 `CFX` movies
  (`CFX` + zlib + headerless SWF, standard tags + GFx `>=1000`). Full index
  of the installation: 225,128 names, 55 extensions; there is **no `.swf`, `.gui`, `.bik` or
  audio indexed**, so the title screen does not depend on video. `mainmenu.gfx`:
  60 fps, 10 frames, 276 tags, exports `__Packages.MainMenu`/`GUISystem`. Reader
  `native/tools/scan_gfx.py` (sweep: 68 files, 0 errors, 38,459 tags) and
  `tests/test_gfx.py`. `docs/reverse-engineering/phase-27-gui-inventory.md`.

### Completed (phase 39.1 — object placement)

- **All six `ARE` types placed**: `--markers` draws waypoint (blue),
  sound (green), trigger (red) and stage (yellow) as unlit octahedra; creatures
  and placeables already had a model. Temple counts match the oracle
  (`waypoint 14, sound 49, trigger 60, stage 4`); corpus: 303 areas, 8,760
  creatures, 7,299 placeables, 6,076 waypoints, 5,442 sounds, 4,366 triggers,
  1,250 stages.
- GPU parity: identical markers in software and Vulkan (0.02 % differing
  pixels, same marker pixel count).
- **Placed sound → samples** (`src/dao_port/sounds.py`): the `SoundList` carries an
  event path; we resolve the base name against the sample families of the
  `.fsb` files (numbered variants). Corpus: **5,442 sound objects, 4,713 resolved
  (86.6%)**, 310,967 variants; the remaining 729 depend on the event section of
  the `.fev` (event name ≠ sample name), not on a bug.
- **`.fev` is an FMOD format, not the game's**: DAODecomp shows the engine handing the
  file to `FMOD::EventSystem` (`CContent_FMOD.cpp`), so decoding the event tree
  = reimplementing the FMOD Ex compiler. Three paths were measured and
  abandoned with numbers (FEV1 layout, variant with a 16-byte GUID, adding the
  37,337 waves declared in the `.fev` to the index): none gets past 4,713/729.
  See `docs/native/phase-40-audio-fsb.md`.
- **Label correction**: the final `.fev` table maps sample → **bank**, not
  sample → event (confirmed in a `.fev` with two banks).
- **GPU: alpha cutout + tint in the shader.** `flags.w` (cutout), `info.xyz` (tint) and
  `info.w` (hair luminance) used in `dao_simple.frag`; parity in the temple
  `0.02 %` (1 actor) and `0.09 %` (5 actors, 72,812 triangles) with
  `DAO_VK_NEAREST=1`.
- **GPU: `tint_mask` in the shader too** (second sampler in set 1; mode in
  `info.w`: 0 tint, 1 luminance, 2 mask). Same framing: 5 actors
  **0.09 % → 0.03 %**. No software-only shading path left in the viewer;
  the residue is sampling rounding.

### Completed (phase 39.2 — physics: shape semantics)

- `phy_scene.py` now reads the fields the engine schema names and that
  were being discarded: physical material (6059), **collision group** (6245),
  **collision mask** assembled from the 10 bytes (6063, 6065–6070, 6277, 6295, 6305)
  with the engine's two derivations (high bit when there is any bit; 0x2000 when
  not fadeable and has 0x20), `allowEmitterSpawn` (6244), `fadeable` (6252) and the
  object volume (6237).
- Label correction: 6241 is the **shape name** (`CollisionBox03`) and 6059 is the
  **material**; the reader used 6059 as the primary name.
- Sample (`c_berkbeara_0.phy`, 17 shapes): all box, group 0, mask
  `0x81000002`, `allowEmitterSpawn` true, `fadeable` false, empty material.
- Unit test covers the mask assembly.
- **Mirrored in C++** (`native/src/physics/phy_scene.cpp`, `PhyShape::material`,
  `group`, `collision_mask`, `allow_emitter_spawn`, `fadeable`, `PhyScene::volume`),
  including the name label swap (6241 before 6059).
- Parity: `dao-phy-scan` × `compare_phy_scan.py` with a new semantic digest
  column (`attrs_digest`). **19,451 labels on both sides, `diff 0`** — the
  whole corpus, including the 6,688 `.phy` inside the `Addins/` containers.
- **Static collision filter (opt-in)**: measured mask — level `0x20`/`0x10000`,
  character `0x2`, group always 0. `is_static_world()` separates 84 static shapes
  from 1 non-static in 170 `.phy` of two areas. The meaning of each bit remains
  undecoded, so the rule is correlation, not format.
- **Floor query by collision** (`height_at` in `collision_scene.py`): ray
  downward against the world-space triangle soup, with `--floor X Y` in
  `dao_port.area_collision`. Measured in `lak401d` (19,466 triangles):
  `(-11.52, 16.40)` → height **1.256**, supported; `(3.0, 79.70)` → **unsupported**.
  It is the first test that answers "is there ground here?" from the geometry, and not
  from a nav grid cell.
- **Collision soup convention checked by extent**: `x −74.6..116.0`,
  `y −30.9..248.0`, `z −10.3..41.2` in `lak401d` — the two long axes are
  horizontal and `z` is the height, so `height_at` is on the right axis. The
  user's camera was at `y = 4.95` (render space) over a collision floor at
  `z = 1.256`: **3.7 m of clearance, coherent** — there is no divergence between visual and
  collision, contrary to what the first reading suggested.
- **Sparse sampling is the data's, not the reader's**: of the 9 points sampled around
  `(-11.52, 16.40)`, only 3 have a surface (1.256 / 24.69 / 24.33) and the soup has 19,466
  triangles covering 190 × 279 m — the ruin is hollow in several stretches.
- **The level shell `.phy` files are empty**: the 31 `lak401d_*.phy` in the index
  (`_ll`/`_lc`) parse as valid GFF4 PHY with **0 shapes** (2 KB each). The
  level collision comes from the **positioned models** (tiles, props), not from the shell —
  which explains the 19,466 triangles with none of the 31 shells contributing.
- **Walking on collision** (`dao-area-view`): world-space `CollisionSoup` from the
  static `.opf` plus the `.phy` of the positioned models + `WalkGate` (floor at the destination and step ≤ 0.45 m;
  foot follows the height, without a soup it falls back to the nav grid). Composition identical to the oracle
  (room pose × model × shape), without `tile_shrink`/`stacked_offset`.
  Parity `--no-static`: **9,877 triangles on both sides** and the same heights.
  Headless `--walk-test`: fan of 16 headings, collision × nav grid side by side.
  From the temple spawn, with **collision only** the player is stuck on a **6 m** island
  (14 headings stop at a hole, not a wall) while the nav grid opens 20 m.
  **Heading correction**: the nav grid is the source of walkability (2009 engine
  model); collision enters as height and as a veto of step > 0.45 m, and a hole
  means unknown height, not a wall. With the gate inverted, collision and nav
  agree in 13 of the 16 headings, collision vetoes 1 (90°: 13.80 × 20.00 m, a real
  step) and 270° stays open for 20 m.
- **Static `.opf` in the native side**: 9,589 triangles added to the models' 9,877 give
  **19,466, the same oracle number**. The `.opf` **is not in the resource index**
  (it ships loose: `packages/core/env/lak401d.opf`, 8.3 MB, like the audio), so the
  viewer falls back to the loose path when the index does not have it.
  Height parity at 9 grid points: `(-11.52, 12.40)` → native **24.690** ×
  oracle **24.68977297655432**; `(-7.52, 12.40)` → **24.334** × **24.33407840893511**;
  `(-11.52, 16.40)` → **1.256** × **1.2559571577512898**; the other six "unsupported"
  in both.
- **A\* on both sides** (`nav_path.py`, `src/world/nav_path.cpp`): 8 neighbors,
  integer costs (1000/1414), fixed order, no corner cutting; same digests pinned
  in both suites (`3ec7b5cbec5a687e`, `ef02bba37673068b`, `fb6f1fc6bd05f058`).
  Oracle on synthetic grids because the Python ARL reader deliberately skips the
  `NAVI` lists in bulk.
- **Walking a real path** (`--path`): 183 cells → **91.97 m, 0 rejections**; 103
  cells → **50.93 m, 0 rejections**; floor −4.04..−3.97. It found three defects that
  parity would not catch: ceiling read as floor (19.133 m above the floor at
  `(0.42, 2.72)`), height following onto the roof, and revalidating the nav every 10 cm
  rejecting a legal path (diagonal corner).
- **Path × scenery triggers**: walking a path now tests the **60 triggers**
  of the temple against the walked route (radius 1.5 m, which is the width of a doorway).
  Route from the spawn to the back of the temple (91.97 m) crosses **2 of 60**:
  `urn200tr_genitivi_intro` at `(0.26, -4.40, -1.52)`, step 70, 0.16 m from the route; and a
  trigger **without a tag** at `(0.09, 26.49, 0.50)`, step 403, 0.33 m. That is: the path
  enters the opening scene — it is the first area-transition datum tied to
  movement.
- **Trigger chain resolved**: the `TriggerList` line in the `.are` has no script
  field; it comes from the `.utt` template (`EventScript`). In the temple:
  `urn200tr_genitivi_intro` → `gen00tr_talk.ncs`, 9,106 bytes, digest
  `d22f2cb56276cb32` in `packages/core/data/designerscripts.rim`; the digest matches
  the oracle's FNV over the same bytes. The other crossed trigger is a **sound
  region** (`Type = 4`, `ReverbPreset "DA custom large chamber"`, `SoundList`), without
  `TemplateResRef` — not every trigger is a transition.
- **NWScript (`.ncs`) decoded**: `src/dao_port/ncs.py` reads the header
  (`NCS V1.0`, `0x42`, u32 with the size **of the whole file**), opcode + type byte
  per instruction, and **`action` is always 5 bytes** (type, u16 routine, u8
  argument count) — the arguments are **not** embedded, they were pushed
  by the previous instructions; it was the xoreos layout (with inline arguments) that
  misaligned the read at offset 165. With that, **253/253 scripts of
  `designerscripts.rim` walk to the declared length**, including
  `gen00tr_talk.ncs`: **1,363 instructions**, 56 distinct routines, and the trigger
  strings — `TRIG_TALK_SPEAKER`, `TRIG_TALK_REPEAT`, `TRIG_TALK_DIALOG_OVERRIDE`,
  `TRIG_TALK_SET_PLOT`, `TRIG_TALK_SET_FLAG`, `TRIG_TALK_SET_PLOT2`.
  10 tests in the oracle (2 of them sweep the retail corpus).
- **Whole-corpus sweep**: 2,884 `.ncs` in the index, **2,744 walk** to the
  declared length, **140 fail** — all with `bad NCS signature` in `Addins/`
  payloads (`08 5a 34 27…`): they are the protected V2.2 DLC, which the project
  policy says to leave opaque. Opcode `0x2E` (absent from the xoreos table) was
  measured as **2 bytes** (opcode + type), the only size that makes the sweep land
  exactly at the declared end.
- **Action ids resolved from the game's data**: `script.ldf` (306 KB in
  `patch003.erf`, BioWare 2007) declares **653 actions** in the format
  `int GetLocalInt( object, string ) = 63;`. The temple trigger's script becomes
  readable: 56 routines, **55 declared** (only `504` not), with
  `GetLocalInt` ×11, `GetLocalString` ×7, `IsFollower`/`GetHero`/`ToString` ×5,
  `SendGameEventRunDatabase` ×4 — a conversation trigger driven by local variables.
  4 tests (`tests/test_script_ldf.py`), one sweeping the retail `script.ldf`.
- **The patches are not a superset, and the table has a gap**: four copies of
  `script.ldf` — base 651, patch001 653, **patch002 657**, patch003 653. patch003
  does **not** contain everything from patch002: missing 443 `GetConversationEntryParameter`, 860
  `RequestTarget`, 861 `SetPlotActionCooldown`, 862 `IsPackageLoaded`. Picking "the
  newest patch" loses declarations; resolution is now the **union** (657).
  Even so, **20 ids are called and not declared** (691 calls), with
  `712` alone in **268** calls — `cscript.ldf` is another id space (160
  actions, 0..171) and does not cover it. 7 tests, including the union and the measured gap.
- **Trigger "fires" in analysis**: `trigger_state.py` joins the ARE line, the
  `.utt` template and the script, and answers what the object would read when crossed. The
  variables are **not in the ARE** (the line's `VarTable` is empty) but in the
  template, 17 entries. For `urn200tr_genitivi_intro`:
  `TRIG_TALK_SPEAKER = urn110cr_genitivi`, `TRIG_TALK_REPEAT = 0`,
  `TRIG_TALK_ACTIVE_FOR_PLOT = 8CE4023E92AE438DABFA2CDAB9A8290E`,
  `TRIG_TALK_ACTIVE_FOR_FLAG = 12`, `TRIG_TALK_NO_TALK_IF_STEALTH = 0`.
  The script does **18 reads** of local variables (4 of them names the object
  does not declare, so they answer 0) and **1 write** (`CREATURE_RULES_FLAG0`). The
  native reader prints the same table when crossing the trigger (`--path`).
  Argument recovery is a **proximity heuristic**, not a VM: it says what is
  read and with what value, it does not decide branches.
- **Stack VM (partial, honest)**: `script_vm.py` executes the proven subset —
  typed stack, arithmetic/comparison/logic/shifts, jumps, calls, returns and the
  frame moves (`cptopsp`/`cpdownsp`/`movsp`/`bp`) — and **two** engine
  functions (`GetLocalInt`/`GetLocalString`, whose behavior the variable tables
  demonstrate). Any other function raises `UnimplementedRoutine` with the id: better
  to stop than to invent semantics.
  Measured: `gen00tr_talk.ncs` executes **140 instructions** and **makes the first game
  decision**: `GetEventType(ev) == EVENT_TYPE_ENTER` → `8 == 8`, true (the number
  comes from `script.ldf`, `EVENT_TYPE_ENTER = 8`). It stops at **`IsModalAbilityActive`
  (id 726)**, which requires live creature state.
  **Stack model fixed**: the stack is pre-allocated with a moving SP — `cpdownsp`
  writes without freeing and `movsp` is what frees. Treating it as a list that erases on
  copy lost the event (it became a reserved zero), and the symptom was the guard
  never seeing the event. 8 synthetic tests + the retail one.
- **Speaker chain**: `TRIG_TALK_SPEAKER` → `.utc` (`DialogResRef`, `Plot`,
  `TeamId`, `IsPlotGiver`) → `.dlg`. Measured on `urn110cr_genitivi`:
  `DialogResRef = urn110_genitivi`, `Plot = 1`, dialogue with **624 nodes** and 9 roots.
  New `dao_port/speaker.py` + CLI (`python -m dao_port.speaker <root> <tag>`), 3 tests.
- **Speech tables are GFF4 `TLK `, not TLK V3**: the V3 reader read garbage
  (`core_en-us.tlk`: ids 274524, 18,060 × `0xFFFFFFFF`). The correct GFF4 reader gives
  **69,126 entries** (field 19001 = list of `STRN`, id 19002, text 19003).
  `read_talk_table_any` chooses by the magic.
- **The dialogue text comes from the MODULE table**, not from `core`: the strrefs index
  `modules/single player/data/talktables/singleplayer_en-us.tlk` (**146,066 ids**,
  declares 194,753 entries — above the generic 100k limit of the GFF4 reader, which is
  raised only for speech tables). `core` (51,846 ids) has codex/UI.
  Result measured on Genitivi: root 0 (strref 62240) = *"My own expedition! My own
  team... I can't wait to get going!"*, root 9 = *"If it isn't the champion who
  succeeded in the quest for the Sacred Urn!"*, root 21 = *"I didn't expect to see
  you so soon, my friend. Do you bring good news?"*. `OWNER`/`PLAYER` in the node are
  roles, not tags: `OWNER` resolves to the creature's tag.
- **Dialogue graph walk**: `walk_conversation` follows each node's links
  (field 12400) from a root, with a visited set (terminates on loops) and
  role → speaker mapping. Measured on Genitivi from node 0 (4 replies):
  node 0 → *"My own expedition! My own team..."*, reply 267 *"Why are you still here
  then?"* → node 1 *"Oh, so much preparation!..."* → … 12 real lines. **Data
  fact**: replies like 168847/168848 exist in the table with **empty** text — they are the
  editor's "continue" nodes, not a read failure. Node conditions/scripts are still
  not evaluated (needs the VM in the loop).
- **The trigger's script runs to the end**: with `GameState` (hero, followers,
  modal abilities, module) answering `IsFollower` (129), `GetHero` (502),
  `GetModule` (224) and `IsModalAbilityActive` (726), `gen00tr_talk.ncs` **completes**
  — `halted retn`, **168 instructions**, 1 decision (`8 == 8`, true), **0
  writes**, with or without a hero in the state. Before, it stopped at instruction 140.
  Declared semantics: a new runtime **does not have** a party or an active modal ability,
  and says so; it does not invent "stealth on".
- **NCS in C++ with byte-for-byte parity**: `native/{include,src}/content/ncs.{hpp,cpp}`
  (header, 51-opcode table with widths, `read_ncs_bytes`, `script_digest`) +
  `native/tools/dao-ncs-scan.cpp` + `native/tools/compare_ncs_scan.py`. Sweep:
  **253 scripts / compared 253 / failures 0 / divergences 0** in
  `packages/core/data/designerscripts.rim`; `gen00tr_talk.ncs` =
  `length 9106, 1363 instructions, 88 strings, digest bbbcd842c51c2b03` on both sides.
  Native test `dao-ncs-tests` pins the same synthetic digest as the oracle
  (`0c8af765a972e9c1`). ctest now 31.
- **`script.ldf` in C++**: `native/{include,src}/content/script_ldf.{hpp,cpp}` +
  `native/tools/dao-script-ldf.cpp` + `native/tools/compare_script_ldf.py` +
  `dao-script-ldf-tests`. Parity: `script.ldf` **653 actions, digest
  7f69b6c4edc6b8e4**; `cscript.ldf` **160 actions, digest b1c7b52809757e9a** — equal
  on both sides. **Measured fact**: 11 declarations in the BioWare file have a space
  between the name and the `(`, and a scanner that required `name(` lost exactly those 11
  (642 instead of 653) — the same kind of silent loss that already bit us in the stack.
- **VM in C++**: `native/{include,src}/content/script_vm.{hpp,cpp}` (SP/BP stack,
  `cpdownsp` without freeing, `movsp` freeing, arithmetic/comparison/logic/bitwise,
  `jsr`/`retn`, `GameState`) + `native/tools/dao-script-run.cpp` +
  `native/tools/compare_script_run.py`. Behavioral sweep in
  `designerscripts.rim`: **253 scripts, 252 identical** (instructions, stop reason,
  decisions and writes). `gen00tr_talk.ncs`: **168 instructions, `retn`, decision
  `8 == 8` taken, 0 writes** — same as the oracle.
  **253/253 identical** after fixing a wrong argument order on BOTH sides:
  `arguments` is in **parameter order** (the first parameter is the first
  popped), so in `GetLocalInt(oObject, sVarName)` the name is the **last**
  argument, and in `SetLocalInt(oObject, sVarName, nValue)` the name comes **before the
  value**. Measured in `gen00tr_talk` (320 and 8605) and `ai_enable` (53). Before that the
  two sides read `arguments[0]` as the name — the object's value — and got it right by
  accident because the default was 0.
- **Hermetic test of the native VM**: `native/tests/script_vm_tests.cpp`
  (`dao-script-vm-tests`, ctest `script-vm`) — 6 checks with hand-built scripts
  (fixed bytes): local read through the **last** argument, local write+read
  (records `SetLocalInt`/`XY` and returns 7), `add` of two strings → `"ab"`,
  `cpdownsp` outside the live stack → error, event guard (`GetEventType == 8`, decision
  recorded, result 1) and queries over `GameState`. Does not depend on the installation.
- **Arithmetic with a non-numeric operand fails on both sides**: a game script
  (`neg` on a string) crashed the oracle with `TypeError`; now both stop at the
  same offset with `ScriptVmError`, instead of inventing zero.
- **Trigger instantiated in the runtime**: `native/{include,src}/world/trigger_state.{hpp,cpp}`
  joins the ARE line (which places the trigger and can override variables) to the `.utt`
  template (defaults + `EventScript`) and to the script; `AreaObject` now carries the
  object's own `VarTable`. Tool `dao-trigger-run <root> <area> <tag>`:
  measured on `urn200ar_ruined_temple` / `urn200tr_genitivi_intro` →
  **template `urn200tr_genitivi_intro`, script `gen00tr_talk`, 17 variables,
  168 instructions, `retn`, decision `8 == 8` taken, 0 writes** — exactly the
  oracle numbers, now with no Python in the path.
- **Dialogue in the runtime**: `native/{include,src}/content/dialog.{hpp,cpp}` (GFF4 `.dlg`:
  roots 0x2EE0, nodes 0x2EE2, speech 0x2FA9 as a **talk reference** — `ValueKind::tlk`,
  only the `strref`; speaker 0x2FAA with role `OWNER`/`PLAYER`; links 0x3070) and
  `walk_dialog` in depth with a visited set. Tool
  `dao-dialog-walk <root> <resref> [--start --owner --steps]` resolves the text through the
  speech tables (core first, module after). Measured on `urn110_genitivi` from
  node 0: **624 nodes, 9 roots, 4 replies** at node 0 and the same oracle
  lines (*"My own expedition! My own team..."* → *"Why are you still here then?"* → *"Oh, so
  much preparation!..."*) — with empty continuation nodes, as in the data.
- **Dialogue conditions: they do not exist in the `.dlg`** — sweep of the **1,835 `.dlg`**:
  zero `SCRP`/`cond` markers; the nodes carry label (12100), speaker/listener
  (12202/12203, sometimes real **tags** like `aoa100cr_survivor_1`), speech (12201),
  links (12400), VO and portrait (12218, 40 nodes). The current walk is as complete as the
  data allows; what decides which replies appear lives in the module's plot/event
  logic, outside the `.dlg`.
- **Missing engine routines, measured**: `SubString` (102), `FindSubString` (103),
  `GetEventObject` (117), `SendGameEventRunDatabase` (175, recorded in
  `result.dispatched`) and `GetObjectByTag` (211) in both VMs, plus `nop2`/`op2e`
  (0x2D/0x2E) as no-ops (the width was already fixed by the 253-script sweep).
  **Semantics fix**: `IsObjectValid(OBJECT_INVALID)` was **1** in the oracle (the
  fallback created an `ObjectState` for an empty tag) and **0** in C++ — a divergence that
  led `showstats.ncs` to different branches. Now it is 0 on both sides: a reference without a tag is
  not valid.
  Measured with event context (`trigger_enter`, type 8): **57 of 253** scripts
  complete (`retn`), against 5 without an event. Remaining tail: 104 (28), 399 (28), 96 (16)
  — AI/effects/music routines that require state the runtime does not have yet.
- **Text and event routines (batch 2)**: `GetStringLength` (96), `StringToInt` (51),
  `IsStringEmpty` (104), `GetEventInteger` (113), `GetEventString` (119) and
  `SetMusicIntensity` (486, recorded as `music_intensity` in `dispatched`).
  **Measured fact**: `GetStringLength` counts **UTF-8 bytes**, not characters — counting
  characters made the oracle diverge from the runtime on every accented line.
  **Formatting**: the unknown-opcode message in C++ printed the decimal value under
  the `0x` prefix (`0x32` came out as `0x50`), which looked like a different instruction.
  With event context: **63 of 253** scripts complete.
  **Open divergence (1 of 253)**: `astest.ncs`. Traced to the instruction: at 500 a
  string `const` of **empty** string is pushed, and at 504 the `neq` compares against the slot
  below, whose value is `"1"` in the oracle and `""` in the runtime; the `jz` at 506 then jumps on
  one side and not the other. The oracle's own variable table ends with
  `RUNSCRIPT_VAR = ''`, that is, **that `"1"` has no origin in the script data** — the
  wrong side may be the oracle. I did not touch either side to "make it match" without
  understanding; it stays open with this evidence.
- **Object queries** (`ObjectState`): `GetTag` (209), `GetObjectType` (207,
  types from `script.ldf`: trigger 128, creature 32, placeable 512, area 8),
  `IsObjectValid` (206) and `GetObjectActive` (141) answer from the object's
  state. **It did not advance the frontier**: Genitivi's script stops at the same instruction
  140 at `IsModalAbilityActive` (726), which needs creature state (modal
  abilities) — which the runtime does not model yet. 10 synthetic tests + the retail one.
- **`.phy` harness fixed**: `compare_phy_scan.py` used a local reader that only
  inflated the payload when there was a declared uncompressed size (V2.2), so compressed
  V2.0/V2.1 entries fell out of the scan. Now it uses `read_entry_payload`.
- **The real reason for the 10 thousand missing was an `except Exception`**: the new digest
  threw `AttributeError` on every shape with a group and the harness swallowed it per
  entry, so 6,688 `.phy` from `Addins/` evaporated without a single log line. The
  `except` is now narrow (`OSError`, `ValueError`) and counts what it skipped — a silent
  gap in a harness is worse than a slow harness.

### Completed (phase 40 — audio)

- **Loose files**: `src/dao_port/loose_files.py` + `ResourceManager.loose`
  (`read_loose`/`find_loose`/`list_loose_extension`). Reason: 2,449 `.fsb`,
  2,417 `.fev` and 57 `.bik` are on disk and **zero** in the container index.
- **FSB4**: `src/dao_port/fsb.py` (oracle) and `native/src/audio/fsb.cpp` +
  `native/tools/dao-fsb-scan.cpp`; byte-for-byte parity on the full sweep:
  `banks 2449 samples 103439 failed 0`, codecs `mp3 86600` / `ima_adpcm 16839`,
  digest `ec84b140fbdc2fd7`, output `diff` = 0 lines.
- Recorded pitfalls: `recordSize` counts the whole record (advancing
  `2+recordSize` misaligns); `channels` is at `+60`, not `+58`.
- **FEV1 (verified part)**: `src/dao_port/fev.py` + `native/src/audio/fev.cpp`
  + `native/tools/dao-fev-scan.cpp`; full parity: `files 2417 categories
  13859 failed 0`, digest `97985aba486a4dab`, `diff` = 0 lines; 2,450 wave banks
  resolve to an existing `.fsb` and 11 do not (bus names like
  `master_reverb`/`audio_categories`, which are not sample banks).
  **Event → sample mapping derived** (`extract_sound_table`): final table
  with `(wave, event, sample index, duration_ms, volume)`, located by
  content and **validated against the `.fsb`** (the name must match and the index must
  point to the same sample). Coverage: **2,314 of 2,417 files (95.7%)**,
  **45,054 entries**; 12 without a sample bank, 69 unverified (VO language
  variants). C++×Python parity: `diff` = 0 lines. It was parity that found the
  defect: the oracle accepted partial table parsing (2,336 tables, diverging counts);
  requiring the full `count` aligned the two sides. The event objects themselves (parameters, layers) remain
  undecoded: the layout inherited from FEV1 runs 2–6 bytes past the end of every file.
- **IMA ADPCM decoded**: `src/dao_port/adpcm.py` + `native/src/audio/adpcm.cpp`
  + `native/tools/dao-adpcm-scan.cpp`, tests `tests/test_adpcm.py` and
  `native/tests/adpcm_tests.cpp`. Full sweep: **16,839 samples, 0
  divergences** between decoded frames and the declared `length`; Python×C++ parity
  on 150 samples with `diff` = 0 lines. `length` counts **frames**
  (not interleaved samples) — that was the error the verification caught, together with the
  predictor not recorded in the oracle and the improper division by channels.
  Export for listening: `dao_port.adpcm --export <bank> <sample> <out.wav>`
  (checked with `ffprobe`/`volumedetect`).
- Doc: `docs/native/phase-40-audio-fsb.md`; layout origins recorded in
  `THIRD_PARTY.md` (xoreos `6774724`, GPLv3).

### Completed (phase 41 — first playable shell)

- Record correction: the menu was **not** broken. The blank frame came from
  me having called `native/tools/render_gfx.py` (frame 0, shapes only, no labels)
  instead of `menu_shell.py` (profile frame 40, labels via talk table, hidden
  clips, layout). `--mode start` = `startmenu2.gfx`, `--mode pause` =
  `mainmenu.gfx`.
- `native/tools/bake_menu.py`: writes `<prefix>.png/.rgba/.rows/.json` from the
  frame that `menu_shell.py` draws. The button rows come from the movie (matrices
  composed from the named clips), not from the pixels — color detection was tried
  before and failed (logo and scenery as light as the text; `LoadGameButton`
  dimmed). Measured: x=604; y=388/422/490/558/592/626 for New Game, Load Game,
  Downloadable Content, Options, Credits, Quit.
- `native/tools/dao-game.cpp` (new `dao-game` binary, optional like the others
  that use SDL): window, menu frame as texture, keyboard focus (↑/↓ or
  W/S), Enter activates, Esc exits; the focus mark is composed on the CPU so that `--shot`
  records exactly what the window shows. **New Game** starts
  `dao-area-view --area bhn100ar_castle_cousland --interactive` (Human Noble
  origin; `--area` switches), `Quit` closes, `Load Game` warns that there is no save;
  `--dry-run`/`--activate` make the menu → area path verifiable through stdout.

### Completed (phase 41.1 — origin choice and keyboard on Wayland)

- `dao-game`: `New Game` now opens the choice of the six origins, each with the
  area where the story begins, all opened beforehand with `dao-area-view` so as not to
  offer a path that already fails: Human Noble `bhn100ar_castle_cousland`,
  Dalish Elf `bed200ar_dalish_camp`, City Elf `den300ar_elven_alienage`, Mage
  `bhm500ar_tower_harrowing`, Dwarf Noble `bdn120ar_royal_palace`, Dwarf Commoner
  `bdc200ar_slums`. `1`-`6`/arrows choose, `Enter` opens, `Esc` goes back; the name goes
  to the window title and six squares mark the choice, because the runtime still
  does not draw text. `--area` skips the choice; `--pick N` injects the keys to
  test without a window.
- Fixed a real keyboard defect: the fallback was
  `static_cast<SDL_Keycode>(scancode)`, which compares scancode numbers with `SDLK_*`
  values (scancode 26 is not `SDLK_w`). On Wayland `keysym` arrives 0 for letters
  (arrows and modifiers do arrive), so WASD did not walk. Now the fallback uses
  `SDL_GetKeyFromScancode` — which consults the compositor's keyboard map — in both
  binaries. Verified by build + `ctest` 33; confirmation on real Wayland was left
  to the user, who runs the graphical session.
- Verified by image: `--activate --frames 3 --shot` shows the six squares
  with the first lit; `--activate --pick 2 --dry-run` prints
  `dao-area-view … --area bed200ar_dalish_camp --interactive`. Done.

### Completed (phase 41.14 — the VM already models area transition)

- Area transition is **not** a data field: there is no `LinkedTo`/`Transition` in
  waypoints, placeables nor in the castle `.utt`. It is a script action:
  `int DoAreaTransition(string sArea, string sWaypointTag)` (action **745** in
  `script.ldf`). The signatures came from `script.ldf` itself, not from assumption.
- The VM (C++ and Python oracle, in lockstep) gained three routines: `GetParty` (83,
  returns the creature — the runtime has a single actor), `HandleEvent` (121, **recognized and
  not forwarded**: there is no per-object script registry) and `DoAreaTransition` (745,
  which **records the request** in `ExecutionResult::transitions` and returns 1; whoever loads
  the area is the host). `dao-trigger-run` now prints `transitions`.
- Measured effect: `bhn100tr_start` now runs to `retn` (it stopped at `HandleEvent`);
  `bhn100tr_night_transition` advances to `GetPlotEntryName` (665). Neither asked for
  a transition with event 8 — the real path of those triggers goes through the plot
  table, and that is the VM's next service piece.

### Completed (phase 41.13 — choosing replies in dialogue)

- The conversation stopped being a linear list. `dao::content::DialogSession`
  (`native/src/content/dialog_session.cpp`) keeps one node at a time, follows the
  **textless** nodes on its own (direction/animation cues) and, when the node has more than one
  link, offers the numbered replies. `walk_dialog` still exists for linear inspection.
- In the viewer: `1`–`9` choose the reply, `Space` advances (and refuses when there is a
  pending choice), `Esc` closes. The box shows the speech, the options and the footer
  `PRESS 1-N TO REPLY`; the options also go out in the terminal.
- Checked in `bhn100ar_castle_cousland` (`bhn100cr_guard2`, 11 nodes): the guard
  offers three replies — "Those Howe bastards! How dare they!", "Good evening, my
  lord.", "Good evening, my lady." — and choosing the first continues the conversation.
  `--talk-advance N` automatically chooses the first reply when there is a branch, so
  that the path stays verifiable without a keyboard.
- Regression covered by `native/tests/dialog_session_tests.cpp` (ctest
  `dialog-session`), built with a synthetic `DialogFile`: skips a silent node, requires a
  choice when there is a branch, applies the chosen reply, prefers the talk table over embedded
  text and handles an empty conversation.

### Completed (phase 41.12 — real text and menu without zoom)

- The 5x7 font scaled 2x at 1080p turns into blocks, not letters. With FreeType (optional,
  `find_package` in CMake) the runtime rasterizes a system TTF into an atlas at the size
  the frame needs (`--font <ttf>`, `--no-font` to force 5x7): 19 px at 1080p,
  11–13 px on smaller screens. Without FreeType or a font, it falls back to 5x7 without breaking the build.
- The menu "zoomed and the text disappeared": `dao-game` scaled the texture taking into account
  `SDL_GetRendererOutputSize` **and** `SDL_RenderSetLogicalSize`, applying the factor twice
  — at 1920x1080 the destination came out 1440x1080 in logical space, that is, 2700x2025
  window pixels. Now the blit is the whole logical rectangle.
- Verified: 1920x1080 frame with `AREA …`/`MODE …` at the top and a dialogue box
  readable in a smooth font (`bhn100cr_guard2`: "Good evening, my lord.").

### Completed (phase 41.11 — 1080p window and checked root)

- `dao-game` opened the window at 1024×768 (the size of the menu movie itself) and did not
  pass any size to `dao-area-view`, which fell back to its default. Now it opens at
  1920×1080, accepts `--width/--height/--fullscreen` and passes the same size to the
  area. The menu stays in the movie's coordinate space (`RenderSetLogicalSize`),
  because the row positions come from the composed matrices of the `.gfx`.
- An empty root (an undefined shell variable becomes an empty argument) opened the menu and only
  failed when entering the area. `dao-game` now refuses immediately, with the fish hint
  (`set -x ROOT ...`).
- The software fallback no longer runs when the viewer exits with code 2
  (invalid argument): the message "GPU window failed" hid the real cause.

### Completed (phase 41.10 — conversations inside the area)

- `dao-area-view` now converses: `T` finds the nearest creature that has a
  dialogue and opens the box; `Space` advances, `Esc` closes. Each line also goes to the
  terminal (`dao: <speaker>: <text>`), which is how this is verified without a keyboard:
  `--talk` opens the conversation on the still frame and `--talk-advance N` advances N lines.
- Right field: creatures use **`DialogResRef`** in the `.utc`; **`Conversation`** is a
  *placeable* field (`.utp`). Reading only `conversation` resulted in "no conversation" for
  all 57 creatures in the castle — the data was there, in the neighboring field.
- Textless nodes (direction/animation cues, or an unresolved strref) are skipped and
  counted in the terminal, instead of becoming an empty box.
- Checked in `bhn100ar_castle_cousland`: `bhn100cr_servant_m` → 6 nodes, 3 with text
  ("We must get out! They're slaughtering everyone!", "Maker help us all! We're
  going to die!"), box drawn with a translucent panel, `2/3 SPACE NEXT ESC CLOSE`.
- HUD and box now scale with the frame height (1x per 480 lines): at
  1080p the text comes out 2x. Before it was 1x at any resolution and unreadable at 1080p.
- Defect found: the box and the HUD shared meshes; the box clears the
  buffers and the backends rasterize after writing the whole frame, so the HUD at
  the top disappeared. Now they are separate meshes.

### Completed (phase 41.9 — HUD drawn by the GPU)

- The viewer HUD existed only in the software path: the text was blended
  into the pixels returned by `resolve()`, and `--present` returns no pixels. Now the
  text is **geometry**: `dao/ui/hud.hpp` builds glyph quads from a
  128×32 atlas of font5x7 and draws them in screen space, with the same code in both
  backends.
- Two new renderer features, both required for overlay:
  `DrawItem::blend` (`Opaque`/`Alpha`, source-over in the software rasterizer and a
  second pipeline with blending in Vulkan) and `DrawItem::depth_test` (overlay must not
  be tested against the wall in front of it).
- `Backend::mark_dynamic` handles the Vulkan mesh cache (indexed by the
  `MeshData` address): the HUD text changes every frame, so that mesh is
  always re-uploaded instead of becoming a stale cache.
- Defect found along the way: the HUD `MeshData` must survive
  `resolve()` — the backend only keeps a pointer and rasterizes later. A local
  scoped mesh corrupted the frame (the first glyph of each line disappeared). Now the
  mesh lives in the loop/frame scope.
- Verified in both backends: software `--offscreen` (`hud_fixed.bmp`) and
  `--backend vulkan --offscreen` (`hud_vk.bmp`), both with "AREA …/MODE …/EYE …/
  PLAYER …/TARGET …" readable and correct gold/white. `DAO_HUD_DEBUG=1` shows
  viewport, scale and the first HUD vertex.
- Regression covered by `native/tests/hud_tests.cpp` (ctest `hud`): quad
  geometry in screen space, character outside the font, source-over blending checked
  pixel by pixel, and overlay ignoring the depth buffer.

### Completed (phase 41.8 — GPU as the default in the game)

- `dao-game` now starts the viewer with `--present` by **default**; the
  software path is for validation, not for playing. `--software` forces the CPU.
- If the Vulkan window does not open (driver/compositor), `dao-game` re-runs in
  software and says why (`GPU window failed (status N); retrying...`) instead of
  leaving the player with nothing. Verified with `--viewer /bin/false`, which makes
  the first run fail on purpose.

### Completed (phase 41.7 — the cost is rasterization; and a protected model does not bring down the area)

- Measured with 40 creatures at 1920×1080 on the software path: frame **19.6 ms**
  being **draw 2.81 ms + resolve 15.94 ms** (~51 fps at the limit). The software
  backend's `resolve` is the rasterization: cost proportional to triangles and covered
  pixels — exactly the curve the user saw (5% with nothing in front, 70% with
  one model). It is not conversion or upload: it is drawing on the CPU.
  To play: `--present` (GPU, no readback) or `dao-game --gpu`.
- Defect found when raising `--limit`: `house_cat` uses
  `C_CATa_*` from `Addins/dao_prc_cp_2/.../modelhierarchies.erf`, a **protected**
  payload (bytes start with `98 45 11 b7`, not a GFF signature). `parse_mmh`
  threw and the exception **aborted the whole area**. Now each model is read in
  `try/catch`: the actor is skipped, the total is reported
  (`skipped 1 unreadable model(s): protected addin payload, left opaque on purpose`)
  and the area continues — 57 creatures load, 56 with geometry.

### Completed (phase 41.6 — per-frame cost: unnecessary copy and a loop without pacing)

- Diagnosis of "50% CPU and heat": the interactive loop **had no
  pacing** — on the software path it spun as fast as the CPU
  allowed, and each frame went through an RGBA→BGRA conversion of 1 M pixels
  (threads per row) before the texture upload.
- Fix 1: the texture became `SDL_PIXELFORMAT_ABGR8888`, whose byte order
  in memory is R,G,B,A (verified with `SDL_MapRGBA`/`SDL_GetRGBA`, not by
  reading the render target), so the frame is sent **as is** and the conversion
  pass was removed.
- Fix 2: `--fps N` (default **60** in software, **0** with `--present`, where
  vsync rules); the loop sleeps the rest of the budget instead of spinning.
- Instrumentation: `DAO_FRAME_STATS=1` prints every 120 frames the frame time,
  what was drawing and what was resolve, plus the estimated fps.
- Measured (20 creatures): 1280×720 → draw 1.34 ms + resolve 1.01 ms, frame 3.2 ms;
  1920×1080 → draw 2.88 ms + resolve 1.08 ms, frame 5.6 ms. CPU for 200 frames dropped
  from 3.01 s (3.0 s before, with the conversion) to **2.51 s** at 720p; without a limit the
  same work yields ~105 fps at 720p and ~179 fps at 1080p.
- `dao-game --gpu` starts the viewer with `--present` (GPU, no readback).
  Recorded note: the HUD is still only drawn on the software path; with
  `--present` the frame goes straight to the swapchain.

### Completed (phase 41.5 — own font, HUD and menu with text)

- The runtime started **writing text**: `native/include/dao/ui/font5x7.hpp` (5x7,
  advance 6, `draw_text` and `draw_text_blended`). Before, the menu only had text because the
  frame came baked from `menu_shell.py`; now the HUD and the menu draw letters.
- `dao-area-view`: HUD with area, mode, frame, eye, player position, distance
  travelled and blocks, plus the controls line; drawn before packing the
  texture, so it appears the same in the window and in `--offscreen`.
- `dao-game`: the origin choice became a readable list
  (`1 HUMAN NOBLE bhn100ar_castle_cousland` …) with the choice in gold, instead of the
  six squares; the window title stopped being the only channel.
- Recorded pitfall: `Surface::rgba` is top-down (the `write_bmp` flips for BMP);
  the first HUD came out upside down.
- New test `dao-font-tests` (ctest **35**): glyph bits, lowercase folding,
  advance by scale, clipping and unknown character.
- HUD shows `TARGET <tag> <d> M` of the creature nearest the player (radius 12 m).
  Localized names do not work yet: `bhn100cr_duncan.utc` has no `FirstName`
  nor `LocalizedName`, so the channel is the `Tag` — always present.

### Completed (phase 41.4 — head for those using a single-body model)

- `bhn100cr_duncan` appeared **without a head**: his appearance line names a
  body model (`nm_bdy_duna`) and the `.mor` merge (face/eyes/eyelashes/hair/beard)
  was **inside** the `appearance->model.empty()` branch, so whoever came from a single
  model never received a head. The `.mor` is independent of whether the body is modular or whole:
  the merge now applies to both cases. Verified on `duncan`: meshes
  `nm_bdy_duna_0..3` + `HM_UHM_BASa_0`, `hm_uem_basa_0`, `hm_har_duca_0`,
  `hm_brd_duca_0`, `hm_ulm_basa_0`; render with head and beard, seamless neck.
- Known and recorded divergence: the Python oracle (`actor_binding.py`) has the same
  branch and no `.mor` reader, so there those actors remain headless. Closing it
  requires implementing the `.mor` reader in Python; for now digest parity does not cover
  morphology heads.

### Completed (phase 41.3 — neck: the cause was the race prefix)

- "NPCs without a neck" measured before touching anything: each piece was measured in the model space
  and in world space (`DAO_ACTOR_BBOX=1`). The head was **not** displaced — the
  assembly reproduced the asset. `DAO_HEAD_LIFT=0.06` produces a gap, not a neck, which
  ruled out a hidden offset.
- Real cause: the body pieces used only the `.utc` gender (`hf`/`hm`), so
  **elves and dwarves wore human clothing**. Measured: `hf_cth_comk` top 1.567,
  `ef_cth_comk` 1.442, `df_cth_comk` 1.311, elven head 1.372–1.612 → the elf
  `bhn100cr_iona` had 19.5 cm of head inside the coat. The human
  `bhn100cr_father` had 10.7 cm and looked right, which is why only part of the NPCs
  revealed the defect.
- Fix: `<race><gender>` prefix derived from appearance (Python `body_prefix`,
  C++ `assemble_body`), applied to equipment, naked pieces and head. Verified on
  `iona`: pieces `ef_*`, coat top 7.529 → 7.404 (world), head 7.334 → 7.574,
  neck visible in the render. `pytest` **425**, `ctest` **34**.
- Permanent tools: `DAO_ACTOR_BBOX` (limits per piece) and `DAO_HEAD_LIFT`
  (displacement experiment, not a fix).

### Completed (phase 41.2 — launch the viewer and keys by scancode)

- `dao-game` called `dao-area-view` through `PATH` and failed with
  `sh: dao-area-view: command not found` when started from the repo root. Now it
  resolves the binary **next to itself** (`/proc/self/exe` → `dao-area-view`,
  with `argv[0]` as fallback and `PATH` last); `--viewer <path>` forces
  another one. Verified: `--activate --pick 3 --dry-run` prints the absolute path
  `/…/native/build/dao-area-view`.
- Game keys are now read by **scancode**
  (`native/include/dao/input/keyboard.hpp`, `dao::input::effective_key`): the
  `keysym` SDL delivers on Wayland arrives 0 for letters (arrows and modifiers
  resolve), and both the scancode-to-`SDL_Keycode` cast and
  `SDL_GetKeyFromScancode` depend on the compositor's keymap. The physical map
  is what matters for WASD. `DAO_KEY_DEBUG=1` now also prints the effective
  key. New test `dao-input-tests` (ctest **34**) pins the `sym 0 +
  scancode` case.
- Confirmation on real Wayland remains the user's: if the keys still do not
  respond, `DAO_KEY_DEBUG=1` says whether the event arrives and how it was interpreted.
- `read_png` in `src/dao_port/gfx.py` (8 bits, RGB/RGBA, filters 0–4) with a round-trip
  test; there was no PNG decoder in the environment and the bake needed to read its
  own frame.
- Verified: `SDL_VIDEODRIVER=dummy ./native/build/dao-game <root> --menu
  native/build/menu/title --frames 2 --shot native/build/scratch/game_menu.bmp`
  produces the title with the gold mark on *New Game* (image check;
  headless through the `dummy` driver, since the real window depends on the user's
  graphical session). `pytest` **424**, `ctest` **33**.

### Completed (phase 42.1 — physics: area shape probe)

- `native/tools/dao-physics-probe.cpp` (`dao-physics-probe`) dumps the collision of
  an area to JSON, at the shape level that Jolt will consume: the `.opf`
  static geometry (actors with box/capsule/sphere/mesh shapes — pose, group, dimensions/
  radius/height and the mesh geometry) and the `.phy` of the models placed in
  world space (meshes with vertices/indices and primitives). No engine.
  `--no-static`/`--no-models` isolate each source, `--vertices` embeds the arrays,
  `--pretty` indents; accepts an environment name, directory, `.arl` or `.opf`.
- FNV-1a64 digest over the whole tree (mesh vertices as float32,
  poses/dimensions as double, paths relative to the root), compared with the
  oracle `native/tools/compare_physics_probe.py`. **Parity in the 4 scenarios**:
  `lak401d` full `85c14e4479a5b57e`, `--no-static` `d7f0e7428d957d25`,
  `--no-models` `6173570e45f020ea` and `den510c` without `.opf` `6d5e418e6daf2409` —
  digests and counts identical on both sides.
- `lak401d` measured: static = 246 meshes, 6,128 vertices, 9,589 triangles,
  1,873 actors (1,668 box, 660 capsule, 16 sphere, 246 mesh); models =
  2,796 instances, 1 missing (`lak401d_19600_ll`). The probe joins the two
  already validated sources (`dao-opf-scan`/`dao-area-collision-scan`) at the shape level, which
  is what feeds Jolt in step 2.

### Completed (phase 42.2 — Jolt behind the physics interface)

- **Jolt Physics vendored** in `native/third_party/JoltPhysics/` (MIT, commit
  `188b780e`, v5.7.0, `LICENSE` preserved; row in `THIRD_PARTY.md`). The
  `native/CMakeLists.txt` compiles only the core: compute/hair/cloth off
  (`JPH_USE_VK`/`DX12`/`MTL`/`WGPU`/`CPU_COMPUTE`), profiler, debug renderer,
  install, LTO and `-Werror` off. Linked `PRIVATE` to `dao_core` —
  no Jolt type leaks into the public interface.
- `dao::physics::World` interface (`native/include/dao/physics/world.hpp`):
  `BodyDesc` (box/sphere/capsule/mesh shape, static/dynamic, Z-up world `Pose`,
  half-extents, radius, height, density, friction, restitution),
  `add_body`/`remove_body`/`step`/`body_pose`/`body_active`/gravity/
  `body_count`/`backend_name`. Two backends: `make_null_world()` (the game
  stays on it, no behavior change) and `make_jolt_world()`.
- `JoltWorld` (`native/src/physics/world.cpp`): registers allocator/Factory/types
  once per process (`std::call_once`), 10 MB `TempAllocatorImpl`,
  `JobSystemThreadPool` (cores - 1), `PhysicsSystem` with 2 object layers
  (static/moving) and 2 broadphase layers; the game's shapes become
  `BoxShapeSettings`/`SphereShapeSettings`/`CapsuleShapeSettings`/
  `MeshShapeSettings`; row-major pose becomes `Quat` via `Mat44::GetQuaternion`.
  Default Z-up gravity `(0,0,-9.81)`.
- **Recorded pitfall**: `TempAllocatorImpl` as a member with a list
  initializer runs **before** the constructor body, that is, before
  `RegisterDefaultAllocator()` — `AlignedAllocate` still null, call to `0x0`
  (segfault). Fixed by moving it to a `unique_ptr` created in the body, after the
  registration.
- Hermetic test `dao-physics-world-tests` (ctest `physics-world`), without touching
  the installation: null backend (ids, count, pose unchanged) and Jolt backend
  with a dynamic box falling from z=5 onto a box floor and onto a
  mesh floor (2 triangles) — it rests at **1.5 m** (floor top 1.0 +
  half-extent 0.5) in both cases and sleeps. **ctest 38/38**, `pytest` 425.

### Completed (phase 42.3 — area static geometry in Jolt and box drop)

- `dao::physics::add_collision_scene` / `add_model_collision`
  (`native/src/physics/world_builder.cpp`): convert the `.opf` static geometry
  (local meshes + instance world pose, and box/capsule/sphere
  primitives; box **half-extent** = dimensions/2) and the positioned `.phy`
  (meshes already in world space, primitives with world pose) into Jolt
  static bodies.
- `native/tools/dao-physics-drop.cpp` (`dao-physics-drop`): resolves the area,
  builds the Jolt world (5,190 static bodies in `lak401d`: 246 meshes + 2,344
  `.opf` primitives + ~2,600 model bodies) and drops a dynamic box.
- Test in `lak401d`: the box **collides and sleeps** on the flat floor. At `(10, 120)`
  the box's collision surface is within 0.2 mm of the oracle. The **+5 cm** seen then
  was *not* Jolt's convex radius (resolved in phase 42.10: convex radius rounds box
  corners inward and the faces still reach the half extent; the offset disappeared
  with the `.phy` box half-extent fix of phase 42.9, and after it the drop rests at
  `14.11317` against the oracle `14.113`).
- The handoff point `(-11.52, 16.40)` is a **ramp** (the box slides and, from the
  top, slides out of the world); the old reading "floor 1.256 vs 3.83" was
  two different coordinate systems — collision and visual are coherent
  (phase 39.2 had already measured it). The correct test is "the box rests on the
  collision floor", and it closes with `height_at` within less than 1 cm.
- Hermetic test `test_world_builder` in `dao-physics-world-tests`: synthetic
  scene (mesh + box) and model (mesh + sphere) become 4 bodies; the box
  falls onto the mesh and stops at 1.5. **ctest 38/38**, `pytest` 425.

### Completed (phase 42.4 — character controller with CharacterVirtual)

- `dao::physics::Character` + `CharacterDesc` (`world.hpp`): Z-up capsule
  (radius, total height, feet position, maximum slope angle, mass) with
  `move(direction, velocity, dt)`, `position()`, `on_ground()`. `World::
  add_character` in both backends: null (kinematic move, always on the ground) and
  Jolt (`CharacterVirtual`).
- `JoltCharacter` (`world.cpp`): the Jolt capsule is **Y-up**, so it rotates +90° in
  X to Z-up and moves the bottom to the origin (the character position is the
  feet), as in the Jolt example; `mSupportingVolume` accepts contact on the bottom
  sphere, `mEnhancedInternalEdgeRemoval`, stairs (`mWalkStairsStepUp` 0.4 m)
  and stick-to-floor (`mStickToFloorStepDown` 0.5 m) in Z. Gravity `(0,0,-9.81)`
  accumulated in velocity; `ExtendedUpdate` against the static geometry.
- **Pitfall 1**: `CapsuleShapeSettings` on the stack passed to
  `RotatedTranslatedShapeSettings` (which takes ownership via `RefConst`) corrupts the
  heap — use `new CapsuleShape`. **Pitfall 2**: the Jolt capsule is Y-up; without
  the rotation the character lies down and goes through the floor.
- Hermetic tests `test_character_null`/`test_character_jolt` (ctest
  `physics-world`): stop standing on the floor (feet at 1.0), stop at the wall, climb a
  ramp, fall off the edge (stays in the air). **ctest 38/38**.
- `native/tools/dao-physics-walk.cpp` (`dao-physics-walk`): walks the
  character over the real static geometry. In `lak401d`, the feet settle at **14.11**
  (oracle `height_at`) and walk ~4.6 m staying on the ground.
- Follow-up done in phase 42.8: the shell's `WalkGate` (per-step veto) was
  replaced by `Character` — nav keeps deciding what is walkable, and the capsule
  decides the physical step.

### Completed (phase 42.5 — navigation: nav route + CharacterVirtual step)

- `dao-physics-walk --to X Y` follows the **route computed by nav**
  (`NavGrid::parse_from_arl` + `find_path`), waypoint by waypoint, over Jolt's
  real static geometry. It is the "nav decides what is walkable, the capsule decides the
  physical step"; the shell's `WalkGate` (per-step veto) integration followed in phase 42.8,
  with the mechanism already proven.
- Measured in `lak401d`: the character settles on the collision floor (feet ~0.1 m from
  `height_at`) and follows the route staying on the ground. Where the route crosses a ramp
  of ~56° (above the 45° of `max_slope_angle`) or a collision obstacle the
  grid does not model, the capsule **stops** — correct result: the real collision has
  more authority than the nav grid.

### Completed (phase 42.6 — dynamic bodies and pushing)

- Dynamic bodies already existed (`add_body` with `dynamic=true`); what was missing was
  proving that the character **pushes** them. `CharacterVirtual` pushes bodies in the
  `MOVING` layer (force limited by `mMass`/`mMaxStrength`); interleaving
  `character->move` and `world->step`, the body receives the impulse and integrates.
- Hermetic test `test_character_pushes_body` (ctest `physics-world`): a light dynamic
  box (friction 0.1) is pushed by the character and moves >0.1 m.
- `dao-physics-walk --push`: creates an **upright dynamic capsule** (Jolt's Y-up
  capsule rotated +90° in X to Z-up, via `pose_from`) in front of the
  character and pushes it. In `lak401d`, the capsule is pushed **4.9 m** across the
  flat floor (14.11 m), with the character on the ground the whole time. It is the plan's "capsule +
  push"; props follow the same path.
- Missing for "game physics" (next): wire the **real actors** (creatures)
  as dynamic capsules reading the `.phy` — and then confirm the capsule axis
  convention in the data (PhysX is Y-up, oriented by the quaternion) against what the
  game expects. **ctest 38/38**, `pytest` 425.

### Completed (phase 42.7 — real actors from the `.phy`)

- **The `.phy` tree mirrors the model skeleton**: it is an `mdlh` hierarchy of
  `node` structs with the same names and parents as the `.mmh` skeleton. Shapes
  hang from `cobj` under a bone node and their stored pose (`6060`/`6061`) is
  **relative to that bone's bind pose**. `PhyShape` now carries the enclosing bone
  node (`PhyShape::bone` in C++, `PhyShape.bone` in the oracle); shape order and
  the scan digests are unchanged (19,451 labels still in parity).
- **Capsule convention, measured against the meshes** (average signed distance
  from the part mesh vertices to the capsule surface over boots, armor, head and
  gloves): the capsule's long axis is the shape's **local +Z**, the shape
  position is **one cap centre**, and `6073` is the distance between the two cap
  centres. That convention scored 0.010–0.015 m (boots −0.018); axis Y/X and a
  centred origin scored 0.03–0.10 m. So it is **not** the PhysX Y-up/centred
  assumption; `world_builder.cpp` converts to the `BodyDesc` capsule convention
  (axis +Y, origin at the centre, full height = `height + 2 * radius`) via
  `centre = pos + R·(0,0,h/2)` and `R · Rx(+90°)`.
- **Compound bodies** in `dao::physics::World`: `BodyShape::compound` with
  `BodyDesc::parts` (primitive parts with local poses) maps to Jolt's
  `StaticCompoundShapeSettings`; a compound of convex parts is allowed on a
  dynamic body. Hermetic test `test_compound_actor_body` (a box + a `.phy`
  capsule falls, rests and is pushed).
- **`read_actor_collisions`** (`native/src/world/actor_collision.cpp` and the
  mirrored oracle `src/dao_port/actor_collision.py`): for each creature object,
  template `.utc` → `Appearance_Type` → `assemble_body` (or the pre-modelled
  body) → meshes, deduped by base (`_0/_2/_3` are one geometry) → the `.phy` and
  `.mmh` skeleton of each part → every capsule/box/sphere placed through
  `bone_bind_pose * shape_pose`. `add_actor_collision` turns that into one
  dynamic compound body per creature.
- **`dao-physics-actors`** (`native/tools/dao-physics-actors.cpp`): loads an
  area's creatures into the Jolt world. In `urn200ar_ruined_temple` (`lak401d`):
  **79 creatures, 0 missing templates, 0 missing `.phy`, 1,437 shapes, 79 dynamic
  bodies** (+ 5,190 static). Walking into the ash wraith at
  `(-0.152, 233.686, 17.993)` pushes it **0.83 m** in 60 steps at 2 m/s.
- **Parity**: the actor digest matches byte for byte between C++
  (`dao-physics-actors`) and the oracle (`native/tools/compare_physics_actors.py`):
  `7ddf2306b8ddbc4e`. That required compiling `dao_core` with
  `-ffp-contract=off`: Jolt exports `-mavx2 … -mfma` PUBLIC, and at `-O3` the
  compiler contracted `a*b + c` into an FMA, producing 1-ulp pose differences
  against Python.
- **Known limits**: 19 of the 79 actors move >5 cm while settling — their ARE
  spawns lie over holes in the sparse `.opf`/`.phy` collision soup or their
  capsule feet extend below the actor origin (the ash wraith's `.phy` capsules
  reach z −1.14 local); that is the data, not the builder. `.opf` capsules
  (static scene) keep their old centred/Y-up convention; only `.phy` capsules
  were remeasured. **ctest 38/38**, `pytest` 426.

### Completed (phase 42.8 — the shell walks on the CharacterVirtual capsule)

- **`WalkGate` is gone.** `dao-area-view` now builds a `WalkBody`: a
  `CharacterVirtual` capsule (1.8 m, radius 0.3 m, feet at the position) over the
  Jolt world assembled from `read_area_collision` (the `.opf` static scene plus
  every placed model's `.phy` — the same world `dao-physics-walk` builds). The
  shell's own `CollisionSoup` is kept for `--floor` probes and collision counts.
  If an area has no environment, the body falls back to the null backend (a
  kinematic capsule, nav only) and the shell still runs.
- **Interactive `--walk`** builds the physics world lazily on the first step on
  foot (the free camera pays nothing), settles the capsule and then calls
  `Character::move` each frame; nav still refuses a step into a non-walkable
  cell. Measured in `urn200ar_ruined_temple` at the teleport `(0.42, 2.72)`
  (`SDL_VIDEODRIVER=dummy`, `--auto-forward --frames 90`):
  `walk: physics jolt bodies 5190 at (0.42, 2.72, 0.02)`, then
  `interactive frames 90 travelled 2.14 m blocked 61 final (1.63, 4.49)`
  (blocked by nav at the hall edge, as heading 0 predicts).
- **`--walk-test N`** spawns one character per heading on the same world and
  fans 16 directions, stopping on `nav` (grid), `wall` (capsule blocked),
  `fall` (feet dropped > 0.45 m: a hole) or staying `open`. At the temple spawn
  `(0.42, 2.72)`: 5,190 physics bodies, start floor 0.018 (matches the soup
  `0.017625`), most headings identical to the old gate because nav binds;
  headings 7/8 now stop on a physical wall 0.1–0.2 m earlier, and heading 12
  walks down the slope to floor −0.995 before hitting a wall (old gate refused
  the descent at 4.20 m as a step). 16/16 headings reachable, best 6.00 m.
- **`--path`** walks the nav route physically: from `(0.42, 2.72)` to
  `(0.42, 8.72)` it reproduces the old result — `path cells 13 ...`,
  `walk path travelled 6.20 m refused 0 end 0.42 8.92 floor 0.02 (0.02..0.02)`,
  `triggers 60 crossed 0`.
- **Known limits**: the interactive shell now depends on Jolt being available
  (null fallback if the environment fails to load); the capsule can walk off a
  ledge where the .opf/.phy collision has a hole (that is what the `fall` reason
  reports in the walk test). **ctest 38/38**, `pytest` 426.

### Completed (phase 42.9 — placeable props in physics, `.phy` box fix)

- **Placeables have collision and it is now read.** Every ARE `placeable`
  resolves `.utp` → `Appearance` → `placeable_types.gda` → `<model>.mmh` +
  `.phy`; the shapes are boxes/spheres/capsules on the model's `GOB` node
  (same conventions as actors). New `dao::world::read_placeable_collisions`
  (`native/src/world/placeable_collision.cpp`), oracle
  `src/dao_port/placeable_collision.py`; the placeable table loader moved out of
  `dao-area-view.cpp` into `dao::world::load_placeable_table`.
- In `urn200ar_ruined_temple`: **64 placeables, 0 missing templates/models/phy,
  128 shapes** (86 boxes, 37 spheres, 5 capsules).
- **`.phy` box `dimensions` are half extents** (measured with the props):
  `plc_cabinetorn01_0` Box10 `0.611 × 0.285 × 1.381` at `(-0.002, -0.004, 1.381)`
  matches mesh half extents `0.606 × 0.285 × 1.381` (centre `z 1.394`);
  `plc_lrgwddrr_01_0` Box21 `1.358 × 0.126 × 1.970` at `(1.386, 0, 1.994)`
  matches `1.389 × 0.135 × 1.947`. Previously `add_model_collision` and
  `add_actor_collision` halved them, making every `.phy` box half size. Recorded
  in `docs/reverse-engineering/phase-38-static-physics.md`; `.opf` box
  semantics still unmeasured.
- **Consequences of the box fix** (measured): `dao-physics-drop` at `(10, 120)`
  now sleeps at floor `14.11317`, exactly the oracle `height_at` `14.113`
  (before: `14.153` on the halved wall box; the drop box slides to
  `(10.02, 118.48)` off the correctly larger collider); actor settle drift in
  `urn200ar_ruined_temple` drops from 1.179 m to 0.794 m (17 moved) with the
  digest unchanged `7ddf2306b8ddbc4e`; the clean walk point is now
  `(0, 235)` — feet rest at `17.993` = oracle `17.993`, walks 4.0 m and pushes a
  dynamic capsule 3.0 m (the old `(-15, 120)` point sits in the footprint of
  `TVI_wall_01_0`'s real box, `4.0 × 0.078 × 2.75` half extents at `z 12.805`,
  so the old `14.11` floor was the halved wall top).
- **`add_placeable_collision`** (`world_builder`): static bodies by default (the
  game's placeables are immovable), or one dynamic compound body per prop with
  `dynamic=true`. **`dao-physics-props`** + `native/tools/compare_physics_props.py`
  with digest parity `9d21c1e41e625345`: static mode adds 128 bodies; dynamic
  mode creates 64 compound bodies (22 move >5 cm while settling: doors, chests
  and walls whose ARE placement assumes immovable colliders, and the vase falls
  5.3 m through sparse floor). Push proof on a low-friction crate
  (`--tag genip_crate_wood_large --dynamic --density 100 --friction 0.1 --at -84
  118.69 --dir 1 0 --feet-z 11 --steps 120 --push`): 1 prop pushed **0.230 m**.
  Note: Jolt's `CharacterVirtual` default `maxStrength` is 100 N, so the same
  crate at density 1000 / friction 0.5 moves only 0.013 m (tuning knob later).
- **Shell**: `build_walk_body` adds the 128 placeable colliders as static
  bodies, so the temple world is 5,318 bodies. `--walk-test 60` at
  `(0.42, 2.72)` still reaches 16/16 headings, best 6.00 m, but headings
  11/12/13 now stop on the sealed door/walls (heading 270° from 4.50 m to
  1.70 m — previously the capsule walked through the sealed door); `--path`
  `(0.42, 2.72) → (0.42, 8.72)` is unchanged (`6.20 m refused 0 end 0.42 8.92`).
- Hermetic test `test_placeable_bodies` in `physics-world` (static box blocks
  the character; dynamic compound box rests and is pushed) and Python
  `tests/test_placeable_collision.py` mesh-name rules. **ctest 38/38**,
  `pytest` 428.

### Completed (phase 42.10 — PhysX `skinWidth` vs Jolt convex radius)

- **The game data answers it: `skinWidth` is 0.05 m.** Every `.opf` shape
  descriptor carries `<skinWidth>0.050000001</skinWidth>` (= float32 `0.05`):
  verified across 28 sampled `.opf` files (including `lak401d`, `den510c`,
  `brc*`, `ost*`, `oth*`) — **18,888 shapes, one single value**; `lak401d.opf`
  alone has 2,590 shapes. Jolt's `cDefaultConvexRadius` (`PhysicsSettings.h:16`)
  is also `0.05f`, so the two numbers already agree.
- **They are different mechanisms, and the old "+5 cm" worry was false.**
  Jolt's convex radius rounds box corners *inward*; the box faces still reach
  the half extent. Measured: `dao-physics-drop --area lak401d --at 0 235` rests
  with centre `18.493414` for half extent 0.5 → bottom `17.993414`, equal to the
  `.opf`/soup floor `17.993` (no gap, no 5 cm). The old 4 cm offset at
  `(10, 120)` disappeared with the `.phy` box fix of phase 42.9.
- **The value is now read and honoured instead of assumed:**
  `OpfShape`/`CollisionPrimitive` (C++ and the Python `physics_scene`/
  `collision_scene` oracles) expose `skin_width` from `<skinWidth>`;
  `BodyDesc::convex_radius` (default 0.05) is passed to Jolt's
  `BoxShapeSettings`; `add_collision_scene` sets it from the `.opf` shape.
  `.phy` shapes have no skinWidth field (kept at the 0.05 default, matching the
  `.opf` value). `.opf` box `dimensions` semantics remain unmeasured.
- Tests: `test_opf` (C++) and `test_physics_scene`/`test_collision_scene`
  (Python) parse `<skinWidth>0.050000001</skinWidth>` and assert 0.05; probe
  parity unchanged (`85c14e4479a5b57e` both sides). **ctest 38/38**,
  `pytest` 428.

### Completed (phase 42.11 — trigger volumes fire the gameplay script)

- **Trigger geometry is the ARE `Geometry` list.** A placed trigger row has a
  polygon of 3+ points relative to the trigger position; local XY is the polygon,
  each vertex Z is its terrain height (the polygon lies on the ground; containment
  ignores Z, vertical prism). `AreaObject.geometry` (C++ and Python) carries it;
  `compare_area_objects.py` and `dao-area-objects` hash it; digest parity over all
  680 areas.
- **The ARE also holds tagless, template-less polygons** (editor volumes with no
  `.utt`/script): 42 of the 60 temple trigger rows have no tag/template and are
  skipped by `read_trigger_volumes`.
- **Walking fires the game's trigger script.** `dao::world::read_trigger_volumes` /
  `trigger_contains` (inverse quaternion, even-odd crossing test) plus
  `run_trigger_event` (join the ARE row to its `.utt`, run `EventScript` in the VM
  with `trigger_enter`, event type 8). `dao-area-view --path 0.42 2.72 0 27` in
  `urn200ar_ruined_temple` now crosses the real volumes `gen00tr_talk` (step 153,
  168 instructions, halted retn) and `gentr_party_trigger` (step 256, 72
  instructions, halted retn); interactive walking prints `trigger entered` when
  crossing into the polygon (measured from `--at 0 24.5 1 --walk --auto-forward
  --frames 150` at `(1.18, 26.23)`).
- Python oracle `src/dao_port/trigger_volume.py` (`read_trigger_volumes`,
  `trigger_contains`, `polygon_area`, `polygon_perimeter`) + `tests/test_trigger_volume.py`;
  C++ hermetic `native/tests/trigger_volume_tests.cpp`. **ctest 39/39**,
  `pytest` 431.

### Completed (phase 42.12 — the player's creature body walks)

- **The origin's creature template is now the visible walking body.**
  `dao-area-view --player <utc>` (e.g. `player_placeholder_human_m`) loads the
  `player_placeholder_{human,elf,dwarf}_{m,f}.utc` template from
  `modules/single player/data/designercreatures.erf`, assembles it through the
  same `assemble_body` path as placed actors (6 meshes / ~11,100 vertices:
  boots, chest, gloves, face, eyes, lashes — `default_player.utc` is in a
  protected Addin and stays unreadable), poses it with the standing idle clip
  (`cs_crowd.idle01`), and draws it at the walking capsule's feet. Walking
  turns the body toward the actual displacement (`player_yaw`).
- **`dao-game` passes the origin's template to the viewer:** Human Noble / Mage
  → `player_placeholder_human_m`, Dalish / City Elf →
  `player_placeholder_elf_m`, Dwarf Noble / Commoner →
  `player_placeholder_dwarf_m`; verified with `--dry-run --pick 2` (Dalish Elf
  launches `--area bed200ar_dalish_camp --player player_placeholder_elf_m`).
  All three placeholders assemble cleanly in `urn200ar_ruined_temple` (11,126 /
  11,176 / 11,206 vertices).
- **Fixed the camera-only spawn fallback:** without `--at`, interactive used to
  start at the render-space centre with Y/Z swapped; it now starts at the first
  placed creature (the party spawn, like `--walk-test`) or converts the centre
  back to area coordinates.
- **The player mesh is uploaded once and posed through the draw transform**
  (model-space vertices, `view_projection * placement` and a rotation-only
  normal matrix), so walking neither rewrites 11k vertices per frame nor makes
  the Vulkan cache destroy/recreate six GPU buffers every frame.
  Measured: 30 frames in software ≈ 4 s including area load; Vulkan offscreen
  30 frames ≈ 3 s including load.
- Docs: `docs/native/phase-42-physics-and-state.md` gap 3 and step 7 updated.
  **ctest 39/39**, `pytest` 431.

### Completed (phase 42.13 — visible area, NPC colliders, walk animation)

- **Why the walls were invisible:** `dao-game` launched `dao-area-view` without
  `--rooms --props` and interactive mode never enabled them, so only actors and
  markers were built. `dao-game` now passes `--rooms --props`, and
  `dao-area-view --interactive` defaults to rooms + props;
  `--creatures-only` opts out for validation renders.
- **Scene-extent framing no longer breaks the follow camera:** with `--rooms`
  and no `--at`, `distance` was set to `1.6 * extent` (~thousands of metres) even
  in interactive mode, putting the player camera far away and clipping through the
  level. That branch now applies only to still frames (`!interactive`).
- **NPCs collide with the walking capsule:** `build_walk_body` resolves every
  placed creature via `read_actor_collisions` and adds one static compound body
  per creature (`add_actor_collision(..., dynamic=false)`). `urn200ar_ruined_temple`
  now has **5,397** bodies (5,190 static + 128 placeables + 79 creatures);
  hermetic test `test_static_actor_body_blocks_character` in
  `dao-physics-world-tests`. `--path 0.42 2.72 0 27` still walks 24.38 m / crosses
  `gen00tr_talk` and `gentr_party_trigger`.
- **Player animation:** the body stays in bind pose and is skinned through a
  per-bone palette (software blends on CPU, Vulkan in the shader): standing uses
  `cs_crowd.idle01.ani` (6.0 s), movement uses `cmov.walkf.ani` (1.07 s), switched
  when the capsule actually moves; the skeleton has 133 nodes / 104 bones.
  Verified in a rendered walking frame (limbs asymmetric/mid-stride) with
  `player ... bones 133 idle yes walk yes`; no per-frame vertex rewrite or GPU
  buffer recreation.
- **Render speed check:** area load with rooms + props (30 rooms, 1,416 kept
  placements, 164 unique meshes) is ~9 s on this machine; 2 frames take ~9 s total
  on both software and Vulkan offscreen. Full 60-frame software runs of the room
  scene are CPU-rasterizer-bound; `dao-game` uses Vulkan `--present` by default.
- **ctest 39/39**, `pytest` 431.

### Completed (phase 42.14 — Vulkan texture pool, follow camera, wheel zoom)

- **All textures gone in the GPU window was a hard limit, not a loading
  failure:** `VulkanBackend` had `kMaxTextures = 64` (64 descriptor sets /
  128 combined-image-sampler slots). With rooms + props an origin area has
  ~195 materials (193 textured) plus masks and the HUD font atlas; after the
  64th texture `texture_set` returned `VK_NULL_HANDLE`, so rooms rendered flat
  grey and HUD glyphs became solid blocks. Raised the pool to 2048 sets / 4096
  samplers; verified Vulkan offscreen `bhn100ar_castle_cousland` now has 6,378
  sampled colours (textured stone/wood/cloth, readable HUD) instead of flat
  grey.
- **Follow camera no longer starts tens of metres away:** interactive mode
  reused the still-frame auto-framing `distance`, which room `actor_bounds`
  (actor height/occluders) inflated to ~45 m in `bhn100`. Interactive now uses
  `distance = 4.0` unless `--distance` is given, and the still-frame
  scene-extent branch runs only when `!interactive`. Added SDL mouse-wheel zoom
  (`distance` clamp 1.5..60 m; wheel up zooms in) and `WHEEL ZOOM` in the HUD
  hint.
- **Missing walls/roofs from above:** skipped room placements are mostly
  blockout blockers (`BLK_Master`/`black` materials with zero texture
  bindings): `DAO_SHOW_BLOCKOUT=1` on `bhn100ar_castle_cousland` raises kept
  placements from 2,146 to 2,841 and turns them into giant roof/ceiling shells
  that occlude the camera; they stay skipped. A few RML rooms reference mesh
  names absent from the installation (38 unique, e.g. `hrt201d_0_ll.mmh`).
  With the camera back inside the level the visible walls/floor/props render
  textured.
- **ctest 39/39**, `pytest` 431.

### Completed (phase 42.15 — animation grounding and out-of-combat clips)

- **Character half under the floor:** `.ani` translation channels are **offsets**
  added to the skeleton node's bind translation, not absolute replacements.
  The humanoid `Root` bind translation is ~1.027 m above the feet, while
  `mh_m.p.ani` has `root_translation.z ≈ -0.013`; replacing it dropped the whole
  body by ~1.04 m (capsule feet at z=0.06 but the head at z=0.62 and ankles at
  z=-0.96). `sample_poses` (C++) and `sample_local` (Python) now add translation
  values to bind. Also fixed Python `sample_local` shadowing: its single
  node-name channel map kept only one of a node's `_rotation`/`_translation`
  channels; rotation and translation maps are now separate.
- **Wrong walk and abrupt idle:** switched the player from `cmov.walkf.ani`
  (combat locomotion) to `mov.walkf.ani` (out-of-combat walk, 1.167 s, seam
  1.1°) and from `cs_crowd.idle01.ani` (6.0 s, 6.8° seam loop pop) to
  `mh_m.p.ani` (9.97 s looping idle, seam 0.0°). Added `blend_poses` (slerp
  rotations, lerp translations); `PlayerBody` crossfades 0.22 s on clip changes
  and blends the last 0.2 s of each clip into frame 0, so walk↔idle transitions
  and the idle loop do not pop.
- **Verified headless** in `bhn100ar_castle_cousland` at `(-37, -6)` (the
  `position.png` spot): idle frame shows the boots planted on the green rug with
  legs visible; walking frame 19 (`final (-37.00, -4.48)`) shows a relaxed
  normal stride with no sinking.
- **Missing walls:** already tracked in phase 42.14 / Known issues: blockout
  roof/ceiling blockers (`BLK_Master`/`black`) are intentionally skipped and 38
  unique RML mesh names are absent from the installation; deferred.
- **ctest 39/39**, `pytest` 432.

### Completed (phase 42.16 — default jog and Keypad / walk-jog toggle)

- **Default gait is now jog:** movement uses `mov.runf.ani` by default; the
  original game's Keypad `/` (and main `/`) toggles to walking with
  `mov.walkf.ani`. Speeds and animation playback rates now come from
  `apr_base.gda` (phase 42.17: jog 6.0 m/s at 1.657×, walk 1.54 m/s at 1.0×).
  Each gait change crossfades between clips through the existing `blend_poses`
  transition.
- **Removed the Shift walk-speed hack:** Shift no longer changes foot speed (it
  still boosts the free-fly camera only). Previously it made the capsule move
  faster while keeping the walk animation.
- **Input and HUD:** `effective_key` maps `SDL_SCANCODE_KP_DIVIDE` to
  `SDLK_KP_DIVIDE` (unit-tested in `input_tests`), the HUD legend now reads
  `KP/ WALK-JOG`, and the shell prints `gait: walk` / `gait: jog` on toggle.
  Verified headless at the castle spawn: default jog travels 5.71 m in 20 frames
  with the jog pose; injecting `/` at frame 2 flipped to walk (1.69 m in 20
  frames, relaxed stride).
- **ctest 39/39**, `pytest` 432.

### Completed (phase 42.17 — movement and animation speeds from `apr_base.gda`)

- **The speeds are in the data, not a guess.** `apr_base.gda` (GDA columns are
  CRC32 of the lower-case UTF-16LE name) has `Anim_*Speed` and `Game_*Speed`
  columns (columns 25–32). For the Human/Elf/Dwarf rows
  (Human `Appearance_Type` 15): `Anim_WalkSpeed` 1.54, `Anim_RunSpeed` 3.62,
  `Anim_CbtStrFSpeed` 2.0, `Anim_CbtSpeed` 3.62, `Game_WalkSpeed` 1.54,
  `Game_RunSpeed` 6.0, `Game_CbtStrFSpeed` 3.5, `Game_CbtSpeed` 4.66.
- **How they fit:** `Game_*Speed` is the character's movement speed in m/s;
  `Anim_*Speed` is the ground speed the animation set was authored for.
  The playback rate is `Game_speed / Anim_speed`: walk 1.54/1.54 = 1.0,
  jog 6.0/3.62 = 1.657459. So the data gives **6.0 m/s jog** and **1.54 m/s
  walk** (the earlier 7.0/1.6 were guesses). `.gad` label `0xFAA` was checked
  across all 5,789 clips and is a 0/1 flag (1,698 zero, 2,803 one), not a speed
  multiplier.
- **Readers:** `Appearance` in `src/dao_port/appearance.py` and
  `native/include/dao/world/appearance.hpp` now carries all eight speed fields
  (row fields 10030–10037); `dao-area-view` reads them from the player
  template's appearance and advances the walk/jog clip by
  `dt * Game_speed / Anim_speed`. Startup line reports
  `speed 1.54/6 rate 1/1.65746`.
- **Verified headless** at the castle spawn: default jog traveled 5.71 m in
  20 frames (`final -37.00 -0.29`), `/` at frame 2 switched to walk (1.69 m in
  20 frames). **ctest 39/39**, `pytest` 432.

### Completed (phase 42.18 — player hair/scalp and live NPC idle animation)

- **Player without hair/scalp:** `player_placeholder_*.utc` carries an empty
  `HeadMorph`, and the generic living head (`_uhm_basa_0` face + `_uem_basa_0`
  eyes + `_ulm_basa_0` lashes) has no cranium. Every `.mor`/`.mop` preset adds
  a `_har_*` mesh which supplies the hair/scalp (`_har_blda_0` is the bald
  scalp cap; `hm_gen_player.mor` uses `hm_har_hc2a_0`). Fallback for empty
  humanoid templates: `hm_gen_player.mor` for a human man, otherwise
  `<race><gender>1.mop` (`em_em1.mop` → `em_har_ha2a_0` for an elf man, etc.),
  finally `<race><gender>_zz_armorydefault.mor`; applied in both
  `build_player_body` and the actor loop. Headless render at the castle: player
  meshes grew 6 → 8, full hair and crown confirmed for elf and human
  placeholders (screens `native/build/scratch/hair_elf.jpg` /
  `hair_human.jpg`).
- **NPCs are live animated now:** in interactive mode placed actors are kept
  model-space in `ActorBody` objects instead of being frozen into the static
  batch. Each has its own skeleton pointer, phase from the tag hash, idle clip
  (`cs_crowd.idle01.ani`), 0.2 s loop-seam fade via `blend_poses`, and a
  per-bone palette drawn every frame; a shared `MaterialCache` avoids decoding
  the same diffuse/mask per actor. World-space actor bounds are copied back
  into the global accumulator so targeting, framing and nearest-dialogue keep
  working. Verified 40 live actors in the castle, Vulkan offscreen OK, and
  frames 2 vs 80 differ in 13,279 central pixels (no player, static camera) —
  the cast is actually moving. **ctest 39/39**, `pytest` 432.

### Completed (phase 42.19 — Vulkan palette arena overflow hid the player)

- **Cause:** the Vulkan backend had a fixed palette arena of 16 × 256 bones
  (4,096 bone matrices). Animating a full area's NPCs consumed >30k palettes
  entries per frame; the player is drawn after the cast, so its `palette_base`
  pointed past the storage buffer and the skinned player vanished (software
  backend was unaffected).
- **Fix:** `kPaletteSlots` is now 512 (8 MiB, 512 unique 133-bone actors per
  frame), consecutive draws sharing one palette pointer reuse the previous slab
  instead of re-copying 133 matrices per body part, and an out-of-space draw
  falls back to slab 0 instead of an out-of-range index.
- **Verified:** Vulkan offscreen at the castle shows the player with hair and
  full body plus all NPCs; added a `vulkan_render_tests` regression frame with
  40 distinct 133-bone actor palettes before a final visible skinned draw.
  **ctest 39/39**, `pytest` 432.

### Completed (phase 42.20 — Vulkan geometry in device-local memory)

- **Cause of the 78% GPU / ~40 fps report:** `VulkanBackend::mesh_slot` allocated
  every static vertex/index buffer with `HOST_VISIBLE | HOST_COHERENT`, so the
  GPU streamed the whole level's geometry from system RAM over PCIe each frame.
  Measured with `DAO_VULKAN_TIMING=1` on `bhn100ar_castle_cousland` (59 rooms,
  2,146 placements, 195 materials, 40 live NPCs, player): `submit+wait` was
  14.5–15.4 ms at both 640×480 and 1920×1080 (resolution-independent, as expected
  for PCIe vertex fetch), frame 21.18 ms / 47 fps; on the 120 Hz display vsync
  quantized that to ~40 fps.
- **Fix:** added `VulkanBackend::create_device_buffer`; static mesh buffers now
  stage once through a host-visible transfer buffer and copy into
  `DEVICE_LOCAL` VRAM, then the staging allocation is freed. Dynamic HUD meshes
  (rebuilt per frame, tiny) stay host-visible. Timing diagnostic now reports
  `submit+wait` separately from `resolve`.
- **Verified:** full castle `--present` at 1920×1080: frame 8.40 ms / **~119 fps**
  (vsync-limited on the 120 Hz display), `submit+wait` **0.87 ms** (was 14.5–15.4 ms).
  `ctest` 39/39, `.venv/bin/pytest` 432 passed.

### Completed (phase 41.15 — the menu and the world share one window)

- **Before:** `dao-game` spawned a separate `dao-area-view` process via `std::system`
  when an origin was chosen, so the menu window stayed alive behind a second render
  window and a GPU failure retry could open yet another process/window; closing the
  render window left the menu process running.
- **Fix:** `native/tools/dao-area-view.cpp` now builds as `dao-area-view-lib` with
  `dao::runtime::run_area_view(argc, argv, SDL_Window* shared_window)` (declared in
  `dao/runtime/area_view.hpp`); the standalone `dao-area-view` binary is a thin
  `tools/dao-area-view-main.cpp` wrapper. `dao-game` resolves the sibling path only for
  its `--dry-run` text, creates one window (`SDL_WINDOW_VULKAN` on the GPU path),
  destroys the menu texture/renderer, then calls the viewer in-process with that same
  `SDL_Window*`. The viewer reuses it for both the Vulkan swapchain and the software
  `SDL_Renderer`, leaves it alive on return, and `dao-game` destroys it once and exits.
  Closing the window now ends the game cleanly; GPU failure retries software on the
  same window; the dummy video driver skips the Vulkan window flag for headless tests.
- **Perf follow-up noted for later:** full castle interactive at 1920×1080 reaches
  ~90–100 fps at ~40% GPU / ~15% CPU on the RTX 4060; leave culling/batching
  optimization for a later pass (documented in `phase-42` Known gaps item 6).
- **Verified:** real Wayland run with `--activate --pick 1` reached
  `backend vulkan` + `presenting through Vulkan` in one process (no child `dao-area-view`)
  and `timeout`'s SIGTERM/SDL_QUIT produced the clean `interactive frames ...` exit;
  `--software` and a forced Vulkan failure (`VK_ICD_FILENAMES=/nonexistent`) both ran
  in the same window; `SDL_VIDEODRIVER=dummy --activate --pick 1 --dry-run` still prints
  the standalone command (with `--present`) and `--frames 2 --shot` still writes the
  menu frame; `dao-area-view` standalone wrapper builds and runs. `ctest` 39/39,
  `pytest` 432.

### Completed (phase 41.16 — loading screen from `load_town.gfx`)

- **Loading screen:** choosing an origin now shows the game's loading screen before
  the area appears. `native/tools/bake_loading.py` composes a 1280×768 plate from the
  shipped `load_town.gfx` assets: parchment-map background `load_town_I51.dds`, the
  white-matte blood decals `I29/I2C/I47` multiplied onto it, and the knot emblem
  `I5A/I57` at the movie's own `(479,358)` origin. It also reads
  `vlowlevelloadhints.gda` + the core talk table into `loading.hints`, cleaning
  `<InventoryKey/>` → `I`, `<PauseKey/>` → `Space`, mouse tokens, etc. Outputs are
  `loading.{png,rgba,stage,hints}` next to the menu bake; `bake_menu.py --mode start`
  now runs it automatically.
- **Runtime:** `dao-game` draws the hint at top center (wrapped/centred, dark brown
  serif) and `Loading...` at bottom center (gold serif) with FreeType, presenting the
  frame through the existing menu `SDL_Renderer` on the shared window before tearing
  it down for the Vulkan area viewer; the last presented frame stays visible while
  the area builds and the window title switches to `Dragon Age: Origins`.
  `--loading <prefix>` overrides the bake prefix, `--loading-shot <bmp>` previews
  the composed screen headlessly, `DAO_LOADING_HINT=0..4` picks a hint, and a dark
  gradient/bitmap-font placeholder is used if the baked files are missing.
- **Verified:** `bake_loading.py` baked 1280×768 with 5 hints; the `--loading-shot`
  preview shows the parchment/blood/emblem plate, the 3-line hint, and `Loading...`;
  a live Wayland run captured mid-load showed the loading screen in the 1280×720
  window before the interactive area took over; `dao-game` still passes dry-run and
  menu-shot checks. `ctest` 39/39, `pytest` 432.

### Completed (phase 41.17 — threaded, animated loading screen)

- **Threading:** `dao::runtime::run_area_view` is now a C++20 coroutine returning
  `AreaViewTask`. Its CPU scene loading runs on a worker thread; at the handoff point
  (after all CPU load, before SDL/Vulkan setup) it suspends and signals
  `LoadingHandoff::scene_ready`. The game shell's main thread keeps pumping SDL
  events and presenting loading frames until the worker reaches that point, joins
  the worker, destroys the loading renderer, and resumes the same coroutine on the
  main thread for Vulkan presentation and the interactive loop. The coroutine frame
  preserves the loaded scene across the thread switch; standalone `dao-area-view`
  resumes the task directly.
- **Animation:** the baked plate is split into `.base` (parchment/blood/hint) and
  `.emblem` (straight-alpha 319×319 knot layer). While loading, the main thread
  redraws at ~60 fps with a slowly rotating, bilinear-sampled emblem (`0.22 rad/s`)
  and a cycling `Loading.`/`Loading..`/`Loading...` ellipsis; the window title is
  `Dragon Age: Origins` and stays responsive (no compositor "Not Responding").
- **Verified:** a live Wayland run logged
  `loading screen animated 370 frame(s) over 7064 ms while the area loaded`, then
  entered `backend vulkan` / `presenting through Vulkan` and the interactive loop
  without a crash; `--software` also ran the threaded handoff; two mid-load
  desktop captures showed the loading screen with the title bar not flagged as
  unresponsive; `--loading-shot` and standalone headless `dao-area-view` still work.
  `ctest` 39/39, `pytest` 432.
- **Known gap — loading screen still needs work:** end-of-load transition/polish is
  not done; observed defect: the spinning circular emblem appears to **expand when
  loading ends**. Also no fade-out/transition into the first world frame yet;
  revisit this pass later.

### Completed (phase 42.21 — area placement and map state fixed)

- **The map state was wrong because of three real bugs, not because positions had
  to be guessed.** All placements are in the data:
  - `.rml` per model: field `4` position, `5` orientation quaternion, `3059`
    scale, `3062`/`3063` mesh file, `3321`/`3322` world bounds centre/radius,
    `3109` flag.
  - `.are` placeables: `X/Y/ZPosition`, `X/Y/Z/WOrientation`, `TemplateResRef`,
    `Tag`, `Active`, `RoomID1`.
  - `model.bounds_center` is already world-space (room+model transform baked in).
- **Fixes in `native/tools/dao-area-view.cpp`:**
  1. `room_model_matrix` now composes `T(room) * R(room) * T(model) * R(model) * S`
     (previously `R(model)` also rotated `T(model)`, displacing every rotated
     wall/pillar/prop/banner/arch around the room origin). Collision already used
     the correct `compose_pose`; renderer and physics now agree.
  2. Blockout (`BLK_Master`/`black`) is dropped **per submesh**, not per model:
     walls, pillars and arches often have a blockout submesh beside visible
     `fca_master` submeshes, and the old whole-model check erased them.
  3. `--room-radius` culling no longer adds `layout.position` to the already
     world-space `bounds_center`.
- **Verified:** at the main hall player `(-34.2, -6.0)`, camera `(-40.4, 2.95, 7.1)`
  the render now shows the enclosed stone hall with green runner, side
  tables/benches, banners, doors, arches, pillars, statues and NPCs, matching the
  original screenshot's composition; castle stats `models 2146 → 2640`,
  `missing 844 → 350`, `unique 260 → 298`. `ctest` 39/39, `pytest` 432.
- **Still open (not guessed, deferred):** `MshFade_*` upper-wall/pillar submeshes
  are drawn opaque (engine likely fades them near camera); `_ll`/`_lc` room
  entries have empty mesh names (non-visual) and are skipped; script/room state
  (`RoomID1`, `Active`, portals) is not applied yet; lighting/textures remain
  placeholder; `stacked_offset`/`--tile-shrink` stay z-fight heuristics.

### Completed (phase 42.22 — wall collision, door interaction and double doors)

- **Wall collision holes:** 268 structural room-model instances in `hrt201d`
  (blockout `blk_*`, `FCA_CorrWall*`, `FCA_ArchFade*`, `FCA_tower*`) ship with no
  usable `.phy` shapes, so the walking capsule passed through them. `build_walk_body`
  now builds a static mesh collider from the model's visible geometry for those
  families when its `.phy` collision is empty; the castle physics world grows from
  ~5,255 to 5,523 bodies and the missing walls block the capsule.
- **Doors are interactable:** `PlaceableTable` now also parses column `10009`
  (`.anb` animation), which identifies every door (`PRB_door*.anb`). Doors are kept
  out of the static scene batch and drawn dynamically so their leaves can swing
  (`4 rad/s` open/close). `E` or left click within 3.5 m toggles the nearest door;
  open doors remove their `.phy` collider bodies (`add_placeable_collision_bodies`)
  so the player can walk through, closed doors put them back. Single and double
  doors are both handled; HUD legend now says `E USE`.
- **Double doors no longer miss a leaf:** the double-door model is centred in its
  file, while door placement in the ARE is at the model's left edge (single-door
  models are authored with min X = 0, hiding the convention). Shifting door geometry
  and collision by `-min_x` (2.008 m for `plc_dbferdrb_01_0`) centres both leaves on
  the wall opening at `(-14.5, -6.0)` instead of burying one behind the wall; both
  leaves are visible closed and swing symmetrically when opened.
- **Collision feel:** the nav grid is now only a fallback for the null physics
  backend; with Jolt the capsule itself decides walkability, so it slides along
  walls/objects instead of stopping at a nav-cell edge. The character keeps facing
  the requested movement direction instead of snapping to the tiny slide vector.
- **Verified:** `DAO_SIM_INPUT` opened `bhn000ip_door_double` at `(-16, -6)` and
  walking through travelled to `x=16.19`; with the door closed the same walk stopped
  at `x=-15.02`; offscreen render shows both closed leaves centred in the arch and
  both leaves swung open after interaction; `DAO_COLLISION_DEBUG=1` reports 268
  fallback wall meshes and `walk: physics jolt bodies 5523`. **ctest 39/39**,
  `pytest` 432.

### Completed (phase 42.23 — exact door clips and complete wall colliders)

- **Wall collision gaps:** some structural models had a `.phy` that only covered
  part of the visible wall (e.g. `FCA_Wall03_0` visible to z 9.44 m but a box
  only to z 4.98 m; `FCA_LrgWall06_0` boxes only on one strip). The walk world now
  also adds visible-mesh static colliders for every `blk_*` and every `fca_*`
  wall/arch/pillar/tower instance, alongside whatever `.phy` shapes exist. In
  `hrt201d` this adds 803 fallback wall meshes; castle physics bodies go from
  5,523 to 6,058.
- **Exact door animation from the game files:** `placeable_types.gda` column
  `10009` gives the door's `.anb` blend tree. `PRB_door.anb` and
  `PRB_door_dbl.anb` are `ANBT V1.0` trees referencing the real clips:
  - single doors: `ip_door.closetoopen.ani` / `ip_door.opentoclose.ani`
    (0.7 s, channel `doorlow_rotation`, ±90°), idle `ip_door.closed.ani` /
    `ip_door.open.ani`;
  - double doors: `ip_dbldoor.closetoopen.ani` / `ip_dbldoor.opentoclose.ani`
    (0.7 s, channels `prp_lrgferdbledr_rotation` and
    `prp_lrgferdbledr04_rotation`, opposite ±90°), idle
    `ip_dbldoor.closed.ani` / `ip_dbldoor.open.ani`.
  `dao-area-view` now loads these clips and samples the real quaternion keys per
  leaf around its hinge, replacing the procedural 4 rad/s swing. Submeshes not
  named by the clips stay rigid. Verified mid-open render: both double leaves
  swing away into the room around the outer jambs with no wall clipping.
- **Verified:** `DAO_AREA_DEBUG=1` reports `open yes close yes len 0.7` for every
  door in the castle; mid-animation and fully-open renders show correct
  hinged leaves; `DAO_COLLISION_DEBUG=1` reports 803 wall fallback meshes and
  `walk: physics jolt bodies 6058`. **ctest 39/39**, `pytest` 432.

### Completed (phase 42.24 — sub-mesh node transforms, door rules and hover glow)

- **Double-door geometry (V shape / missing side):** `.mmh` `mshh` sub-mesh nodes
  carry a bind `trsl`/`rota` transform. `prp_dbferdrb_01` and
  `plc_dbferdrb_01_0` have two leaf sub-meshes; the second (`PRP_LrgFerDbleDr04`)
  is translated `4.00051 m` in X. The viewer ignored this transform, drawing both
  leaves around the wrong origin: the two arched halves formed a V instead of an
  inverse U, and the static courtyard double door (`prp_dbferdrb_01` in
  `hrt201d_74`) was shifted 2 m off its RML bounds centre, leaving only one leaf
  visible in the arch. `ModelSubmesh` now reads `trsl`/`rota`, and
  `apply_submesh_node_transforms` applies them to props and room geometry (and
  wall fallback colliders). Both double doors now render as complete inverse-U
  arched pairs.
- **Which doors are openable/locked/interactive:** from the game files, static
  room-model doors (`prp_dbferdrb_01`, `fca_door*`, `fca_corrdr*`) are
  architecture and have no `.utp`/ARE placeable, so they are non-interactive
  decoration. Placeable `.utp` templates define behaviour:
  - `Useable = 0` -> non-interactive;
  - the ARE `InitialState` decides open/closed/locked per placed door (see
    phase 42.25 below).
  - **Door initial state (phase 42.25):** the ARE instance's `InitialState` is the
  real door state (toolset `StateCnt_Door`: `0` closed+unlocked, `1`
  closed+locked, `2` open, `3` dead, `4` open variant). The UTP `KeyRequired` /
  `PickLock` are defaults for when the door is locked, not a lock flag. Using
  `InitialState` makes `bhn000ip_door_double` (state 0) openable — matching the
  original after the opening dialogue — while the blocking/upstairs/treasury
  doors (state 1) stay locked and some `dr_lg_pt` / `large_reinfor` doors start
  open (state 2). `AreaObject` now reads `InitialState` in both the C++ and
  Python ARE readers (digest updated on both sides).
- **Blue hover glow (original-like, occlusion-aware):** usable placeables (doors
  and non-door items such as chests, sacks, weapon stand, papers) store a world
  AABB and their per-sub-mesh diffuse textures. The renderer projects the AABB,
  refines the hit with a mouse ray against the AABB, and draws the highlighted
  geometry with its own texture and a luminance tint (`{1.35, 1.10, 2.30}`) on
  the opaque path: the result is a bright blue-violet wash that keeps wood grain,
  metal bands, seams and lighting, instead of the previous flat opaque blue fill.
  Locked usable doors still highlight; non-usable/static doors do not.
  `World::raycast` (Jolt narrow-phase; null backend returns no hit) casts from
  the camera through the cursor up to the object's AABB entry; any static body
  hit before that (walls, closed doors, other props) rejects the hover, so items
  in other rooms are no longer highlighted through walls. The walk world is built
  up front on entering the interactive loop so picking uses the same physics
  world as the capsule. `DAO_MOUSE=x,y` overrides the cursor for headless
  verification.
- **Verified:** complete closed double door in the courtyard and inverse-U arch
  in the main hall; hover render with `DAO_MOUSE` shows the textured blue-violet
  glow preserving door hardware and grain; `DAO_SIM_INPUT` door checks:
  `bhn000ip_door_double` (InitialState 0) now prints `opened`, a state-1
  blocking door prints `is locked`; Jolt `raycast` unit tests (hit distance,
  point, miss, max-distance); **ctest 39/39**, `pytest` 432.

### Completed (phase 42.26 — baked room lightmaps and live fire effects)

- **Baked lightmaps from `EnvModelLightmapAtlasList` (`3326`)**: each room entry's
  `MDL` model carries a list of `LMAT` entries `{Suffix, LightmapAtlas, UVTransform}`;
  the labels observed are `3235` (sub-mesh suffix such as `_5e`), `3323`
  (`hrt201d_Room400.dds` and friends) and `3324` (rect `[u0, v0, du, dv]` inside the
  atlas). The mesh vertex declaration has a second `usage 5` texcoord (index 1);
  `RenderVertex` now reads it (`u2`/`v2`) in both the Python oracle and C++, and
  the renderer samples the room atlas at `u0 + u2*du`, `v0 + v2*dv`. The sampled
  RGB is stored as a per-vertex lightmap multiplier (`Vertex::lr/lg/lb`) and
  applied in both the software rasteriser and the Vulkan shader; room batches
  with lightmaps disable the viewer's simple view-normal lamp. This replaces the
  flat/grey room lighting with the original baked warm-fire/cool-ambient
  gradient (fireplace glow, darker corners).
- **Lightmap atlases resolve globally**: all sampled environments (`hrt201d`,
  `lak303d`, `den200d`, `orz100d`, `brc300d`, `lak300d`) have `LMAT` entries for
  most room models and every referenced atlas resolves (0 missing across the
  7,653 sampled models); the `*.gpu.rim` payloads are found through the normal
  resource index. The fix is generic over layouts/rooms, not specific to the
  human-noble map.
- **InitialState generic across all areas**: ARE `InitialState` was read from
  every sampled origin area (`bhm100ar_tower_level_1`, `bdc100ar_commons`,
  `bec100ar_elven_alienage`, `bed100ar_forest_clearing`, `cir100ar_docks`), with
  states 0/1 appearing in all of them; door rules now use the instance state
  everywhere rather than a per-map table.
- **Fire effects (`fxe_fire_*`)**: FX room models used to end up as `room_missing`
  because they have no visible mesh. The viewer now parses the `fxe_fire`
  `.mmh` hierarchy's `nemt` emitters (name/model/material-library/translation, labels
  `6000`/`6001`/`6002`/`6047`), loads the original contact-sheet diffuse textures
  through the effect materials (`fx_fireflamefb03_add` 8x4, `fx_firetorchfb_add`
  8x4, `fx_fireringfb_add` 4x4, `dotblur_add` 1x1), and draws animated crossed
  additive quads at the emitter offsets. `Blend::Additive` was added to both
  backends (Vulkan gets a depth-tested additive pipeline). The castle fireplace
  now has visible animated flames and ember glow, and all `fxe_fire_small_p`
  braziers in the area are drawn from the same effect data.
- **Verified:** software and Vulkan offscreen renders at the castle hearth show
  warm baked lighting, cool periphery and animated flames; `ctest` 39/39;
  `pytest` 432; `compare_model.py` 200 models, 0 failures; sampled area RML
  lightmap coverage above.

### Completed (phase 42.27 — emitter-accurate fire, sky/sunbeams, walk camera collision)

- **Fire effect scale and grounding:** the previous fire drew one bottom-anchored
  crossed billboard per emitter with invented sizes. The `fxe_*` `nemt` data
  actually carries `6011` particle count, `6013` lifetime, `6280`/`6281` base
  width/height, `6286`/`6287` spawn cylinder radius/height, `6180`/`6181`/`6182`
  sheet fps/rows/cols, `6279` colour, and inside the generic `6999` list the
  emitter translation (`6047`), rotation (`6048`) and `amap` scale/colour curves
  (`6040`-`6043`). The viewer now parses all of these, spawns the real particle
  count, samples the contact-sheet frame per particle, applies the curves, and
  uses **centred** camera-facing additive quads (the emitter position is the
  particle centre, not its bottom). `dot_blur.dds` is a white RGB disc with its
  shape in alpha, so it is alpha-premultiplied for additive blending. The
  fireplace now produces a full, tall flame plume seated on the log bed,
  matching `fire_original.jpg`, instead of the small floating patch.
- **Sky and sunbeams:** the internal `fxe_*` path skipped all `fxe_sunbeam_s_p`
  models. The ARL's `EnvAreaSkydomeModel` (`3025`, `sb_day` here) and
  `EnvAreaSunlightDirection`/`Color` (`3150`/`3152`) are now read; the `sb_day`
  `SkyDay` dome is converted to render space and drawn first with depth test off
  using ARL-driven sky/sun vertex colours, so roof openings show bright sky
  instead of black. `fxe_sunbeam_s_p`'s `sun`, `beam`/`beam_15` and `dust`
  emitters are drawn from the same emitter system using `fxe_day_sunshine`,
  `fxe_day_beam`, `fxe_day_dust_shine`; beam cards are emitter-oriented (curve
  `6041` is the 6x height/streak axis and `6042` the 1x width), luminance-tinted
  white and additive. The hall now has bright opening glow and diagonal light
  shafts matching `rays_original.jpg`.
- **Renderer addition:** `DrawItem::depth_test` was honoured only by the CPU
  rasteriser; Vulkan now has a background pipeline (depth test/write off) so the
  skydome is not depth-clipped. `kUniformSlots` was raised 512 -> 8192 with a
  bounds guard after ~1600 effect draws overflowed the per-frame host UBO and
  blanked the Vulkan frame.
- **Walk-mode camera collision:** the walk camera computes the desired orbit eye
  in area space, ray-casts from the player's head through the same Jolt physics
  world the capsule uses, and pulls the eye in to `hit - 0.25 m` before walls,
  doors, floor or roof; a floor-height cap also handles sparse collision.
  `DAO_CAM_DEBUG=1` reports desired/actual distance. Verified at a wall-near
  spot: distances `6 -> 2.02 / 2.18 / 1.13 m` on blocked headings while an open
  heading keeps 6 m; pitch -1.2 clamps the eye above the floor.
- **Effect materials are not all additive:** rendering every `fxe_*` model made
  `fxe_swampcloud_p`'s `fx_smoke_vol_blend` (semantic `VolTexBlend`) draw as
  solid white squares because `fx_smoke_vol.dds` is white RGB with its shape
  only in alpha. Only materials declaring `Addv` or `ContactSheetAddv` are
  accepted as additive sprite effects; `VolTexBlend`/`Particle` emitters are
  skipped until their own blending path exists. Re-rendering the affected
  alcove shows no white quads.
- **Verified:** software and Vulkan renders of the hearth and the upward hall
  view (fire grounded/tall; sky + diagonal beams present); `ctest` 39/39;
  `pytest` 432.

### Completed (phase 42.28 — volumetric fog, idle poses and light anchoring)

- **Effect billboard anchor / UV orientation:** emitter sprite quads are
  bottom-anchored on the emitter position (Y 0 at the emitter, 1 at the top),
  with the lower quad edge sampling the lower image row (the flame base). The
  previous centred quads dropped every hanging-lamp flame below its fixture;
  restoring the bottom anchor puts the `hrt201d_4` `prf_ferlamp` flames back
  into their lamp bodies (verified at eye `-33.8 3.5 0.9`). UVs are not flipped
  (flipping turns flames upside down).
- **Volumetric fog (`VolTexBlend`):** `fxe_swampcloud_p`'s
  `fx_smoke_vol_blend` (`fx_smoke_vol.dds`, one continuous white-RGB cloud whose
  shape is in alpha) now draws as depth-tested, depth-write-off source-over
  cards instead of being skipped or drawn additively. `VolTexBlend` maps the
  whole texture as one soft cloud card (the emitter 6181/6182 grid is volume
  slicing, not a contact sheet). The `NewEmitter_2`/`_3` curves give a 5 m and
  4 m grey-green cloud (alpha 0.34/0.15), which now shows as soft mist in the
  courtyard (verified in software and Vulkan, no white squares).
- **Vulkan alpha blending:** the fragment shader now outputs
  `texel.a * colour.a` (previously hard-coded 1.0), HUD alpha works through the
  same path, and a depth-tested/no-depth-write alpha pipeline (`Blend::Alpha`
  with `depth_test`) serves world transparency while the depth-off alpha
  pipeline remains for HUD overlays. CPU `tint_luminance` was fixed to fall
  through to additive blending instead of writing opaque pixels.
- **NPC idle variation:** `ambient_anim_patterns.gda`/`anim_base.gda` map
  ambient patterns to humanoid animation ids; standing castle NPCs leave
  `AMBIENT_ANIM_PATTERN=0` in their `.utc` VarTable, so the engine chooses a
  standing pattern per actor. The viewer now picks deterministically by tag hash
  among the verified `cs_crowd` families: `idle01` (hands behind back),
  `crbck01` (arms crossed) and `cridl01` (relaxed arms at sides), with a
  per-actor phase. Guards/cook/servants no longer all hold one pose.
- **Verified:** software and Vulkan renders of fog (soft cloud, no card edges)
  and the hanging lamp (flame sits at the fixture); `ctest` 39/39;
  `pytest` 432.

### Completed (phase 42.29 — FX anchor/fog polish and public docs)

- **Bonfire / lamp anchoring:** FX particles are centred on their emitter
  position when the effect authors offsets relative to a root (bonfire, larger
  fires, sun beams), but hanging-lamp flames (`fxe_fire_small_p`) are
  bottom-anchored because their fixture geometry starts at the placement origin.
  The bonfire flame now sits on the `prp_lrglogs` wood pile again while the
  lantern at eye `-33.8 3.5 0.9` stays seated in its fixture.
- **Fog:** `fxe_swampcloud_p` cards now spread across a 5 m low disc with a 0.38
  vertical scale, lower opacity, cooler blue-grey tint and 25+5 particles (the
  old 24 clamp was raised to 64). The courtyard now shows subtle ground-hugging
  layered mist instead of one dense 2-D puff.
- **Always-on showcase / no HUD:** added `--no-hud` (and `DAO_NO_HUD=1`) to hide
  the debug overlay for stills; showcase images are in `docs/images/`.
- **Public repository docs:** README simplified to overview/showcase/quick
  start/contributing; setup moved to `docs/getting-started.md`, tool reference
  to `docs/development.md`. Local machine paths were replaced with
  `<game-install>`, `$DAO_ROOT`, `<dragonagedecomp-checkout>` placeholders, and
  install-dependent Python tests now use `DAO_ROOT` (falling back to a
  git-ignored `game-install/` and skipping cleanly if absent).
- **Verified:** `ctest` 39/39, `DAO_ROOT=... pytest` 432.

### Completed (phase 42.30 — area transitions load the destination)

- **VM stack/self corrections (both VMs, parity preserved):** declared-`void`
  commands no longer push a value (`SetLocalInt/String`, `LogTrace`,
  `SetLoadHint`, `SetPlaceableActionResult`, `SetWorldMapLocationStatus`,
  `SignalEvent`, `SetObjectActive`, `ApplyEffectVisualEffect`, display
  messages, `HandleEvent`); `neg` is unary and pops one cell; `savebp` pushes
  the old BP cell and points BP at it (`restorebp` pops it, `incbp`/`decbp`
  adjust a BP-relative integer); `const object 0` resolves to `OBJECT_SELF`.
  Added the engine calls the real transition scripts need:
  `GetMainControlled` (168), `ToString`/`IntToString`/`FloatToInt`
  (149/50/49), `GetPlaceableAction` (152: returns 15 =
  `PLACEABLE_ACTION_AREA_TRANSITION` when both destination variables are
  meaningful), deterministic `Random` (25) in both VMs, `Event` (106),
  `SetEventString` (120), plus the plot/M2DA queries the scripts call as
  typed no-ops until game state exists. VM parity: 253/253 scripts; `pytest`
  437 checks.
- **Data path:** transitions are on placeable USE, not trigger templates:
  every installed `.are` trigger row has zero destination variables;
  placeables carry `PLC_AT_DEST_AREA_TAG` / `PLC_AT_DEST_TAG` in their `.utp`.
  `den360ar_slaver_compound`'s `den360ip_to_map` resolves to
  `den300ar_elven_alienage` @ `wmw_den_alienage_ne`; VM run reaches `retn` in
  308 instructions. Details and hashes in
  `docs/reverse-engineering/phase-43-area-transitions.md`.
- **Host:** `dao::world::build_object_script_state` joins any placed object to
  its template and `run_placeable_use_script` runs the placeable's
  `EventScript` with `placeable_use` event 14, creator = hero and self = the
  placeable; `run_trigger_event` now sets self/creator the same way. The
  shell runs placeable/door `EventScript`s on `E` and trigger scripts on
  polygon entry, and on a `DoAreaTransition` request reloads the destination.
  `dao-area-view --waypoint <tag>` spawns at that ARE waypoint (position and
  Z-up yaw; missing waypoint exits 1); `--use <tag>` runs one placeable's USE
  script headlessly; the standalone `dao-area-view` main and `dao-game` both
  follow the transition and rebuild the area/loading screen for the
  destination. `dao-area-view --use den360ip_to_map` prints the request,
  loads `den300ar_elven_alienage` at `wmw_den_alienage_ne` (98.314, 117.022,
  0.151617) and renders the destination.
- **Verified:** end-to-end headless transition render
  (`native/build/scratch/transition.bmp`, not committed), waypoint spawn check
  on `den300ar_elven_alienage`, `ctest` 39/39, `pytest` 437, VM parity
  253/253.

### Completed (phase 42.31 — debug-only noclip and waypoint spawn note)

- **Why:** testing the slaver-compound area transition on foot was blocked by
  hostile placed NPCs/colliders in the corridor. Added a debug-only noclip
  mode so the character flies through objects during testing.
- **Gating:** normal play is unchanged. `--debug` unlocks the `N` key;
  `--debug-noclip` starts with noclip active. Without `--debug`, `N` does
  nothing and the HUD/controls are unchanged (release-safe: not exposed in the
  normal control legend).
- **Behavior:** noclip moves the character along the camera look vector
  (W/S, including pitch), strafes (A/D), and climbs/descends (Space/Q),
  ignores Jolt collision/nav and camera collision, still updates the player
  body, nearest-NPC HUD and trigger/use checks (so `E` on transition
  placeables works). `F`/`Tab` returns to fly/walk camera; toggling noclip off
  rebuilds the capsule at the current debug position instead of snapping back.
  HUD prints `MODE NOCLIP`.
- **UX:** interactive without `--player` now prints a note that no player body
  is drawn and the camera starts at the first placed creature (the cause of
  the "slave in a cell" view in `den360ar_slaver_compound`: the first creature
  is `den360cr_father`; use `--player player_placeholder_elf_m --waypoint
  den360wp_player`).
- **Verified:** headless dummy runs: `--debug-noclip` moves in noclip mode
  (`travelled 0.40 m blocked 0`), and `--debug` + simulated `N` toggles
  `debug noclip: on` / `off` and continues walking; `ctest` 39/39.

### Completed (phase 42.32 — standalone Vulkan transition teardown fix)

- **Crash:** in standalone `dao-area-view --present`, a `DoAreaTransition`
  returned from `run_area_view` with `gpu_backend` still owning a Vulkan
  surface/swapchain tied to the SDL window, while cleanup destroyed the SDL
  window and called `SDL_Quit()` first; the backend destructor then touched a
  dead surface (`SIGSEGV — Address boundary error`) right after
  `interactive frames ...` printed. Fixed by resetting `gpu_backend` before
  destroying the SDL window (normal interactive cleanup and the window setup
  failure path).
- **Window semantics:** at this stage standalone `dao-area-view` created a fresh
  SDL/Vulkan window for each destination; `dao-game` already used one shared
  window with the loading screen. Phase 42.34 later made standalone reuse one
  shared window across transitions too. Both call the same
  `dao::runtime::run_area_view` and Vulkan backend, so they share the same
  transition/rendering code.
- **Verified:** real Wayland Vulkan run with `--present`:
  `den360ar_slaver_compound` → `den300ar_elven_alienage` at
  `wmw_den_alienage_ne` completed both areas and exited `0` (no SIGSEGV);
  dummy headless Vulkan/offscreen transition also exits `0`.

### Completed (phase 42.33 — compound door exits at its own waypoint)

- **Cause of the wrong exit:** the real compound exit door is
  `den360ip_to_alienage` (`EventScript = placeable_core`), which previously
  stopped in the VM at unimplemented `GetPartyLeader` (624), then `GetArea`
  (223) and `IsHero` (500), so it never recorded its transition. The only
  working transition was `den360ip_to_map`, the world-map exit whose template
  points at `wmw_den_alienage_ne` (the alienage's world-map gate), which is
  why the character appeared at the gate.
- **Fix:** implemented `GetPartyLeader` (hero in this single-character
  runtime), `GetArea` (area object from the current module tag) and `IsHero`
  (tag comparison) in both C++ and Python VMs. `placeable_core` now reaches
  `retn` in 366 instructions (with the hero present) for `den360ip_to_alienage`
  and requests `den300ar_elven_alienage @ den300wp_from_compound`, the waypoint at the
  compound doorway `(9.717, 71.702)` beside `den300ip_to_compound`.
- **Clarification:** `den360ip_to_map` is the world-map exit
  (`SetLoadHint("world_map")`, `PLC_AT_WORLD_MAP_ACTIVE_1 = wml_den_warehouse`);
  until world-map travel exists the host directly loads its destination
  `den300ar_elven_alienage @ wmw_den_alienage_ne`, so arriving at the gate from
  that one is expected fallback behavior.
- **Verified:** headless `--use den360ip_to_alienage` prints the
  `den300wp_from_compound` transition and spawns there; real Wayland Vulkan
  `--present` with the door and alienage side ping-ponged multiple transitions
  in the same process with no crash; Python regression test for
  `placeable_core` path; `ctest` 39/39, `pytest` 438, VM parity 253/253.

### Completed (phase 42.34 — standalone reuses one window across transitions)

- `dao-area-view` standalone now creates **one SDL window** for the whole
  process (like `dao-game`) and passes it as `shared_window` to every
  `run_area_view`, instead of destroying and recreating a window/Vulkan
  surface on each destination. It only initializes SDL when interactive or
  `--present` is requested; `SDL_QUIT`/window destruction happens once in the
  standalone main.
- Verified: dummy interactive `den360ip_to_map` transition renders both areas
  and exits 0; real Wayland Vulkan `--present` with MangoHud also transitions
  and exits 0 with the destination spawned at `wmw_den_alienage_ne`.
- **Reminder for testing:** `den360ip_to_alienage` (template
  `PLC_AT_DEST_TAG = den300wp_from_compound`) is the compound door and exits at
  `(9.717, 71.702)` beside `den300ip_to_compound`; `den360ip_to_map` is the
  world-map exit and still uses `wmw_den_alienage_ne` `(98.314, 117.022)`.
  Both binaries were rebuilt at the end of this change; a running stale
  process or a pre-rebuild binary will show the old behavior.

### Completed (phase 42.35 — non-transition door crash after noclip toggle)

- **Crash cause:** opening a normal door (e.g. `genip_door_fer_sml` in
  `den360ar_slaver_compound` and `den350ar_slaver_apartments`) called
  `walk_body->world->remove_body(id)` with door collision body ids that came
  from the **old Jolt world**. Toggling debug noclip off (or pressing `F`
  while noclip was on) rebuilt `walk_body` via `ensure_walk_body()` without
  clearing `door.collision_bodies`; the next door open removed stale ids and
  crashed with `SIGSEGV` (address boundary error). Areas/doors tested without
  ever toggling noclip could not reproduce it.
- **Fix:** `ensure_walk_body()` clears all `door.collision_bodies` whenever it
  rebuilds the physics world, then `attach_door_colliders()` re-attaches bodies
  for every closed door in the new world. The reproduced sequence
  (`--debug`, N on, N off, E on `genip_door_fer_sml`) now crashes before the
  fix (exit 139) and exits 0 after it, opening the door normally.
- **Still known:** normal door `EventScript`s (`placeable_core`) stop at
  unimplemented `GetCurrentScriptName` (145); the host prints that error but
  the door opens and no longer crashes.
- **Verified:** crash reproduction before/after with
  `den350ar_slaver_apartments` door at `(16.6, 24.2)` and the
  `den360ar_slaver_compound` door at `(2.5, 12.9)`; `ctest` 39/39.

### Completed (phase 44 — cutscene playback data path)

- **Field names and semantics** (label table facts + observed data): top-level
  `0xbc2` EnvArea (the cut's area), `0x1399` stage resref (`.stg`), `0x1398`
  FPS (was misread as an unknown flag), `0x1389` end script, `0x13ec`
  resources. Actor `0x145e/0x145f` origin and `0x1465/0x1466` final
  position/quaternion, `0x1460` mapping tag, pose fields. Action track
  `0x14b4` is the engine action type (`4` PlayAnimation, `11` MakeActiveCamera,
  `13` CameraFOV, `17` MoveSpline, `18` Rotate, `19` FrameBufferEffect, `20`
  Shake, `23` SpeakLine, `24/25` JumpToCamera/Place, `28` Headtracking, `31`
  Sound, `32` Visibility, `38` SnapToWalkmesh, ...) with `0x14b8` category;
  type-4 tracks carry the `.cub` node name (`0x1518`), speed (`0x151a`),
  start offset (`0x151b`) and a 0..100 weight curve.
- **`CURV` evaluation** (`curve.py`, `curve.cpp`): base value with no keys,
  clamp to first/last key, 1e-4 key epsilon, kind 0 cubic Bezier solved by
  20-step bisection (epsilon 1e-5), kind 1 linear, kind 2 step; float32 math.
- **`.stg` reader** (`stage.py`, `stage.cpp`): `STG V1.0` placements and camera
  rigs; stage world placement comes from the ARE `StageList` object matching the
  `.stg` resref. Evidence: `113900.cut` (`arl150ar_tavern`, `lloyd_tavern.stg`),
  placement `lloyd` maps to `(9.605,-7.156)` next to the area creature
  `arl150cr_lloyd` `(9.859,-7.160)`; Primary Camera world `(10.452,-16.584,0.192)`
  faces Lloyd within ~5° at t=1.
- **Playback sampler** (`cutscene_playback.py`, `cutscene_playback.hpp|cpp`,
  `dao-cutplay`): active camera by last `0x15ea` event, FOV curve, actor world
  transforms (origin + MoveSpline/Rotate, JumpToPlace and JumpToCamera `.stg`
  rig overrides, stage transform), active animation clips (clip name, clip
  time, weight).
- **Cutscene frame render** (`dao-area-view --area <area> --cut <cut>
  --cut-time T --offscreen out.bmp`): uses the sampled camera pose/FOV
  (horizontal FOV converted to vertical), rooms+props default on and HUD off;
  matches cut actors to area creatures by tag (or suffix after `:`) and poses
  them from their active cub clips with per-channel weighted layers. Role
  actors are spawned from templates via `--cut-role <tag|role>=<utc>` (or
  `--player <utc>` as PLAYER shorthand; in cut mode it does not draw the
  walking body). `--cut-frames N --cut-fps F` renders a sequence
  (`t_i = cut_time + i/F`) without rebuilding the scene, re-sampling actors,
  clip layers, camera and writing numbered BMPs next to `--offscreen`
  (`stem_0000.bmp`, ...; 8 frames at 640x360 took 1.7 s; contact sheet
  `native/build/scratch/seq113900_sheet.png`). `da_colorfade` screen fades are
  sampled (`fade_active`, RGBA; Start→End lerped by `clamp(tLocal/TimeToFade)`,
  enabled on the master or active camera actor) and composited over rendered
  frames: `117920_irving_fade_in.cut` t=0 black mean 0 → t=0.75 half 0.054 →
  t=1.5 full 0.107 (`native/build/scratch/fade117920_*.bmp`). Each cut actor's
  `pose_<N>` cub clip is the base layer (`t * pose_speed`, weight 1) under its
  action clips; verified Jowan/Isolde `pose_8`/`pose_0` on `117920_irving_fade_in.cut`
  t=2.5 (`native/build/scratch/pose117920_t25.bmp`). Pose transitions
  (`previous_pose`/`transition_delay` `0x1462` → `transition_<prev>_<cur>` with
  0.5 s cross-fade then pose clip) are applied. Additive `.ani` clips
  (`AnimationIsAdditive` `0xFAB`: `mh.po_l_arm_07`, eyelids/eyejitter) compose
  as `slerp(identity, delta, weight) * q` after non-additive layers; this fixed
  the raised "ballet" arm from treating them as absolute (`fix113900_t02.bmp`,
  `fix113900_t10.bmp`).  `ActionChangeVisibility`
  events are sampled (`visible`, last event at/before `t`) and invisible cut
  actors are skipped by the renderer (`107028_kill_zevran.cut` OWNER logs
  `visible=0` at t=1.0 and `visible=1` at t=7.8). `ActionSpeakLine` (23) is
  sampled (`speak_strref`/`speak_lipsync_set`/`speak_vo_bank`) and frames log
  `cut line <actor> strref=<n> "<talk-table text>"`; `--cut-subtitles` draws a
  bottom panel (`113900.cut` t=1.0 line strref 113900 visible in
  `subs113900_t10.bmp`; in `subseq113900_*.bmp` present through t=3.5 and gone
  at t=4.5). Camera FOV axis confirmed from engine: `GetCameraView` returns
  `viewFov / aspect` as vertical FOV for `PerspectiveFovRH`, so cut FOV values
  are horizontal and renderer now uses `fov/aspect` (113900 t=1 1280x720
  `fov113900_t10.bmp`). Cut-only creatures resolve directly from the cut
  actor's `.template` or `<role>:<utc>`/tag-derived `.utc` (200-cut scan: 253
  real templates, 586 tag→UTC; `100306.cut` auto-spawns its three distinct
  `urn110cr_chantry_guard` instances by occurrence binding, shot in
  `auto100306_t10.bmp`; `100082` logs `cut auto HENCH:gen00fl_dog`). ActionShake
  (20) uses MSVC-rand 100 Hz noise tables scaled by curves (`0x15e0`..`0x15e9`);
  `100082.cut` camera delta `(0.0002162,0.0001442,0.0002883)` at t=1.0.
  compare_cutplay 150 cuts × 5 times and compare_cutscene 120 cuts = 0
  mismatches. GAD root motion (`gad_positions`/`gad_rotations`
  `0x1520`/`0x1521`, category 20, extended final key) moves Lloyd from base
  `(9.605,-7.156)` to `(9.870,-7.381)` at t=2.5 and `(9.871,-9.213)` at t=3.5
  (`gad113900_t2.5.bmp` / `gad113900_t3.5.bmp`). Verified frames in `native/build/scratch/cut_113900_t*.bmp`:
  t=1.0 Lloyd front MCU (`lloyd_pc_mcu`, FOV 28), t=2.5 full-body turn clip
  intact, t=3.1 over-the-shoulder from `cam_pc` (two-shot with
  `PLAYER=player_placeholder_human_m`), t=4.0 wide `cam_flee` shot. DOF/bloom/FX not applied yet; color fade,
  base poses and pose transitions are.
- **Validated:** `compare_cutscene.py` 120 cuts / 0 divergences;
  `compare_cutplay.py` 60 cuts × 5 times + stage digests / 0 divergences;
  `dao-cutplay` on `113900.cut` t=1 equals Python (cut `7dfa5f4c03a18fb3`, sample `518d2c122c8fd156`);
  `ctest` 40/40, `pytest` 439 passed / 17 skipped. Docs:
  `docs/reverse-engineering/phase-44-cutscene-playback.md`,
  `docs/native/phase-44-cutscene-playback.md`.
- **Still open:** `da_dof`/`da_bloom` rendering, VO playback + lip-sync facial
  animation, headtracking, party role templates from origin/roster (role
  placeholders are still passed via `--cut-role`/`--player`), action category
  precedence; camera-rig look-at amendments now applied; `cameraTurnOffset`
  from camera shake.

### Completed (phase 44.1 — JumpToCamera rig selection and JumpToPlace look-at)

- **`InitStageCamera` rig resolution (both Python and C++):** `ActionJumpToCamera`
  name `0x1` is a `CAMR` tag by default; `camera_default` (`0x15c2`) makes it a
  `PLAC` place whose `11004` `default_camera` rig is used; `camera_henchman`
  (`0x15c3`) takes the default camera of the first `JumpToPlace` place of the
  `henchmanTag` (`0x13ba`) actor.  A resolved rig supplies pose/FOV; unresolved
  keeps the engine action defaults (local 0/identity, FOV 60).  1,200-cut scan:
  1,582 `JumpToCamera` tracks, 392 with `camera_default` (98 of 99 in a 300-cut
  sample resolve through the place); no `camera_henchman`/`henchmanTag` use.
- **`JumpToPlace` look-at:** non-empty `0x15cc` replaces the placement orientation
  with the Z-axis yaw `FromAxisAngle((0,0,1), ToAngle(target - place))` using
  `atan2(-dx, dy)` degrees and the engine 0.017453279 rad/deg constant.  Placement
  actions are taken in track order (last active wins); unresolved place/camera
  targets use local 0/identity.  4 of 921 `JumpToPlace` tracks in a 120-cut
  sample carry `look_at`, all resolving; all actor action lists are ordered by
  category.
- **Verified:** digests match Python/native on `100954` t=5
  (`2f327fddb7e133c2`), `115952` t=1 (`18bcfe70b221b897`), `103021` t=1
  (`15dc7c6be13c2340`) and `113410` t=1 (`676cf25e71d98ba7`); rendered
  `113410_hannah_bless.cut` t=1 at 640x360
  (`native/build/scratch/cut113410_t10.bmp`, resolved `cam1_2_2` rig fov 25 —
  its `looking_at_type 2` pitch amendment followed in phase 44.3); `compare_cutplay
  --limit 150` 0 mismatches; `ctest` 40/40, `pytest` 443 passed / 17 skipped.
  Docs: `docs/reverse-engineering/phase-44-cutscene-playback.md`,
  `docs/native/phase-44-cutscene-playback.md`.

### Completed (phase 44.2 — ActionSnapToWalkmesh and JumpToPlace ground snap)

- **Sampler:** `sample_playback` / `sample` take an optional ground trace
  `ground_height(x, y, ceiling)` = highest collision triangle at/below ceiling.
  `JumpToPlace` snaps the world pose at category 10 before GAD; type-38
  `ActionSnapToWalkmesh` snaps the post-GAD world pose at category 30 (the
  engine's `Actor::SnapToWalkmesh`: ceiling `z+2`, retry `z+100000`, miss leaves
  the pose alone); shake moved to world space at category 50 (type-2 deltas
  rotated by the stage orientation).  Empty query/no hit preserves the prior
  sample digests.  New `dao::world::height_below` mirrors Python
  `collision_scene.height_at`.
- **Tools:** `dao-cutplay --ground` loads the cut area's `Layout` environment
  collision; `dao-area-view --cut` re-samples after the collision soup is
  assembled (still and `--cut-frames` sequences), updating live actor worlds and
  camera.  300-cut scan: 1,736 type-38 tracks, 1,727 active `0..1e10`.
- **Verified:** `113900.cut` t=1.5 stays on the tavern floor `0.0460`;
  `115952.cut` t=1 grounds OWNER `3.0436 -> 2.2771` on the 198,071-triangle
  Redcliffe collision; native Python parity 2 cuts × 5 times with `--ground`
  10/10 (`113900` env `lak103d` 12 triangles, `115952` env `lak100d` 198,071);
  `compare_cutplay --limit 30` no-ground 0 mismatches; `ctest` 40/40,
  `pytest` 445 passed / 17 skipped.  Docs updated in both phase-44 files.

### Completed (phase 44.3 — camera-rig look-at amendments)

- **Sampler (Python and C++):** after the stage transform,
  `looking_at_type 2` (`ApplyLookAtPitch`) finds source/target actors via
  `FindActorJumpedToPlaceAt` at the `JumpToCamera` track start, computes the
  ground-delta/height-corrected `dz`, pitches around the world X axis and
  shifts camera z; types `1`/`3` (`ApplyLookAtHeight`) average the primary and
  space-split secondary places' ground deltas (plus `height - 1.75` for type 1)
  and add the average to camera z.  New optional `actor_height` callback
  defaults to the engine fallback 1.75.
- **Data/tools:** `apr_base.gda` reader (both languages) exposes fields
  `10038`/`10039` as male/female appearance heights (inferred from values;
  hash columns `0x0dd1f4c1`/`0x1b23d645`); `dao-area-view --cut` builds a height
  lookup from each cut actor's `.utc` appearance/gender and passes it with the
  collision ground query.  119 resolved camera rigs in a 120-cut sample have
  `looking_at_type` `{0:67, 1:16, 2:15, 3:21}`.
- **Verified:** `115952.cut` t=1 (type 2 `from pc`/`primary teagan`) camera z
  `4.7086 -> 3.9990`, orientation
  `(-0.0110,-0.0053,0.4431,0.8964) -> (-0.0216,-0.0106,0.4430,0.8962)`;
  synthetic Python/C++ tests for type 2 pitch, type 1 averaging with ground +
  heights, and type 3 ground-only; ground parity 2 cuts × 5 times = 10/10
  digests; `compare_cutplay --limit 30` 0 mismatches; `ctest` 40/40,
  `pytest` 448 passed / 17 skipped; `113410_hannah_bless.cut` t=1 rendered
  with role templates (`native/build/scratch/cut113410_t10_after.bmp`) shows
  the coherent grounded over-the-shoulder OWNER/PLAYER two-shot.  Docs updated
  in both phase-44 files.

### Completed (phase 44.4 — FaceFX VO lip-sync and interactive cut playback)

- **FaceFX (`.fxa` / `.fxe`) Python oracle + native mirror:** `facefx.py` and
  `native/include/dao/world/facefx.hpp` + `native/src/world/facefx.cpp` decode
  BIOE 1710 actor blueprints and animation sets, evaluate curves/face graph/
  bone poses in engine axes (z-up cm -> Y-up m, quaternion `(w,x,y,z)` ->
  `(x,z,y,-w)`), and share canonical digests. `dao-facefx` +
  `compare_facefx.py`: 32 `(fxa,fxe)` pairs, **0 mismatches / 0 errors**;
  golden `humanfemale.fxa` digest `d3753feda0a00433`, `113410_m.fxe`
  `3a97c96b50b33c00`, poses t=0.3 `7dc5d47c7ef9967d`, t=1.0
  `bb74610d9e6bb26f`. New tests pin Hermite/linear curves, graph evaluation,
  bone conversion and canonical digests.
- **Data:** `.mmh` field `6248` exposed as `facial_blueprint` in both model
  readers (`hf_uhm_basa_0.mmh` -> `humanfemale.fxa`, `hm_...` ->
  `humanmale.fxa`); cut tracks parse `0x15bc` `fa_head_move` and `0x15bd`
  `no_vo_in_game` (excluded from existing canonical digests). Index facts:
  17 `.fxa`, 59,634 `.fxe`, 2,449 `.fsb`/2,417 `.fev` loose VO banks.
- **Viewer:** binds the blueprint to skeleton nodes from `Neck`/`headBase`/
  `mouthBase` (level 0/1/2; 36 bindings on the 104-node skeleton) and applies
  the latest SpeakLine/AnimateFace pose with play level `fa_head_move`; picks
  `_f` only for a female PLAYER template with a `_f.wav` sample in the loose
  FSB bank, else `_m`; ActionAnimateFace uses `_m` silently and
  `no_vo_in_game` skips both. Interactive `--cut ... --interactive` loops the
  cut with authored camera, samples face/body each frame, triggers the voice
  at `track.start + max(0, -anim.start_time)` (`+0.301667 s` for
  `113410_m`), uses SDL 48 kHz stereo output and FFmpeg libavcodec/swresample
  MP3 decode via `CMAKE` pkg-config; `--cut-subtitles` and Esc work. Measured:
  `arl110cr_hannah/113410_m` = 513,792 stereo frames (10.68 s), peak 16947;
  `113410_hannah_bless.cut` t=1 static render shows the speaker's mouth open
  and a 5-frame strip (t=0..2 s, 0.5 s step) shows a natural closed/open/
  closing cycle with no face deformation.
- **Verified:** `compare_cutplay --limit 30` 0 mismatches (unchanged);
  `ctest` **41/41** (new `facefx` test); `pytest` **451 passed**, 17 skipped.
  Docs: `docs/reverse-engineering/phase-44-cutscene-playback.md` (FaceFX
  section with exe addresses, field names and file sha256) and
  `docs/native/phase-44-cutscene-playback.md` (phase 44.4 notes, validation,
  open).

### Completed (phase 44.5 — cut NPC mapping, software hair tint and Vulkan cut frames)

- **Cut cast:** `HENCH:`/`HENCHMAN` actors are hidden unless a `--cut-role`
  template supplies them (matching `CCParty::activePartyIds` resolution);
  `OWNER` maps to the nearest active area creature within 8 m (in
  `113410_hannah_bless.cut`, `arl110cr_hannah` at 0.276 m, overriding
  `player_placeholder_*` role fallbacks); plain mapping tags alias their area
  creature; the synthetic auto cast is limited to non-party cut-only actors.
  Probe: 50 of 60 sampled cuts bind `OWNER` within 8 m; displaced stages do not
  bind rather than inventing an owner.
- **Hair colour:** software rasteriser's luminance-tint branch was overwritten
  by the ordinary `texel * tint` branch (purple/blue hair, 8,945 purple pixels
  in the cut test frame). Fixed with a final `else` in `render.cpp`; new
  `render_tests` case `test_hair_luminance_tint_not_overwritten`. Software and
  Vulkan now agree on Hannah's grey hair and the player's brown hair; 0
  purple/blue pixels in both.
- **Vulkan cut frames:** cut camera heuristics produced `distance = inf` →
  `near_plane = inf` → NaN z-row in the projection, which clipped all Vulkan
  draws (software ignored z). Cut scenes now skip the actor/room framing
  heuristics and use a finite distance. `--cut ... --backend vulkan --offscreen`,
  `--cut-frames`, and `--backend vulkan --interactive` cut playback all produce
  frames; headless 60-frame interactive run triggered line 113410 and decoded
  voice (513,792 frames, peak 16,947).
- **Reminder (documented in RE/native phase-44 and here):** party selection /
  active-party roster is still future work. `HENCH:<tag>` resolution and
  `HENCHMAN n` slots need the real active party; `OWNER` needs the conversation
  owner id for cuts whose stage is displaced from the area creature. Do not
  treat the nearest-creature fallback as exact production behaviour.
- **Verified:** `ctest` 41/41 (render test expanded), `pytest` 451 passed /
  17 skipped; `compare_cutplay --limit 30` 0 mismatches; `compare_facefx
  --limit 5` 23/23. Docs updated in both phase-44 files and phase-30 hair note.

### Completed (phase 44.6 — cut head tracking sampled and applied)

- **Sampler parity:** `ActorSample.headtrack` (optional target actor id, turn
  speed default 1.0, realign flags) in Python and C++; canonical playback
  digest extended in lockstep. Tests
  `test_headtracking_active_window_and_defaults` /
  `test_headtracking_sample` pin window/flag/defaults; all previous cut
  sampler tests still pass.
- **Engine LookAt in the viewer:** loads `look_at.gda` + `anim_base.gda` and
  the base V2.0 `humanoid_overlay.anb` (its V2.2 addin candidates stay opaque),
  mapping `lookcenter/up/down` to `mh_o.headmid/high/low.ani` (head/neck bones)
  and `lookeyescenter/up/down` to `mh_o.eyemid/high/low.ani` (eye bones). It
  implements `PartLookAtController` smoothing/speed/limits and `LookAt` target
  rotation against the model crust hook eye (hook 5, fallback 6 then 1; parsed
  from `.mmh` field 6235 with its parent skeleton-node transform) and target
  actor eye, and appends the additive layers. The earlier skeleton `eyeLookAt`
  helper (`0.736 m` ahead of the model) reversed the target direction so the
  player looked away from Hannah; fixed. The Body controller has no clips in
  the overlay. Still frames/`--cut-frames` replay from t=0 at cut fps to
  reproduce the smoothing state; interactive shares and resets state on loop.
- **Verified numerically + visually:** `113410_hannah_bless.cut` (PLAYER
  headtracking target OWNER from 0.998 s): at t=2 the player target is 8.56°
  yaw left / 7.2° pitch down, eye `(-10.133,1.118,1.795)` toward Hannah's eye
  `(-11.255,1.503,1.645)`; the posed head forward `(-0.938,0.322,-0.125)`
  matches the target direction. Vulkan t=0 vs t=2 shows head/neck turning
  while the torso/shoulders stay upright, no deformation (the first attempt
  used `humanoid_ranged_overlay.anb`'s torso-bending `mh_c.b_look*` clips and was
  replaced with the correct overlay); `--cut-frames 5 --cut-fps 0.5` wrote
  frames 0/2/4/6/8 normally (2.8 s). 1:1 addresses/algorithms and hashes in
  `docs/reverse-engineering/phase-44-cutscene-playback.md`.
- **Open remainder:** `da_dof`/`da_bloom` (no decompiled renderer implementation
  yet); arbitrary action category precedence remaining (category-50 camera
  turn-offset handoff is sampled since phase 44.11; realignStart/realignCont
  eye-orientation realignment is applied since phase 44.12); real conversation
  runtime feeding/consuming `cameraTurnOffset`; real saved-game party/roster and
  conversation owner auto-feed (`--party`/`--owner` flags implement the exact
  rules since phase 44.10); ambient area creatures are drawn in cut playback (phase
  44.7) and their `AMBIENT_ANIM_PATTERN` poses (praying/sit_on_ground) are
  honoured since phase 44.8 (cut/placeable scripts still not driving them);
  `113410` headtracking targets only OWNER (Hannah), no hidden NPC.
  `ctest` 41/41, `pytest` 453 / 17 skipped, `compare_cutplay --limit 30`
  0 mismatches.

### Completed (phase 44.7 — ambient area creatures in cut playback)

- **Viewer:** cut playback now assembles ambient `.are` creatures that are not
  bound to cut actors (excluding cut-tag/hidden/synthetic role objects) as live
  bodies at their area placements with the deterministic crowd idle pose
  (`idle_for` tag hash -> `cs_crowd.idle01/crbck01/cridl01`, per-tag phase).
  Cut-bound actors (alias mapping, e.g. Hannah -> `OWNER`) still use the cut
  sample/stage placement and cut layers; ambient bodies are skipped by the cut
  layer/LookAt/final refresh loops so their idle palette is not overwritten.
  Both still frames/`--cut-frames` and interactive cut playback share the path;
  interactive advances ambient idle clips with `dt`.
- **Evidence (`arl110ar_chantry`, 17 area creatures):** `113410_hannah_bless.cut`
  maps `arl110cr_hannah` -> `OWNER` (0.276 m) and synthetic PLAYER; the other 16
  area creatures are rendered; at t=2 an additional Chantry woman is visible
  behind Hannah plus a cropped figure at the right edge, with no duplicate
  Hannah/T-pose/missing mesh. `area ... creatures 18, bound 18`, `npc animation
  18 live actor(s)`; `vertices 0/triangles 0` because all are live bodies.
- **Remaining:** ambient crowd animations come from the deterministic idle
  patterns, not from area/cut scripts or placeable state (praying/kneeling
  poses still need the real ambient pattern/script data).
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches (sampler data unchanged); Vulkan
  `--cut-time 2.0` render `native/build/scratch/ambient_t2.bmp` checked.

### Completed (phase 44.8 — ambient animation patterns honoured)

- **Viewer:** reads `AMBIENT_ANIM_PATTERN` from the `.utc` `VarTable` and
  resolves `ambient_anim_patterns.gda` -> `anim_base.gda` anim id -> first
  reachable type-5 loop -> base V2.0 `humanoid.anb` tree name -> animation clip
  (`ambcrpry_loop` -> `mh.am_cr_pry_lp.ani`, `wi_sitground_lp` ->
  `mh.wi_sit_grnd_lp.ani`); V2.2 addin copies stay opaque. Applied to `--idle`
  and cut-playback ambient bodies; pattern 0/unresolved falls back to the
  `cs_crowd` hash.
- **Data / evidence:** `arl110ar_chantry` old_f_2/child_f_2/child_m_2 have
  pattern 32 (`praying` -> 650 enter -> 652 loop, `mh.am_cr_pry_lp.ani`);
  child_f_1/child_m_1 have pattern 23 (`sit_on_ground` -> 921 loop,
  `mh.wi_sit_grnd_lp.ani`); old_f_1 has 62 (`-1.99` fallback). At
  `113410_hannah_bless.cut` t=2 the woman behind Hannah is now crouched in the
  praying loop rather than standing; `native/build/scratch/ambient_pray_t2.bmp`
  checked.
- **Open:** fractional part of the float pattern entries is ignored beyond
  floor() (`.01`, `.03`, `.99`; `-1.99` negative = script/dynamic pattern).
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.9 — ambient NPC loops advance with cut playback)

- **Viewer:** ambient bodies keep `ambient_base_time` (tag-hash phase) and
  `refresh_cut_bodies_final` calls `set_animation_time(ambient_base_time +
  cut_time)` on every cut refresh, so their idle/praying/sitting loops animate
  in stills, `--cut-frames` and interactive cut playback (the interactive cut
  branch skipped the normal `advance_animation(dt)` sweep). Cut loop wrap
  resets `cut_play_time`/ambient phase; non-cut interactive playback still
  advances by `dt`.
- **Verified:** `--cut-frames 3 --cut-fps 1` produced `ambmove_0000..0002.bmp`
  (t=1/2/3) with the kneeling woman and seated NPCs on their ambient loops
  (`native/build/scratch/ambmove_crops.png`); cut sampler data unchanged.
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.10 — caller-supplied active party and conversation owner)

- **Viewer cast context:** added `--party <slot0>,<slot1>,...` (engine
  `activePartyIds` order; slot 0 leader/PLAYER unless `--player` overrides)
  and `--owner <area tag|utc>`. `HENCH:<resname>` scans slots 1.. by `.utc`
  `Tag` (fallback resref) and binds a placed area creature tag or synthetic
  template; `HENCHMAN <n>` uses slot n; unselected companions stay hidden.
  Explicit owner binds matching area creature tag or executable `.utc`; invalid
  explicit owner hides OWNER with an error; nearest-creature <=8 m fallback
  remains for no `--owner`.
- **Verified:** `113410` with `--party
  player_placeholder_human_m,gen00fl_alistair,gen00fl_dog --owner
  arl110cr_hannah` mapped explicit owner at 0.276 m, bound dog+Alistair, hid 8
  unselected companions; `400105.cut` bound `HENCHMAN 1/2/3` via slots 1/2/3.
- **Still open:** automatic game roster/conversation owner feeding (real saved
  game state); flags are the exact runtime context interface.
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.11 — category-50 conversation camera turn offset handoff)

- **Sampler parity:** optional `conversation_turn_offset` input (degrees) and
  `conversation_camera_turn_offset` output added in Python and C++; canonical
  digest encodes the 3 quantized values after `camera_fov`. Active camera actor
  applies `(1 - t/3) * input` to its orientation while `t <= 3.0` at the
  category-50 boundary, then active `ActionShake` type-1 deltas on that actor
  are added to the handoff offset. New tests
  `test_conversation_camera_turn_offset_scales_and_hands_off` and
  `test_conversation_camera_turn_offset_handoff`.
- **Viewer/tools:** `--conversation-turn-offset x,y,z` on `dao-area-view` and
  `dao-cutplay`; `dao-cutplay --verbose` prints `turnOffset`. Defaults zero
  leave existing renders unchanged; a real conversation runtime to feed/consume
  the value does not exist yet.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; frame
  `native/build/scratch/turn_test.bmp` rendered.
- **Remaining cutscene work:** `da_dof`/`da_bloom` (no decompiled renderer
  implementation; only `.ffx.xml`/`.fxo` assets), `realignStart`/
  `realignCont` eye-orientation realignment, arbitrary action category
  precedence beyond sampled categories, real saved-game party/owner auto-feed,
  and cut/placeable scripts driving ambient NPCs beyond ambient patterns.

### Completed (phase 44.12 — realignStart/realignCont eye-orientation realignment)

- **Viewer LookAt:** parse `.mmh` hook rotation (6048), compute posed
  `eye_hook_model_rotation`, store `eye_offset_rotation` and realign flags per
  LookAt, run the category-20 realign boundary (initial t=0, active
  `realignCont`, 10° tolerance, sticky forced) and `realignStart` at action
  start; eye orientation is `actorOrientation * eyeOffsetRotation`.
  `DAO_LOOKAT_DEBUG` prints realign state/offset.
- **Verified:** `113410_hannah_bless.cut` PLAYER t=2 offset
  `(-0.0095,0.0179,0.0107,0.9997)` (~1.1°); `400668_friend_leaves.cut`
  realignStart+realignCont actors update offsets each frame; software and
  Vulkan frames normal (`native/build/scratch/realign400668.bmp`,
  `realign_vk.bmp`). `--party` missing value now prints the expected
  comma-separated active-party syntax.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.
- **Remaining cutscene work:** `da_dof`/`da_bloom` (no decompiled renderer
  implementation; only `.ffx.xml`/`.fxo` assets), arbitrary action category
  precedence beyond sampled categories, real saved-game party/owner auto-feed,
  and cut/placeable scripts driving ambient NPCs beyond ambient patterns.

### Completed (phase 44.13 — realign flag lifetime and walkmesh trace mask)

- **Corrected realign state lifetime:** reset `realignWanted`,
  `realignSkipsToleranceTest`, `realignForced` each simulated frame per
  `Actor::Advance`; only t=0, `realignStart` first frame, and active
  `realignCont` windows arm them. Verified 113410 offset stays fixed after its
  t=0 update and 400668 active realignStart+realignCont updates every frame.
- **Walkmesh trace filter:** viewer `append_phy_soup` uses engine query mask
  `0x24` and skips collision-mask bit `0x01000000`, excluding the 168
  `0x80010000` shapes that were wrongly included; measured over 504 shapes in
  400 `.phy` files. `.opf` static scene stays unfiltered (remaining gap).
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.32 — conversation camera/state machine until dialogue ends)

- `DialogSession::choose` follows `Conversation::Advance(reply)`: the chosen
  reply goes directly to its child NPC line (its cut starts immediately); reply
  nodes are not shown as lines; replies with no children / silent terminal
  lines end the conversation; silent nodes with cuts are kept.
- Conversation input locks walk/mouse/gait/fly until the conversation ends;
  finished line cuts hold their last frame/camera (`holdAtEnd=true`) while
  replies are offered; choices/digits are gated on cut end (Space/T skips the
  cut to its held end without walking); Space/T with multiple replies never
  leaves the dialogue camera. Esc / exit reply / terminal node close the
  dialogue and restore walk.
- No-cut lines use the decomp `PlaceDialogueCamera` formula (speaker position
  + facing, skeleton eye/head node or 1.75 fallback, player partner, 0.9 m
  offset rotated 15°, eye target + nudge, FOV 40/aspect, snap).
- **Verified:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_dialog --limit 200` 0 mismatches, `compare_cutplay --limit 30`
  0 mismatches; headless Arl Howe held-cut/flow/exit probes
  (`howe_held.bmp`, `howe_flow.bmp`, `howe_exit_walk.bmp`), walk resume after
  exit (`travelled 0.22 m`), zero movement during cut.
- **Next conversation fidelity:** condition and plot-aware dialogue roots
  (Castle Cousland father root 0 resolves to the remote mother); module
  talk-table string layering (guard strref 152185 is missing from the
  197911-string set).

### Completed (phase 44.33 — speaker display names from template LocName)

- CCObject-equivalent speaker names: `LocName` `CExoLocString` from creature
  `.utc` templates resolved through the core-first/module-second talk table
  (inline language fallback; NUL/whitespace cleaned), cached per template.
- `Dialogue` maps owner, `--player`, and explicit line speaker tags to display
  names (area creature `TemplateResRef` else direct template; missing speaker
  → `Missing - <tag>` per ShowLine). `report_line` and overlay header both
  show the display name; header no longer prints conversation resref/raw tag.
- **Verified:** `howe_names.bmp` header `Arl Howe`; stdout
  `dao: Arl Howe: Yes?` and `dao: Teyrna Eleanor: Maker's blood, what's
  happening? You're bleeding!` for explicit tag in father dialogue; `ctest`
  41/41; `pytest` 457 passed / 17 skipped.
- **Next:** hero display name from character creation/save (placeholder
  template currently resolves `Cutscene Player Placeholder`); condition roots
  and guard strref 152185 remain open.

### Completed (phase 44.34 — walk hover name, RMB talk, original dialogue UI)

- Walk-mode hover now shows the creature's display name from the Floaty
  `FloatyStats` symbol (not a dialogue header): screen ray/AABB pick, template
  `LocName` fallback tag, `nogard_text.ttf` body face at 14 × height/768,
  dragon-rank colour from `creatureranks.gda` (`AreaTemplate.rank` added in
  native and Python readers), black shadow, positioned over the head; disabled
  in dialogue/cut/mouse-look/noclip/`--no-hud`.
- Right mouse button on the hovered creature starts that exact creature's
  conversation (`start_talk_with` → `begin_dialogue`); `DAO_SIM_INPUT` supports
  `rmb`/`lmb`/`mmb`; HUD hint reads `RMB TALK`; `T` retained as debug.
- Conversation overlay rebuilt from `conversation.gfx`/`Conversation.as`:
  - no speaker header anywhere in the movie; top current line over a full-width
    black 50 % strip with 8-direction outline, `#ceb874`, Dragon Text 16
    authored (`height/768` scale), backing height text+50;
  - bottom-left up to 6 responses at x = width·73/1024, 21-authored pitch,
    14-authored bottom margin, over the 50 % black `ResponseBackground` band
    175-authored high; `#ceb874`, `<n>. <text>`, outline;
  - `--subtitles 0|1|2` = none / conversations / conversations+ambient; voiced
    line (`ActionSpeakLine` with `no_vo_in_game == 0`) hides at level 0 and
    returns after `dialogue_reveal_at` = cut end + 5 s when replies are pending
    (`OnNPCLineFinished` 5000 ms); line strip hides/shows with text.
- `FontFace::load_bytes` uses `FT_New_Memory_Face` on the install's
  `gui.erf` `nogard.ttf` / `nogard_text.ttf`; bitmap HUD fallback retained.
- **Verified:** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Headless probes: `hover: bhn100cr_arl_howe` and
  `native/build/scratch/hover_name.bmp` (orange `Arl Howe`); RMB frame 100
  `hover_talk.bmp` (`Yes?` top, six replies bottom, no header);
  `--subtitles 0` frame 110 hidden / frame 410 revealed
  (`sub0_hidden.bmp`, `sub0_revealed.bmp`).
- **Open:** non-cut `HasVO` from the VO bank sample is not yet read; hover pick
  is an AABB ray rather than engine cursor/physics pick; fixed 1.85 m name
  height; digit-only reply selection; floaty health bar/flags and ambient
  playback not drawn/played.

### Completed (phase 44.35 — plot conditions, auto-continue, held idle clock)

- `.dlg` readers (Python + both C++ copies) expose line condition fields
  (12208: plot GUID/flag/test/condition script), `no_vo_in_game` (12216) and
  `skip` (12214); canonical token appends them. `DialogSession` filters roots,
  replies and reply children by plot condition/script (`zz_return_false`).
- Viewer derives `gen00pt_class_race_gend` flags from `--player` and
  `--hero-gender|race|class` (`GEN_GENDER_FEMALE 259`, `MALE 260`, races
  261–263, classes 256–258); other plot GUIDs unset. Arl Howe line 0 now offers
  only daughter (male) or son (female); line 11 offers only Delilah (male) or
  Thomas (female).
- Auto-continuation matches `GameModeDialog::Update`: one empty reply or a
  terminal line advances after the cut ends / immediately for no-cut lines;
  `no_vo_in_game` still waits. Held line cuts continue `cut_play_time` past
  `CutsceneRunTime` instead of freezing, so `.dlb` looping poses and ambient
  NPCs animate while choices are offered.
- **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Male/female line-0/line-11 choice filters; continuation 11→12→16→17
  from simulated RMB + two digit presses only; held frames
  `hold_a.bmp` / `hold_b.bmp` differ in the scene with identical camera/UI.
- **Open:** only the chargen plot GUID is set (no VM plot manager yet); only
  `zz_return_false` condition script; seen/used lines, fast-path reply reorder,
  SkipLine wait; non-cut HasVO sample lookup.

### Completed (phase 44.36 — NTRY/RPLY graph roles and pose continuity)

- Node templates `NTRY`/`RPLY` parsed as `DialogLine.kind` in Python and both
  C++ readers (canonical token appends `|kind`). `DialogSession::settle` never
  displays a `RPLY`: it follows the first available non-`RPLY` child;
  `OfferReplies`-style filtering offers non-empty `RPLY` replies, falling back
  to the first empty reply; `advance`/`choose` follow `Advance` semantics.
  Duncan/father lines 90→223→91/93→224/225→92/94 now play as Duncan/father
  spoken lines selected by hero gender, with no son/daughter choice list.
- Conversation pose continuity: per-body participant `poseId`/`poseTime` and
  per-line `previousPose`/`poseTimeIn`/transition state in `dao-area-view`;
  same pose continues looping from the carried clock, pose changes blend
  `pose_<prev>` at `time + poseTimeIn` through `transition_<prev>_<cur>`.
  State clears on conversation start/close; `DAO_POSE_DEBUG=1` logs init
  values (Arl Howe line 0→11 carries 2.1/3.7/4.1 s pose clocks).
- **Verified:** `ctest` 41/41 (new reply-node routing test); `pytest` 458
  passed / 17 skipped; `compare_dialog --limit 200` 0 mismatches;
  `compare_cutplay --limit 30` 0 mismatches. Static Duncan run at
  `--at -18.13 -2.98 0.38` prints male son/sons and female daughter/daughter
  spoken lines.
- **Open:** participant ambient pattern restore after conversation;
  facial/lipsync participant state; action-clip continuity across lines;
  plot progress beyond chargen.

### Completed (phase 44.37 — NPC hover glow, talk range, persistent LookAt)

- Hover glow: `DrawItem.glow[4]` + software/Vulkan formula
  `(1-tint.a)*saturate(colour/(1-tint.rgb))`; `ActorBody::draw` applies the
  friendly `{120,100,50}/255` colour to the hovered walk NPC (off during
  dialogue); hostile `{130,40,40}/255` documented/available in tests.
  Verified 4,300-pixel warm boost in `glow_hover.bmp` vs `glow_nohover.bmp`.
- Talk range: interactive RMB starts the conversation only if horizontal
  distance to the hovered NPC is ≤ 3.0 m (`StartConversationStart`
  `max(3.0, appearance radius 0.6 + kCreatureReachDistance 1.0)`); otherwise
  logs too-far. Verified 4.77 m rejects, 1.85 m opens Arl Howe line 0.
- Head continuity: `LookAtState` persists across dialogue line cuts; only the
  per-line action clock/track index resets (`continue_cut_lookat_to_next_line`);
  full reset only at conversation start/end/static replay. Verified
  `lookat new action OWNER track=7 state=1` at line 11 (was reset to 0).
- **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches.
- **Open:** no hostility selection for glow (always friendly), no auto-walk to
  distant talk targets, placeable blue highlight still approximate, hover name
  still 20 m cutoff.

### Completed (phase 44.38 — pose -1 ambient idle fallback)

- Diagnosed Duncan dialogue line 78 (`25781_m.cut`): `OWNER` and
  `bhn100cr_father` have cut pose `-1` (`usesPose=false`); engine's
  `Actor::UpdatePose` returns early and leaves the creature's ambient
  blendtree, while our layer mixer had no base layer and showed skeleton
  bind pose (arms-out A/T-pose).
- Added shared ambient base layer for `pose == -1` and missing `pose_<N>`
  nodes in `apply_cut_body_layers`; valid pose transitions unchanged.
- QA hooks: `--talk-node N` / `DAO_TALK_NODE=N` starts at a line node;
  `DAO_LAYER_DEBUG=<tag>` logs cut layers. Verified line 78 frame and
  `DAO_POSE_DEBUG` (`usesPose=0 ambient=...`).
- **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches.
- **Open:** all-cuts data audit for pose -1/missing cub nodes not yet
  automated; ambient clip choice approximates engine per-creature pattern.

### Completed (phase 44.39 — all-dialogue/all-cut pose audit)

- Added `src/dao_port/cut_audit.py` (`audit_scene` pure + parallel
  `audit_installation`) and `native/tools/audit_cuts.py` CLI with JSON/TSV
  output; `cutscene.read_cut_structure` and `DialogLine.cut_struct` let
  embedded `.dlg` cuts parse from one GFF4 read; unit tests in
  `tests/test_cut_audit.py`.
- Full sweep: 3,156 `.cut`/1,754 `.dlg` assets (V2.2 skipped), 32,534
  embedded + 2,719 CUTR cuts, 288,431 actor slots, 35,306 cubs; 107,403
  findings: `pose_minus_one` 92,216, `empty_cub` 384, `missing_pose` 4,
  `missing_transition` 382, `unbound_actor` 14,417 (9,808 `.utc` template,
  3,891 helper, 167 non-creature placeable, 551 genuinely unmatched).
  Findings/references written to `native/build/scratch/cut_audit.{json,tsv}`.
- **Verified:** `pytest` 465 passed / 17 skipped; `ctest` 41/41;
  `compare_dialog --limit 200` 0; `compare_cutplay --limit 30` 0.
- **Open:** triage 551 genuinely unmatched area actors and 4 missing pose
  ids; consider viewer `.utc` template/party spawning and cut placeable
  handling; empty-cub embedded cuts skip node checks by design.

### Completed (phase 46 — in-game pause / save / load / exit menu)

- `GameMenuState` / `GameMenuRenderer` (`dao/ui/game_menu.{hpp,cpp}`) render the
  `mainmenu.gfx` pause chrome, localized six-entry menu, focus plaque, login
  prompt, save-name modal, saving banner and exit confirmation as a
  straight-alpha overlay; `bake_pause_menu.py` (also called by
  `bake_menu.py --mode start`) bakes `pause_chrome` and `pause_button_focus`.
- `SaveMenuRenderer` gained `SaveMenuMode::Save`, `populate_for_save`,
  overlay compositing and Save-mode rules (New Save row, existing saves,
  dimmed Delete Save, no Switch Character/Last played/story).
- `dao-area-view`: Esc opens pause (simulation frozen while any menu screen or
  Saving banner is active); keyboard/mouse driving of pause, Save/Load lists,
  save-name text input, saving and exit confirmation; overlay drawn through
  backend for software and Vulkan; Save writes to portable `Slot_N` from the
  loaded base save + character XML; Load emits `load_save`; Exit emits
  `return_to_menu`; `DAO_SIM_INPUT` named keys.
- `dao-game`: loop handles `load_save` relaunch and `return_to_menu` main-menu
  restoration with renderer/texture recreation in the same window.
- **Verified:** ctest 44/44, pytest 477/17; headless pause screen, Save screen,
  name prompt, saving banner + Slot_2 output (compare_savegame 1129 lines, 0
  mismatches), exit confirm, and full `dao-game` Exit Game → main menu flow.
- **Open:** persist typed save names into `.met`; saving without a base save;
  Delete Save/Options/Profile/character-select; pause during cutscenes.

### Completed (phase 45.6 — save-select menu layout)

- `saveload.gfx` Load layout extracted (1024x768 clips, positions, 14/18/24 px
  text fields, button shapes/art IDs, talk-table labels); `SaveMenuState` /
  `SaveMenuRenderer` added in `dao/ui/save_menu.{hpp,cpp}` and
  `bake_save_menu.py` bakes the 1920x1080 title backdrop/buttons/highlight/
  icon/default thumbnail (auto-run by `bake_menu --mode start`).
- `dao-game` Load Game opens the screen instead of launching directly;
  newest-first slots, character cycling, Enter loads `--load-save` into the
  viewer, Esc back; Delete unwired.  `--load-menu`, `--focus <clip>` for
  headless verification; `native/tests/save_menu_tests.cpp` ctest.
- **Verified:** ctest 44/44; pytest 477 passed / 17 skipped;
  compare_saves_discovery 0 mismatches; headless screenshot from the main-menu
  Load Game flow and `--load-menu --activate --dry-run` loading Aedan
  QuickSave_1 (`bhn100ar_castle_cousland`); portable-save test listing 2 slots;
  visual layout compared to supplied main-menu/ingame screenshots.
- **Open:** in-game viewer pause menu + backdrop, Delete Save confirmation,
  character-select scene, save creation menu.

### Completed (phase 45.5 — portable saves)

- `portable_documents_root` / `portable_save_path` / `copy_character_xml_for`
  in Python and C++: default `<repo>/saves` (walk to `PROJECT_STATE.md`;
  exe-dir fallback), `DAO_SAVES` root override, `DAO_DOCUMENTS`/`--documents`
  for `dao-game`; `.gitignore` excludes `saves/`, `*.das`, `*.das.met`.
- `dao-saves` default portable + `--print-root`/`--portable`;
  `dao-save --portable-slot <character>/<slot>`; viewer `--save-slot
  <character>/<slot>` writes portable save and copies `.met`/character XML;
  `dao-game` defaults to portable discovery.
- Verified with `DAO_SAVES=scratch`: Aedan AutoSave identity import (359,404
  bytes, XML copied), 2 slots listed, viewer `Manual_1` saved at
  (-30,5,0.00912002), game discovered 2 saves.  Existing Proton saves untouched.
- **Verified:** ctest 43/43; pytest 477 passed / 17 skipped;
  compare_saves_discovery 25/0; compare_savegame 1,129 lines + byte-identical.
- **Open:** launcher save-path selection, multi-slot load UI, from-scratch
  save generation, import existing saves on demand.

### Completed (phase 45.4 — character XML and save-slot discovery/menu load)

- `CharacterXml`/`SaveSlotInfo` + `discover_save_slots`/`discovery_canonical_lines`
  in Python and C++; parses Aedan XML attributes, handles missing Hero XML via
  `.met` fallback name; 23 slots / 25 lines match `compare_saves_discovery.py`.
- `native/tools/dao-saves.cpp`, `compare_saves_discovery.py`, tests in
  `tests/test_savegame.py`.
- `dao-game --load-save` launches viewer with save; `--documents` /
  `DAO_DOCUMENTS` finds saves and Load Game launches newest `.das` by mtime,
  logging `Load Game: Character/Slot`; dry-run verified Aedan AutoSave command.
- **Verified:** ctest 43/43; pytest 475 passed / 17 skipped;
  compare_saves_discovery 25/0; compare_savegame 4/4 byte-identical.
- **Open:** multi-slot load UI/selection, from-scratch save generation,
  string edits/new plot entries, plot scripts >127.

### Completed (phase 45.3 — saved creatures and patch save writer)

- `dao-area-view --load-save` applies saved creatures (tag, exact template+
  position, nearest same template; Aedan 57/57).
- `patch_save_bytes`/`write_save` in Python and C++: patches player pose/
  active/appearance, party leader/selected/money, plot words, placeable
  state/usable/active/plot, creature pose/active/plot/rank/group/team into the
  base GFF4 save; preserves templates/strings/layout; byte-identical identity
  on 4 real saves in both languages; `.met` copied.
- `dao-save --patch-out <out>` and viewer `--save-out <out>`; verified Aedan
  AutoSave moved via `--at -30 5 0` writes 359,404-byte save that parses with
  pos (-30,5,0.00912002), 972 plots, 56 placeables, 57 creatures + `.met`.
- Corrected creature health claim: CRP1 template 33 has no 16251/16252
  health fields (16209 stat pointer null for most ambient creatures); health
  not persisted there.
- **Verified:** ctest 43/43; pytest 473 passed / 17 skipped; compare_savegame
  4/4 with byte-identical patch; compare_plot_table 1193/0; compare_dialog
  limit 50 0; compare_cutplay limit 10 0.
- **Open:** from-scratch save writer (base-save patching only now), string
  edits/new entries, menu save-slot listing/XML discovery, plot scripts >127.

### Completed (phase 45.2 — real save-game reader, real saves loaded)

- Real saves mounted at the user's Proton Documents path (read-only):
  2 Aedan + 21 Hero saves, all parse; generated no repo fixtures.
- Fixed GFF4 `tlkstring` field decoding in Python and C++ (8-byte strref +
  data-relative UTF-16 pointer, 0/0xFFFFFFFF = empty); updated
  `gff4_values_tests.cpp`.
- Added `savegame.py` / `savegame.{hpp,cpp}`, `dao-save`,
  `compare_savegame.py`, `tests/test_savegame.py`, `savegame_tests.cpp`.
- Four sampled saves compare identically: 1,129/1,131/11,011/12,810 lines,
  0 mismatches. Aedan AutoSave: build 13263, area bhn100ar_castle_cousland,
  player Aedan at (-37.8555,-10.0017,0.0228), 972 plot entries/50 nonzero,
  56 placeables, 57 creatures, 33 waypoints; `.met` Castle Cousland level1
  race3 class1 gender1. All 23 saves parse.
- `dao-area-view --load-save` loads area, player pose/template, saved plot
  words, door open/locked/useable state; rendered Aedan room successfully.
- `Profile.dap` decoded (build13263, 1 profile, 19 addins, 9 offers; no save
  references; settings untouched). Hero lacks character XML; Aedan XML matches
  save attributes.
- **Verified:** ctest 43/43; pytest 472 passed / 17 skipped; compare_savegame
  4/4 0; compare_plot_table 1193/0; compare_dialog limit 50 0; compare_cutplay
  limit 10 0.
- **Next/open:** GFF4 save writer/serializer; apply saved creature state
  (positions/active/health) in viewer instead of ARE spawns; save slot/menu
  UI and XML/`.met` discovery; plot scripts >127.

### Completed (phase 45.1 — real plot tables and VM plot flags)

- `src/dao_port/plot_table.py`, `native/include/dao/content/plot_table.hpp`,
  `native/src/content/plot_table.cpp`, `native/tools/dao-plot-table.cpp`,
  `native/tools/compare_plot_table.py`, `native/tests/plot_table_tests.cpp`,
  `tests/test_plot_table.py`.
- Real install corpus: 1,193 `.plo` resources parsed, 1,193 plots, 186
  protected V2.2 skipped, 0 failed; Python/native canonical lines identical.
- `GameState.plots` + VM routines 660/661/665/742/743/181/853 implemented in
  both languages; viewer uses real plot state for dialogue and scripts.
- **Correction recorded:** DAO1 saves are raw GFF V4 `.das` files (`SAVE V1.1`,
  `PC  `), not ERF containers; metadata is a separate `.met` GFF4 (`SVMT
  V1.1`) per `SaveGame.cpp`. Plot state save shape is root 16003 →
  `SavegamePlotManager` 16400 → `PLEN` list 16401 (GUID 16402, words
  16403..16406). No retail `.das` exists locally; GFF4 save writer/reader and
  runtime save/load are the next milestone.
- **Verified:** ctest 42/42; pytest 469 passed / 17 skipped;
  compare_plot_table 1193 matches, 0 only/either; compare_dialog limit 200 0;
  compare_cutplay limit 30 0; `dao-plot-table` 0.85 s.
- **Open:** plot scripts for flags >127; journal/codex side effects; save/load
  serializer; runtime save/load of player/doors/creatures.

### Completed (phase 44.40 — dog cut stage placement gating)

- Root cause: `dog00cr_main.dlg` line 200 cut `25693_m.cut` has empty cut
  StageResRef while line stage tag is `zz2p_100_dog`; engine
  `CutscenePlayer::SetStageByTag` returns early when cut stage resref is
  empty (identity placement, no stage template), but viewer applied the area
  stage placement to world-space coordinates, moving camera/actors off-map.
- Fix: stage lookup/placement/load only when cut stage and line stage tag are
  both non-empty; identity placement otherwise. Verified `DAO_TALK_NODE=200`
  debug placement identity, camera (-64.95,41.44,4.36) and rendered kitchen
  frames with dog; line 201 (`dog_intro.stg`) unchanged.
- **Verified:** `ctest` 41/41; `pytest` 465 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches.
- **Open:** raw `<desc>`/`<DogName/?>`/`<act>` markup in subtitles/choices;
  stage-less dialogue cuts still skip cut helper actors (dog sniffs/effects);
  multi-entry same-tag stage placement ordering approximate.

### Completed (phase 44.31 — walk dialogue plays the line's cut scene)

- Walk-mode `T` conversations now play each line's attached cut scene with the
  authored stage camera, `.dlb`/`.cub` poses, FaceFX, lookat and voice; auto-end
  at `CutsceneRunTime`, Space/T skip + advance, digits reply; hidden synthetic
  `PLAYER` cut actor; line stage placement uses ARE `StageList` tag (12100) and
  `SetStageAtCurrentLocation` (12104); unplaced cross-area line cuts are
  skipped.
- Dialog parser (Python + both native copies) exposes line cut / stage fields;
  canonical tokens extended; `parse_cut_structure` decodes embedded `CUT `
  structs. `.dlb` blend trees and CutsceneRunTime duration handled.
- Cut actors fall back to room `_ll` levelStatic lights + `_ll` `nalt` ambient
  when no `_lc` figure lights exist (bhn200 `hrt201n_12709`).
- **Verified:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_dialog --limit 200` 0 mismatches, `compare_cutplay --limit 30`
  0 mismatches; headless walk runs for Castle Cousland Arl Howe
  (`howe_cut2.bmp`) and Castle After Siege father/mother lines
  (`dialogue_cut_pose.bmp`, `dialogue_advance.bmp`).

### Completed (phase 44.30 — exact room membership and light falloff from decomp/shaders)

- Room membership now mirrors `CCObject::UpdateRoom` -> `IAreaLayout::RoomAt`:
  collision soup triangles tagged with ARL `EnvRoomID`, `.phy` box shapes
  tessellated, downward `z+2` raycast with mask 0x20; Castle Cousland walk
  player resolves to room 4 (`hrt201d_4.rml`).
- Replaced linear light falloff with the disassembled `ch1.psh`/`face0.psh`
  formula `cos²(pi/2 * saturate(d/reach))` in both renderers; removed `_ll`
  `nalt` ambient from moving actors (`ChooseForMoving(..., chooseAmbient=false)`,
  global ambient 0). `face.mat.xml` / `character.mat.xml` skin/falloff
  parameters recorded in docs/reverse-engineering.
- **Verified:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; `DAO_LIGHT_DEBUG` shows room 4 and
  ambient 0. Specular skin term and `levelStatic` prop lighting pending.

### Completed (phase 44.29 — room character lights for actors)

- Parsed per-room environment `_lc.mmh` `nplt` domain-1 static lights
  (`Char_ambient1`/`Char_bounce1`/`Char_sun1`, reach 600) and `_ll.mmh` `nalt`
  ambient; applied nearest room set to walk `PlayerBody` and cut/ambient
  `ActorBody` via `DrawItem.world/world_lit/WorldLighting`. Software per-vertex
  and Vulkan vertex-shader world lighting (RGB `out_light`, 512-byte uniform
  slots).
- **Verified:** `DAO_LIGHT_DEBUG` picks `hrt201d_8` for Castle Cousland player;
  `hannah_lit2.bmp` shows warm/cool directional shading on faces/clothing;
  Vulkan frame `vk_lights.bmp` renders clean; `ctest` 41/41, `pytest` 457
  passed / 17 skipped, `compare_cutplay --limit 30` 0 mismatches. Exact shader
  falloff/room-grid membership remain calibration items.

### Completed (phase 44.28 — `.mop` presets and default origin player)

- Parsed chargen `.mop` morphs in `read_head_morph` (scalar/vec4/texture
  override lists with `face.mat.xml` defaults) and added `--player-morph`;
  `dao-game` passes `HM_CPS_P01.mop`/`EM_CPS_P01.mop`/`DM_CPS_P01.mop` for
  the six origins. Verified P01 matches the original Human Noble default
  (dark auburn swept hair, fair skin, dark brows, no moustache, chin patch,
  cheek/jaw stubble; debug weights `brow=(0,0,1,0) beard=(0,0.72,0,0.57)`).
  `ctest` 41/41, `pytest` 457 passed / 17 skipped, `compare_cutplay --limit
  30` 0 mismatches.

### Completed (phase 44.27 — walk-mode player face pipeline)

- Shared `.mor` face helpers (`FaceShadeInputs`, `bake_morph_face_texture`,
  `apply_morph_face_normal_map`) wired into `build_player_body` (the
  `dao-game --player --interactive` walk player): age diffuse, tint-mask
  palette, brow/beard mask (row-120 split), and DXT5nm normal-map vertex
  shading now match cut/ambient actors. `PlayerBody::morph_textures` owns
  baked face textures; palette-baked faces skip the clothing alpha tint mask.
- **Verified:** `bhn100ar_castle_cousland --player
  player_placeholder_human_m`: debug `player face uh_hed_masa palette=1
  hair=1`, eyebrows visible in `native/build/scratch/walk_player_brows2.bmp`;
  `ctest` 41/41, `pytest` 457 passed / 17 skipped, `compare_cutplay --limit
  30` 0 mismatches.

### Completed (phase 44.26 — `.dds` suffix fix for brows/normal maps)

- Fixed morph `dds_name` suffix check (`"dds"` → `".dds"`) so
  `uh_hed_stb_0t.dds` no longer becomes `.dds.dds`; brows/beard overlay now
  actually loads (`face hair ... loaded=1 512x512`), as do material-bound
  face normal maps with `.dds`. Verified with `113410` at 5 s with Morrigan
  in the party; `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.25 — skin tint mask alpha and brow/beard split)

- `tint_mask` skin weight now uses the **alpha** channel (not red) in software
  and Vulkan (`Character.mat` RGB = clothing dye masks, alpha = exposed-skin
  weight); fixes pale body skin vs differently coloured face/neck on Morrigan
  and other NPCs. Split `uh_hed_stb_0t` rows: <=120 eyebrows, >120
  beard/stubble regions so brow weights don't add a ghost lower-channel patch.
- **Verified:** `113410` t=5 with Morrigan in party (`morrigan_fix2.bmp`)
  matched skin; `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; corrected
  `docs/native/phase-34-area-actor-scene.md`.

### Completed (phase 44.24 — face normal maps)

- DAO PC DXT5nm normal maps decoded (X in alpha, Y in RGB grayscale, Z
  reconstructed); `.mor` `mml_tNormalMap` / `mml_tAgeNormalMap` loaded and age
  blended by `face_age_weight`; face-batch vertex normals perturbed from
  per-vertex tangent frames and normal-map UV samples. Verified 113410 at 5 s:
  RGB mis-decode (`hannah_normals.bmp`) went dark/mottled on Hannah's profile;
  DXT5nm decode (`hannah_normals2.bmp`) natural. Per-vertex only; per-pixel,
  brow/stubble normals, specular and BSSRDF remain open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.23 — eyebrows and facial hair/stubble)

- `read_head_morph` parses FaceM1 `g_vFacialHairWeights` (brow and
  beard/stubble channel weights), `g_vFacialHairColour` and any
  `mml_tBrowStubble` override; `ActorBody::finalize` bakes the
  `uh_hed_stb_0t` RGBA mask channel mix into the face diffuse toward the hair
  colour after age/palette passes. Verified 113410 at 5 s (`hannah_hair.bmp`):
  natural eyebrows, no mask artifacts; `hair=1` debug. Normal maps/strand
  shading still open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.22 — face tint-mask palette)

- `.mor` FaceM1 `mml_vTintMaskColours` (10 vectors: diffuse/specular
  opacities + diffuse/specular colour pairs for R lips, G eye shadow, B blush,
  A skin) parsed with `read_head_morph`; baked into the per-actor face
  diffuse texture in `ActorBody::finalize` with `uh_hed_maka_0t` mask
  weights (mask R=lips, G=eyes, B=cheeks, A=skin). Skips the clothing-style
  red-channel skin tint for palette-baked faces.
- **Verified:** 113410 at 5 s `hannah_palette.bmp`, no artifacts,
  `DAO_MORPH_DEBUG` logs `palette=1`; `ctest` 41/41, `pytest` 457 passed /
  17 skipped, `compare_cutplay --limit 30` 0 mismatches. Specular palette
  pairs, facial hair/stubble, age normal maps and BSSRDF remain open.

### Completed (phase 44.21 — cutscene area floor, creature heads, aged morph faces)

- **Floor (`ltl400d` Kal'Hirol smith):** the opaque V2.2 Addins copies of
  `dfi_floor_*`/`dfi_wall_*` (4-way tie) were shadowing the readable V2.0
  `packages/core_ep1` copies, so 2,954/3,596 room placements failed
  `parse_mmh`. `candidate_order` now prefers non-V2.2 readable copies and C++
  `ResourceManager::read_resolution` inflates via `read_entry_payload`.
  Rooms now load 2,752 models (172 unique); floor continuous in
  `floor_fixed.bmp`.
- **Hurlock heads:** `apr_base` row 16 Head `HED_DHLa` now adds pre-baked
  `cn_hed_dhla_0.mmh` (non-`dcp` `HED_*`); `418933` heads attached in
  `heads_fixed.bmp`.
- **Aged face:** `read_head_morph` parses `.mor` FaceM1 material overrides
  (`23002`/`0x59dc`/`0x59dd`); `ActorBody::finalize` blends
  `mml_tDiffuse` + `mml_tAgeDiffuseMap` (`uh_hed_elfa_0d` + `uh_hed_olda_0d`
  for Hannah) by the clamped sum of `mml_fAgeBlendWeight` (Hannah 1.14→1.0).
  Remaining face shader effects (age normal map, BSSRDF, facial hair/makeup
  tint masks) still open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches. Docs:
  `docs/reverse-engineering/phase-44-cutscene-playback.md` (summary +
  phase 44.21), `docs/native/phase-44-cutscene-playback.md` (summary +
  phase 44.21).

### Completed (phase 44.20 — equipped cut weapons)

- Equipped main/offhand weapons from `.utc` `Equip_ItemList` primary set now
  resolve via item variation tables (`w_<slot>_<code><suffix>_0.mmh`) and
  attach to parent skeleton `Prop01`/`Prop02`; visibility follows latest
  type-41 `ActionDrawWeapon` draw flags. Verified 418933 spawns 11 hurlock
  weapons (swords/maces/axe/bow/shield) with hand transforms; frame
  `weapons_cut.bmp`; sheathed placement and baseitems column-hash mapping
  remain open.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.19 — static model `ActionLinkToActor`)

- Static model cut actors (arrows/props) now follow active `LinkToActor` (27)
  tracks onto the target actor's skeletal node (`weaponparts.gda` row → node
  code; Prop01 right hand/Prop02 left hand) via parent-world × node-matrix
  transforms. `418933.cut` `plc_arrow_01` follows actor 20 at t=0.1 and actor
  26 at t=0.4 (`DAO_CUT_DEBUG=1` logs, frames `arrow_link_0.1/0.4.bmp`).
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.18 — looping cut pose clips)

- `.cub` node 0xfbb playback flags (bit 0 NoLoop) parsed Python/native and used
  when evaluating cut clips: looping nodes wrap sample time, NoLoop clamps.
  Fixes Hannah in `113410_hannah_bless.cut` (`pose_27` → `mh.dg_bless_lp.ani`,
  4.1 s loop at 1.447 speed = 2.83 s) freezing after 2.83 s while her head
  kept moving. Verified frames `hannah_loop_2.6/3.0/5.0.bmp`.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.17 — static `modelResRef` cut actors)

- Cut actors with a `modelResRef` template (doors/props/arrows) now build a
  static `ActorBody` from their `.mmh`/`.msh` (optional skeleton + cut clip
  layers), instead of being hidden; VFX templates have zero submeshes and
  remain non-drawable. Verified `418933.cut` logs door + `plc_arrow_01` model
  bodies and renders `native/build/scratch/models_cut.bmp`.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.16 — `OrientationFollowsCurve` 39)

- Added `curve_slope_at` (`Curve::SlopeAt` + `Bezier::DerivativeAt` facts)
  and wired MoveSpline `travelSlope` + `ActionOrientationFollowsCurve` (type
  39, category 13) into Python/native playback in lockstep; before GAD
  animation 20. Verified unit tests both sides, `compare_cutplay --limit 150`
  150/150, `ctest` 41/41, `pytest` 455 passed / 17 skipped.

### Completed (phase 44.15 — cut-only `creatureResRef` fallback)

- Cut-only actors now fall back to the `creatureResRef` `.utc` (field 0x1458)
  after mapping/role/template, per `Actor::Bind`; `0x1452` is documented as a
  model resref. Verified `418933.cut` spells the dead hurlock variants using
  `hurlock_lsword`/`hurlock_mace` templates (previously hidden) plus the
  tag-matched ones; still missing static model actors (VFX/props/doors) and
  `ActionDrawWeapon` weapon meshes.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Completed (phase 44.14 — interactive `da_colorfade` overlay)

- Interactive cut playback now draws the sampled `da_colorfade` as a
  fullscreen blended backend quad, fixing missing fades on software and
  Vulkan presenting paths (still frames keep the surface blend). Verified
  `404587.cut` t=9.4 → black frame `native/build/scratch/fade_inter.bmp`.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

### Active

- **Reminder — party selection / cutscene cast:** cut files list every possible
  companion (`HENCH:` tags; `HENCHMAN n` slots); the viewer hides conditional
  party actors by default because the active party is game state. The viewer
  now accepts the exact runtime context via `--party
  <slot0>,<slot1>,...` (`CCParty::activePartyIds` order; `--player` overrides
  slot 0) and `--owner <area tag|utc>` (phase 44.10): `HENCH:<tag>` resolves
  by tag from slot 1, `HENCHMAN n` by slot n, `OWNER` binds the explicit area
  creature/template, and unselected companions stay hidden. When saved-game
  party/roster and conversation context land they should feed these values
  automatically; until then the no-context OWNER fallback is the nearest
  creature within 8 m (50/60 sampled cuts; displaced stages stay unmapped).
- **Reminder — ambient NPCs in cut playback (resolved phase 44.7):**
  `113410_hannah_bless.cut`'s 17 actors are MASTER, four cameras, OWNER, PLAYER
  and `HENCH:gen00fl_*` companions only; the praying Chantry NPCs visible in the
  original are ambient area creatures, not cut actors. The viewer now draws
  ambient `.are` creatures not bound to cut actors at their area placements with
  the deterministic crowd idle pose (16 of the 17 choir-area creatures for
  `arl110ar_chantry`, Hannah is bound to `OWNER`). Cut-scripted kneeling/praying
  ambient animations are still not driven. Headtracking targets are cut actor
  ids (PLAYER -> OWNER here), so there is no hidden tracking target.
- `apr_base` `10050` head is the **decapitation stump**
  (`hf_hed_dcp_0.msh`, submesh `HF_HED_DCP_NeckM1`, material `uh_hed_dcp`) and
  stays **out** of the assembly — including it was my error, corrected: a
  stump appeared over the face. Living head = **UHM (face) + UEM (eyes) + ULM (eyelashes)**
  + hair, proven by render and implemented in Python and C++
  (`_head_parts` / `assemble_body`).
- Naked pieces now respect clothing coverage (`SLOT_COVERAGE`: `rob` covers
  `arm`/`glv`/`boo`, `arm` covers `arm`, `cth` covers `arm`/`glv`): no skin
  showing through the fabric in the render.
- Render architecture documented in `docs/native/phase-31-render-architecture.md`:
  today there is only a software rasterizer in `dao-view`; the execution path
  is the Vulkan backend with GPU skinning, instancing, per-submesh culling and
  per-room streaming, keeping software as the deterministic reference. Step 1 complete:
  `dao::render` (`Mat4`, `MeshData`, `Texture`, `DrawItem`, `Backend`) with
  `SoftwareBackend` (z-buffer, perspective-correct, per-vertex lighting, UV repeat)
  and tests; `dao-view` draws through the backend and the old rasterizer was
  removed — average parity 0.01/0.00 per channel against the previous one. **Vulkan** backend delivered
  (headless, offscreen): pipeline with push constants + UBO, textures via
  staging, host-visible readback, `dao-view --backend vulkan`; parity 0 in the
  synthetic scene and 0.065/255 on the assembled body (identical coverage: 67,240 vs
  67,237 pixels). The clip z had to be encoded (`1 - near/w`); without that
  the depth test discarded pieces. Resident meshes (`MeshData*`), dynamic UBO per draw and scene prepared once;
  measured cost: draw 0.42 ms, resolve 10.6 ms (2 MB offscreen readback) against
  6.8 ms for the software rasterizer on the full frame. GPU skinning
  implemented in both backends (4 weights/vertex, palette in a storage buffer,
  parity 0 software×Vulkan); `dao-view --gpu-skin` enables the real palette
  (`skin_matrices`) with indices mapped by the submesh palette: animated rooster
  identical to the CPU deform (0 pixels, mean 0.000; Vulkan 0/1 and 0.077).
  Required details: do not renormalize the blend and camera by the pose AABB.
  Instancing delivered (`draw_instanced`, matrix+palette per instance, one
  `vkCmdDrawIndexed`): parity 0 with software on 2 instances and 64 roosters at
  4.6 ms/frame. Per-submesh and per-instance culling implemented in the draw list (64 instances →
  19 drawn, 45 discarded). Important correction: `_ll` is **not** LOD (0 pairs in both directions); phase 28
  and 31 updated. The camera now frames the row of instances (64/64 drawn, 0
  discarded).
- Python renderer performance measured and fixed: 60 s of 67 s were DDS
  decoding (pages decoded twice + per-pixel FNV digest).
  `read_dds_bytes(digest=False)` + on-disk cache of decoded pages take
  `menu_shell --mode start` from **45 s to 24 s** (9.4 s with cache), identical PNG output.
  This is the oracle; the runtime is C++.
- `dao-view --assemble` merges body meshes without normalizing and rotates Y-up
  → Z-up: assembled Leliana appears standing (9,983 vertices / 14,012 triangles).
  The head (`hf_hed_dcpa_0`) is authored relative to the `hed` bone and ends up out of
  place with the raw merge; the per-bone bind transform still needs to be applied.
- Humanoid body assembled from parts: `Human`/`Dwarf` rows have no single
  mesh; the chain is `Equip_ItemList → .uti (BaseItem/ModelVariation) →
  *_variation.gda table (10007/10008/10009) → <hm|hf>_<slot>_<code><suffix>_<n>.mmh`.
  Verified examples: `gen_im_cth_cha_a00` → `hf_rob_chaa` (6 meshes on
  Leliana), `gen_im_arm_bot_lgt_ltr` → `hf_boo_lgta`; Oghren → `hm_boo_hvyd`,
  `hm_arm_hvyd`, `hm_glv_hvyd`. `bodyparts.gda` is the slot table, not the
  piece table. The head comes from `apr_base` `10050` (`HED_DCPa` → `hf_hed_dcpa`) and slots without
  equipment use `naked_variation.gda` (`arm`/`glv`/`boo`, code `nud`).
  Sweep of 120 `.cut`: 318 `part-model` actors assembled (4,503 meshes).
  Hair/facial morph remain out (the `.mor` only brings morph). Native port
  (`VariationTables`/`assemble_body`) included in the digest: **3156 `.cut`,
  0 divergences**.
- Cutscene actors bound: slots are a role (`MASTER`/`PLAYER`/`HENCHMAN n`/
  camera, `tools_null` `template`), the movie's camera/shot (`final`, `behind`,
  `Camera 2`), or an object tag. Chain implemented: `.utc` (direct or via
  `Tag → TemplateResRef` of the area) → `Appearance Data.Appearance_Type` →
  `apr_base.gda` (`10003`/`10005`/`10006`/`10010`) → `<model>_<n>.mmh`.
  `C_DOGa.mao` is material XML, not a mesh list. Sweep of 120 `.cut`
  with the objects of `urn200ar_ruined_temple.are`: 104 actors bound, 300
  `part-model` (humanoids assembled from parts, no single mesh), 23
  `needs-area`, 1 `no-mesh`. Each cutscene's area is inferred by tag
  overlap against the 346 `.are` (`cut_area.py`, index of 11618 tags in ~3 s) and
  tied areas give the same template, so the candidates are merged;
  43 `.are` from `Addins/dao_prc_*` are V2.2 and stay unreadable by policy.
  Full sweep: 3698 `.cut`, 39786 slots — 2706 bound, 15969 roles,
  10372 `part-model`, 9869 scene, 654 `needs-area`, 96 `no-mesh`, 75
  `unknown-appearance`, 45 `protected-template`, 542 unreadable V2.2 `.cut`.
  Native port done: `ResourceManager::resolve_variant` (variants `_ll`/
  `_lowlod`/`_m`/`_f`), `dao::world::AppearanceTable` (`apr_base.gda`) and
  `dao::world::bind_actors` + `dao-actors`; `compare_actors.py` compares the
  C++ FNV-1a64 digest with the oracle: **3156 `.cut`, 0 divergences**.
- Resource variants resolved: `_ll` (2,581 `.mmh` + 2,581 `.phy`) and
  `_lowlod` (2,928 `.dds`) **have no** unsuffixed name in the index, so they are only
  reachable by asking for the variant. `variant_candidates()` sorts from the most
  specific to the generic and `resolve_variant()` returns the first existing one;
  `native/tools/check_variants.py` sweeps the 8,090 and closes with 0 divergences.
  `_m` is almost all DLC V2.2 `.fxe` (59,345), out of scope by protection.
- UI renderer: `src/dao_port/gfx.py` decodes `CFX`→SWF, display lists,
  shapes (edges with `GeneralLineFlag`/`VertLineFlag`) and
  `GfxExternalImage` via atlas. Harness: **2,286/2,461 complete shapes (92.9%)**,
  550 closed polygons (was 19.3%/33); shape 10 matches FFDec's SVG.
  `render_gfx.py` draws the static frame of `mainmenu.gfx` (side ornaments +
  background). Text: `parse_edit_text` verified (4 fields in `mainmenu`, font 6),
  `ImportAssets2` → `gfxfontlib.gfx` resolved, glyphs decoded (offsets
  relative to the offset table, Y downward; `L` 268 pts) and text drawing
  validated on a proof screen. In the static frame there is no visible text (fields
  are markup of the login widget). `DefineSprite` fixed (moves merge;
  zero `char 0` in the three movies). FFDec is not a composition oracle: its
  frames come out as flat rectangles. The menu content (buttons/logo) is
  assembled by ActionScript 2 at runtime — 92 scripts incl.
  `MainMenu extends Scene` and `ExternalCommands`.
- Closing the cutscene: the data path is resolved in phase 44 (action ids and
  fields, `CURV` evaluation, `.stg` placements, active camera/FOV, actor
  transforms, animation clip actions, cub node names bound through `0x1518`).
  Remaining: wire the playback sampler into a rendered frame (area actors + cut
  camera) and apply GAD/pose/FX/visibility/speak-line actions; exact layering
  when actions overlap and the order of the four `.cub` links are still open.
- Port `index_cache.py` only if the native index build (~0.5 s) stops being
  acceptable.
- Confirm by runtime observation (not static analysis) the full container
  search order inside a package and the activation of
  modules/Addins, today inferred: 30,767 names tie in layer and `Priority`.
  Static corroboration (360 recomp build, `docs/reverse-engineering/
  phase-21-recomp-cross-check.md`): the mod converter inserts names with
  `emplace` after scanning `packages/core/data` and only then `modules/<m>/data`,
  so `packages/core/data` wins over `modules` on a tie — but it does not cover
  `textures`/`Addins`/layers, which remain inferred.
- Confirm the handling of `_m`/`_f` and `_a`/`_a2`/`_v`; `_ll` already verified
  as a distinct name (not LOD: 0 pairs).
- Confirm the priority between `modelhierarchies.erf` of modules/DLCs with the
  same `.phy` name and check that order in the native runtime.
- Confirm by observation the merge order of the talk tables (module, package,
  Addin) and the choice between base and `_f`; today diverging duplicates become
  `conflict` instead of an assumed winner.

### Blocked

- Remote push will be done manually by the user; the agent must not try to
  authenticate or run `git push`.
- Static code analysis is blocked: `.text` has entropy 7.997 in
  every block and the entry point is in `.bind`, which copies 776 bytes to the
  stack and decrypts before executing. It is the Steam DRM wrapper (CEG); see
  `docs/reverse-engineering/phase-8-executable-protection.md`.
- The negative searches for `ARL`/`NAVI`, for GFF4 labels 3086–3120 and for xrefs
  of the attribute pool are a consequence of that encryption, not an absence of code.
- Resuming code analysis requires a dump of the decrypted image from a running
  process (Windows/Wine) or runtime observation; both depend on the user.
- Full semantics of `State`, authorization and V2.2 protection flags still
  unknown for the runtime.
- The 52 `.are` of `designerareas.erf` in V2.2 containers belong to encrypted
  DLC Addins: all 346 V2.2 containers have flags `0x21`
  (encryption `2`, no compression) and the payloads are neither zlib nor readable
  GFF. Without the DLC key, they stay out of the area reader; do not try to
  break the protection. The template index also has 868 winning `.utc`,
  `.utp`, `.utt` and `.utm` in V2.2; they are skipped without reading or decrypting.

Initial movement: `dao-walk` walks on the nav grid (`yaw 0` → 32 m free;
`yaw −π/2` → blocked at 2.72 m; `yaw π` → 29.28 m with 17 blocked steps).
Pitfall: sliding with `cos(π/2)` moved 4e-6 m and counted as progress — the threshold
is now 0.1% of the step. Per-cell height (`3093`) still without proven semantics.

Controllable viewer: `dao-area-view --interactive` (SDL2) walks with WASD over the nav
grid (1.6 m/s, destination cell must be walkable), third-person camera
at 6 m. Verified without a display via `SDL_VIDEODRIVER=dummy`: 60 frames, 0.29 m,
final `(0.69, −10.76)`; `--frames`/`--auto-forward`/`--offscreen` for testing.
Software backend costs ~1.5–2 s per frame on the full grid → real use requires a
Vulkan swapchain (Vulkan backend is offscreen only today). The interior frame near
`(0.53, −11, −3.83)` has no continuous floor — investigated: the 30 `.rml` have no
floor there (42 models contain the point, all decorative from `lak401d_0.rml`;
`lak401d_0_ll` is an **empty** shell: `6005` empty, `6306` without children). Data
gap (terrain from another system?), not a loading bug.

`--backend vulkan` in the area viewer **now matches software**: full
frame 54.6% → **0.3%** differing pixels, and per batch `tvi_master` 44.8% → 0.4%,
`snowpack` 21.1% → 0.1%. The "GPU defect" was the **software** rasterizer, which on the
textured path multiplied by `tint` and forgot `light` (the shader applies
`base * in_light`). Residue: `alpha_test` (only software discards alpha) and
`item.tint` (Vulkan uses only `item.colour`).

Interactive viewer on the GPU: `--interactive --backend vulkan` presents via an SDL
texture (no swapchain). Mesh buffers are now **cached between frames**:
`begin_frame` dropped from ~5.8 ms to 0.01 ms; `resolve` (readback) 2.46 ms at 480×360.
The interactive camera now uses `--distance` (before it was fixed at 6 m and went into the wall).

`--present`: real Vulkan window (swapchain + blit + FIFO present). Verified under
**Xvfb/X11** (screen capture with rendered geometry; ~5 ms/frame at 640×480 without
vsync). Pending: exercise it on the desktop's Wayland WSI, and recreate the swapchain on
resize more broadly (today only on `VK_ERROR_OUT_OF_DATE_KHR`).

Camera orbit fixed: the formula was still Z-up (x/y plane, z height) in a
Y-up space, so the side arrows raised/lowered the camera in an ellipse. Now
`eye = (t.x − d·cosP·sinY, t.y + d·sinP, t.z + d·cosP·cosY)`; constant height
verified at 4 yaws; pitch limited to ±1.35 rad. The user confirmed 120 fps at
1080p with `--present` before this fix.

Free camera: `--fly` (or key `F`) decouples the camera from the player — WASD in the
view direction, Q/E down/up, Shift 4×, right button + mouse turns. Verified
headless: 600 frames of `--auto-forward` move the camera parallel to the view vector
(`(-7.61,14.76,-64.19)` → `(-3.95,12.39,-69.54)`).

Keyboard input fixed: rotation by state (not auto-repeat), `D`/`F`
used the wrong variable, yaw inverted, strafe `(cos yaw, 0, sin yaw)` and mouse
signs. WASD "did nothing" in walk mode because the hall cell is not
walkable — `F` (now working) switches to the free camera.

Keyboard on Wayland: the user's SDL delivers arrows/Tab/numeric but **not letters**
(keysym unresolved). Movement is now read from `SDL_GetKeyboardState` by
scancode, and `Tab` toggles fly/walk; `SDL_VIDEODRIVER=x11` is the solution when the
letters do not arrive (verified on Xvfb).

GPU filtering: mipmaps generated by blit + trilinear sampler with anisotropy up to 8
(before: nearest, 1 mip, `maxLod = 0` → textures crawling while walking).
`DAO_VK_NEAREST=1` keeps the exact mode of the parity tests (measured difference
between the two modes: 15.3% of pixels).

**Known, deferred**: on Wayland SDL does not deliver keysym for letters/space (only
arrows, Tab, numeric and modifiers); it is not a viewer bug — `SDL_VIDEODRIVER=x11`
works. Movement already uses scancodes to reduce the impact.

Floor shimmering: **cause found** — `Tvi_DomeFloor_1_0` (z 0.00..0.18) and
`Tvi_DomeFloor_2_0` (z −0.20..0.00) in the same place: bottom face of one and top of the
other coplanar at z=0. **Backface culling** was missing. Now on by default in
both backends (GPU: frontFace CW + CULL_MODE_BACK; `DAO_CULL=0` turns it off): contention
drops from 1600 → 33 pixels and software×Vulkan is at 0.29%.

Global culling **reverted** (the level mixes winding: the floor disappeared). What stayed:
models stacked at the same XY go down 1 mm → contention 1600 → 558 pixels; the remaining pair
is missing (same material, different placements). Culling is now opt-in.

History: confirmed as depth contention (it disappears with
`DAO_VK_NODEPTH=1`). Already done: removal of **21 duplicate placements** (same file +
position + orientation) and optional per-draw depth bias
(`DAO_VK_DEPTHBIAS=1`). Reversed-Z and `GREATER_OR_EQUAL` tie-break were measured and
discarded. Still to do: identify the exact pair of floors (ask the user for coordinates).

## Next Move

Live next steps (after phase 47 follow-up):
1. **Script-action and area/trigger progression:** dialogue line actions now
   write plot flags; remaining work is to execute dialogue script actions and
   the cut/area trigger scripts (`bhn100ar_castle_cousland.ncs`,
   `gen00cs_cutscene_end` caller locals `CUTSCENE_SET_PLOT*`) through the
   script VM so new-game/dialogue/cut events write flags the save writer
   persists; verify a flag change from a real trigger or cut then save/reload
   it.
2. Correct the Dalish Elf / City Elf `kOrigins` areas to match their intro
   cut resources (`bed100ar_forest_clearing`, `bec110ar_players_house`) and
   wire their intro cuts and any opening talks; combine the new-game intro
   passes to avoid extra area loads.
3. Creature health persistence, journal/codex side effects of SetPlotFlag,
   and launcher save-path options remain open from phase 46.

Historical phase 42 physics plan (kept below):
`docs/native/phase-42-physics-and-state.md`. Steps 1–5 are done (probe, Jolt
behind `dao::physics::World`, area static geometry in Jolt, character
controller, real actors from the `.phy` as dynamic compound bodies).

1. ~~**Step 2 — Jolt behind `dao::physics::World`.**~~ **done** (phase 42.2).
2. ~~**Step 3 — area static geometry in Jolt.**~~ **done** (phase 42.3):
   `dao-physics-drop` drops a box in `lak401d` and it sleeps on the collision
   floor within <1 cm of the oracle `height_at` (`.opf` + `.phy`, not the `NxuStream`
   of the `.arl`, which is redundant and not decoded yet).
3. ~~**Step 4 — character controller.**~~ **done (phases 42.4/42.5/42.8):**
   `Character`/`add_character` + `JoltCharacter` (Z-up capsule), hermetic
   ramp/wall/edge tests and `dao-physics-walk` on the real static geometry;
   `dao-physics-walk --to` follows the `find_path` route; the shell's `WalkGate`
   is replaced by the capsule (`--walk`, `--walk-test`, `--path`).
4. ~~**Step 5 — dynamic bodies per actor** (capsule + push), then props.~~
   **actors done (phases 42.6/42.7):** pushing via `CharacterVirtual`, real
   creatures as dynamic compound bodies read from the body-part `.phy`
   (`dao-physics-actors`, 79 actors / 1,437 shapes in `urn200ar_ruined_temple`,
   ash wraith pushed 0.83 m, digest parity `7ddf2306b8ddbc4e`).
5. ~~**Placed props** (phase 42.9).~~ **done:** `read_placeable_collisions`
   resolves 64 placeables / 128 shapes in `urn200ar_ruined_temple`; the shell
   adds them as 128 static bodies (world 5,318 bodies) and `dao-physics-props
   --dynamic` builds dynamic compound props (digest parity
   `9d21c1e41e625345`). The same phase fixed the `.phy` box convention (dims
   are half extents).
6. ~~**Convex radius vs `skinWidth`** (phase 42.10).~~ **done:** every sampled
   `.opf` shape (28 files, 18,888 shapes) stores `<skinWidth>0.050000001` =
   float32 0.05, equal to Jolt's `cDefaultConvexRadius = 0.05f`; the reader now
   exposes `skin_width` and `BodyDesc::convex_radius` hands it to Jolt, so no
   tuning was needed.
7. ~~**Scripts/gameplay react to walking** (phase 42.11).~~ **done:** the ARE
   trigger polygon is read (C++ + Python) and the shell fires the trigger's
   `.utt` EventScript with event 8 when the walking capsule enters it
   (`--path` reports the crossed volumes and their script runs; interactive
   prints `trigger entered`). Real trigger volumes in the temple: `gen00tr_talk`
   and `gentr_party_trigger` on the spawn → (0, 27) route.
8. ~~**Player body** (phase 42.12).~~ **done:** `dao-area-view --player <utc>`
   spawns the origin's `player_placeholder_*` creature (assembled through
   `assemble_body`, posed with the standing idle clip) at the walking capsule
   and turns it toward the movement; `dao-game` passes the origin's template
   (`human_m` / `elf_m` / `dwarf_m`). The mesh is uploaded once and moved via
   the draw transform. Interactive without `--at` now spawns at the first
   placed creature instead of the swapped render-space centre.
9. ~~**Visible area, NPC collision, walk clip** (phase 42.13).~~ **done:**
   `dao-game`/interactive renders rooms + props by default; interactive NPCs are
   static compound `.phy` colliders (temple 5,397 bodies); the player uses
   `cs_crowd.idle01` standing and `cmov.walkf` walking via the skinning palette;
   scene-extent auto-framing no longer breaks the interactive follow camera.
10. ~~**Vulkan texture pool + camera/zoom** (phase 42.14).~~ **done:** 2048 texture
    descriptor sets (was 64) so a full origin area keeps its textures and HUD
    atlas; interactive distance 4 m with mouse-wheel zoom 1.5..60 m; blockout
    roof/ceiling blockers remain intentionally hidden.
11. ~~**Area transition loads the destination** (phase 42.30).~~ **done:**
    `DoAreaTransition` is now executed by the host. The VM runs placeable USE
    scripts (`EVENT_TYPE_USE` = 14, creator = hero, `OBJECT_SELF` = placeable;
    the stack/self fixes are in both C++ and Python) and reports the
    `(area, waypoint)` request; `dao-area-view` and `dao-game` reload the
    destination area at that waypoint (new `--waypoint <tag>` spawn and
    `--use <tag>` headless check). Real script `den360ip_to_map` transitions
    `den360ar_slaver_compound` → `den300ar_elven_alienage` at
    `wmw_den_alienage_ne`.
12. **Next:** make world travel and persistent state real: world-map
    destinations (`"world_map"` load hint) and plot-gated triggers, and give the
    script VM a real party/game state (the player creature is one member;
    dialogue and triggers can read/write persistent state).

Recommended order (phase 39, historical):

1. **`.phy` — complete the semantics (the reader already exists).** `phy_scene.py` decodes
   the GFF4 tree and the PhysX `NXS`/`MESH` payload with tests. Still to do: read what the engine
   schema names and we ignore today: collision group (`0x1865`), collision
   mask (`0x17af`–`0x17b6`, `0x1885`, `0x1897`, `0x18a1`), `allowEmitterSpawn`
   (`0x1864`), `fadeable` (`0x186c`) and object volume (`0x185d`); then use the
   group to filter collision. Open divergence to resolve first: DAODecomp labels
   4 = mesh and 5 = heightfield, but in 1,200 base `.phy` there is **no type 4** and the
   `6077` payload only appears in type 5. Count the `.phy` from `Addins/`
   with a protected payload (`e3 d2 2f 9a`) as `skipped`.
2. **Material semantics, not name.** Read the `.mao` semantics and apply
   `punchthrough` (alpha test), `hair`/`MultipassHair` (extra strand pass),
   `transparent`/`additive` (blend), `LowLOD`, `terrain`, `occluder` as engine rules.
   That replaces the name heuristics (including `--interior`) and is the
   correct path for the floor shimmering: the internal faces of stacked slabs
   (`Tvi_DomeFloor_1_0` z 0.00–0.18 over `_2_0` z −0.20–0.00) are
   discarded by semantics, not by global culling — which was already tested and
   **erased the floor** because the level mixes winding.
3. **Collision in `walk`/`fly` mode.** Replace the walkable-cell test with
   shape sweeps of the `.phy` (box/sphere/capsule first, cooked mesh
   later), keeping the nav grid as fallback and reporting which of the two rejected the
   step.
4. **Script VM.** `NCS` decoder + opcode table (NWScript `0x01`–`0x2D` and
   DAO extensions `0x2E`–`0x39`: `WaitFor`, `WaitUntil`, arrays, `Stop`,
   `SetWaitTimeout`). Side effects of `SHRIGHTII`/`USHRIGHTII` are
   documented in the oracle (rounding toward zero and arithmetic `sar`).
5. **Character controllable by mode** (`GameModeExplore`): mode state +
   input + third-person camera over the real collision; then
   `GameModeDialog`/`GameModeCutscene` reusing what already exists for `.dlg`/`.cut`.
6. **Verification infrastructure (before the next reader).** Adaptation of
   fnv_decomp: `oracle/manifest.json` (reader → file → corpus sample →
   FNV-1a digest → counts → order), base digest set and progress table with
   a denominator per subsystem (artifacts and bytes). The "fixed binary" the fnv_decomp uses is, here, the frozen Python oracle — manufacturing it first
   is what allows every merge to only need to be identical to the baseline.
7. **Resource precedence, re-measured.** Apply the engine rule
   (`/patch` = `0x40000000|n`, `/override` = `0x40000000|(n+499)`) and re-run
   the sweep of tied names; only then decide whether the ordering changes.
8. **Script VM with the 863 signatures** (xoreos `function_tables.h`) and the
   opcode table (DAODecomp `VMOpcodes.h`), including `WaitFor`/`WaitUntil`/
   arrays and the details of `SHRIGHTII`/`USHRIGHTII`.

Earlier items (phase 38 and before, kept as history):

## Next Move (previous)

Short state: the world already assembles itself from the data — containers → GFF →
area/objects → appearance → body → materials/textures → backend — and there is an
area frame with textured creatures, upright and with a face. What is missing is
**animating/deforming those actors**, **props** and the **hair tint**.

Recommended order:

1. **Skin per actor in the area scene.** `dao-view --gpu-skin` already applies the real
   palette (`skin_matrices`) with indices mapped by the submesh palette and matches
   0.000 against the CPU deform; still missing is `dao-area-view` keeping skeleton+skin
   per actor and choosing a pose (bind for now, then `.ani`, then
   cutscene clip). Known pitfalls: the blend does **not** renormalize and the
   camera/culling must consider the pose.
2. ~~**Props (`placeable`)**~~ **resolved** (phase 35). The `.utp` is GFF3
   `UTP V3.28` and `Appearance` indexes **`placeable_types.gda`** (GFF4, 527
   rows, 525 with a model): `10005` id, `10006` name, `10008` model **already with
   variant suffix** (`PLC_LrgWdDrR_01_0`), `10009` `.anb`. `dao-area-view
   --props` draws doors/chests/braziers; C++×Python parity 64/64 in the test
   area. Automatic framing already considers the props (radius 10 from the target); pending
   `.anb` without animating.
3. **Hands: they exist as a mesh.** Isolated render of `hm_cth_comc_0` shows **modeled hands**
   with fingers at the sleeve ends, in a pale tone. That overturns the old
   hypothesis of "hands only painted in the atlas": the geometry is there. Still to measure the texel at
   `pm_cth_comc_0d.dds` at the UVs of those vertices to know whether the defect is ours or whether the
   data expects a skin tint. Frame in `native/build/scratch/cth.bmp`.
4. **Re-verification by render (chantry, 13 creatures)**: hair **renders** (gray,
   visible at the nape) and leg × boot is **resolved**; the **hands stay pale**,
   without skin tone — the reason follows what was recorded: in those outfits the hands are painted
   in the clothing atlas, and per-material tint would recolor the fabric. Frame in
   `native/build/scratch/hands_check.bmp` (+ crop `hands_crop.png`).
5. **Hair color.** `pn_har_all` uses `mml_tPackedTexture` + `mml_tTintMask`
   (no `mml_tDiffuse`); the alpha cutout is already on
   (`HairAlpha.mat`/`Eyelash`), still to multiply by the `.mop` preset tint
   (fields `23001`/`23022`).
4. Suspicion recorded to close it: the axis swap `(x,-z,y)` in
   `dao-area-view` was chosen by render and may be compensating for the
   quaternion convention in `placement_matrix`. An object with a known rotation
   and a distinct front face settles this in one image.

5. ~~**Level geometry**~~ **first frame ready** (phase 36):
   `dao-room-view --env <env>` reads the `.rml` of `core/env/<env>/<env>.rim` and
   draws the scenery. Measured in `kcc000d`: 359 rooms, 2,866 models, 33 without a
   mesh, 4,516,214 vertices, 5.07 s (1200×800, no texture). Environment
   discovered: the `.are` carries `Layout` (not `RoomList`) — the temple uses
   **`lak401d`**. `dao-area-view --rooms` already draws actors + props + scenery in the
   same frame (30 rooms, 2,765 models, 212 unique meshes, 1.87 s at 1000×700 — geometry
   cache cut 12.4 s → 1.87 s). **Nav grid decoded** (phase 37): the ARL carries `3020 -> 3110` with
   `405 x 598` cells of 0.5 m, clearance 2.1, `base (-85.83,-41.33,41.25)`,
   `normal (0,0,1)`; per-cell flags (`10` = 178,220, `1` = 43,567, `9` = 20,403), room id
   and link, plus static physics. Cells with a room: **67,001 of 242,190**;
   `flag==1` (43,567) is a subset of the room cells — 23,434 room cells
   have flag `10`, and the difference is not explained. Genitivi is in a
   walkable cell (`172,60, room 5`) — so the point is reachable and what is missing there is a
   floor mesh, not walkability. Resolved: id `3114` is a **region**, not a room —
   the grid uses `{0,1,5,6,11,15}` and region 5 covers 34,032 cells in room 13885,
   9,447 in room 8, etc.; the spatial join covers 67,001/67,001 cells. Oracle in `src/dao_port/nav_grid.py` (11 tests) and port in
   `dao::world::NavGrid` (`native/src/world/nav_grid.cpp`), with
   `dao-nav-dump` + `native/tools/compare_nav.py` for parity by digest
   (`lak401d`: 405x598, walkable 67001, digest `4c9fa44690b1b929` on both
   sides). Sweep of the 158 `.arl` of `core/env`: 157 with a grid and identical
   C++×Python digest, 1 without navigation (`den510c.arl`, no `3020`; the two
   readers agree). Doc in `phase-37-navigation.md`.
   `dao-area-view` already uses the grid: `nav 405x598 walkable 79/79` in the temple area
   (all creatures in walkable cells).

Fixed the "broken glass" of the interior views: the rasterizer now
   **clips at the near plane** (`w > 1e-3`) before rasterizing — without that,
   triangles crossing the camera painted the whole screen. `--eye` puts the camera
   on the actor. `--room-radius R` already does distance culling
   (2,765 → 40 models with R=25; 1.87 s → ~1.07 s). `--at x y z` (free viewpoint) and culling anchored to it. The canonical camera (`look_at` + perspective, up `+Z`) replaced the
   manual projection; two real bugs fixed along the way: order `view * projection`
   (it was `projection * view`, 0 fragments) and `m[15]` of the perspective (identity
   left `w = -z + 1`). Now it draws (81,144 triangles, 1.39 M fragments,
   1.17 M pixels), but the close-up view still comes out in flat bands — camera
   probably inside a large surface; open. Found and fixed a real defect: room models with
   degenerate extent of ~3.46e9 units (`prp_collision_wall`, `fxe_*`) surrounded the
   camera and produced the "flat bands"; now they are discarded (diagonal >
   5,000). Room materials resolve (11/13 with diffuse). `BLK_Master`/`black` are
   **blockout materials without texture** (`BLK_Master.mao` has an empty texture list) and are now discarded (escape `DAO_SHOW_BLOCKOUT=1`). The whole
   area/overhead view is the reliable one; interior framings remain open.
   Fixed: `--at` was in area space and the renderer in swapped space;
   the right mapping is `(x, z, -y)`. Three camera bugs fixed in total:
   `m[15]` of the perspective (identity left `w = -z+1`), product order
   (`projection * view`, since the rasterizer is column-vector) and up axis (**+Y**,
   not +Z — with +Z the character came out lying down). Verified: character standing and
   textured at 5 units; area coherent from above. At `(-16,44,1.5)` there are only
   isolated snow/terrain meshes — it is the `lak401d` data, not a render failure.
   **First readable temple frame**: `--at 3 79.7 6.4 --distance 70 --pitch
   0.5` (room `lak401d_15030`, 463 models) shows floor with medallion, columns,
   arches and friezes; snow/ice from external props still covers part of the view — `--interior` filters
   by name (`snow`, `icicle`, `treeline`, `fxe_`, `snowpack`) and reduces
   463 → 266 models, clearing the medallion and capitals. Flag `3109` exposed as `RoomModel.flag` (Python+C++) and new
   `--exclude-flag 2` (data-driven: removes FX/snow/tapestry, keeps
   architecture) — `models 463 → 255` with `--interior --exclude-flag 2`. The name
   filter remains available (heuristic **justified by data**: RML/ARL/ARE have no
   interior field; flag `3109` only distinguishes 0/2 and value 2 falls on FX/snow/tapestry,
   not "exterior").
   Attempt to use a `.cut` camera as an oracle: 0 of 400 cuts match temple tags
   (cutscene actors do not use `urn200cr_*`), so that shortcut does not
   exist; the binding is by `CutActor.tag`/`index`. Diagnostic
   tools already available: `--yaw`, `--pitch`,
   `--exclude <substr>` and counters `raster triangles/fragments/drawn` under
   `DAO_AREA_DEBUG=1`. Pending: interior floor (empty ground in `lak401d`), frustum culling and deciding `DAO_CULL` winding.

6. **Static physics** (phase 38): blob `3745` of the ARL is **PhysX NxuStream**
   (magic `NXUSTREAM`)** — 1,062,929 bytes in `lak401d`, with total size and
   count (`0x67`=103) in the header. It is not a triangle list and cannot be
   treated as collision without reading the stream. Probable source of the solid floor missing
   in that room. Object table already decoded (`ef cd ab 00` + type + size +
   `67 45 23 01` + name): **2,367 records** — 1,873 `Actor_#`, 246
   `TriangleMesh_#`, 246 `Box`/`Capsule`, 1 `Scene_0`, 1 `Physics`; colliders
   named per mesh (`ColNWBox_TVI_smwall_01_0_#`). Oracle in `src/dao_port/physics_stream.py` (8 tests) validates 2,367
   records; fake marker names are filtered by ASCII pattern. Next
   step: extract vertices/indices from a `TriangleMesh`.

After that: playable cutscene (nodes↔actors, `CURV` camera), `.ncs`, physics,
AI/combat.

Initial movement: `dao-walk` walks on the nav grid (`yaw 0` → 32 m free;
`yaw −π/2` → blocked at 2.72 m; `yaw π` → 29.28 m with 17 blocked steps).
Pitfall: sliding with `cos(π/2)` moved 4e-6 m and counted as progress — the threshold
is now 0.1% of the step. Per-cell height (`3093`) still without proven semantics.

Controllable viewer: `dao-area-view --interactive` (SDL2) walks with WASD over the nav
grid (1.6 m/s, destination cell must be walkable), third-person camera
at 6 m. Verified without a display via `SDL_VIDEODRIVER=dummy`: 60 frames, 0.29 m,
final `(0.69, −10.76)`; `--frames`/`--auto-forward`/`--offscreen` for testing.
Software backend costs ~1.5–2 s per frame on the full grid → real use requires a
Vulkan swapchain (Vulkan backend is offscreen only today). The interior frame near
`(0.53, −11, −3.83)` has no continuous floor — investigated: the 30 `.rml` have no
floor there (42 models contain the point, all decorative from `lak401d_0.rml`;
`lak401d_0_ll` is an **empty** shell: `6005` empty, `6306` without children). Data
gap (terrain from another system?), not a loading bug.

`--backend vulkan` in the area viewer: it runs and writes a frame, but **is not
equivalent** to software. Batch bisection (`DAO_MAX_BATCHES`): up to 32 batches
diff 1.3–1.4%; 34 → 21.5% (color error); 36+ → 54.6% and lit drops ~15k (geometry
disappearing). Causes: (1) descriptor set per draw without texture — fixed with
`white_set_`; (2) **`VkBuffer` of instances created per draw and never freed** —
an arena with an offset is missing (same pattern as the dynamic UBO). Fixed: instance arena, reset of `uniform_slot_`/palette cursor per
frame (before, the UBO wrapped after ~13 frames and the palette was always written at offset
0) and cached `white_set_`. **The divergence is per batch, not per count**: `snowpack` alone = 21.1%
(`trashpile`, `prp_pot01` = 0.0%); synthetic test with 64 draws and 256² textures
passes with difference 0. Per isolated batch: `tti_master` 0.0%, `trashpile`/`prp_pot01` 0.0%,
`snowpack` 21.1% (color only, equal coverage), `tvi_master` 44.8% with **16k fewer
pixels** (geometry clipped — suspected plane clipping). z-fighting was
tested and discarded (coplanar quads tie the same in both backends).
`vkAllocateDescriptorSets` does not fail. Next step: synthetic repro in
`native/tests/vulkan_render_tests.cpp`. Software remains the reference.

Software rasterizer **parallel by scanline bands** (`resolve` projects once
and distributes the bands across `hardware_concurrency()` threads): 1024×768 with 40
batches drops from **62.6 ms → 24.7 ms** of raster; output **byte-identical** between 1 and 12
threads (verified with `cmp`). Knobs: `DAO_SOFTWARE_THREADS`, timing under
`DAO_SOFTWARE_TIMING`. Interactive loop 640×480, 40 frames: 2997 ms → 2466 ms
(the rest is scene build). After that: parallel projection, culling by screen bbox per
band, cached `1/w` and parallel ARGB packing → 640×480 raster from
**32.0 ms to 13.5–16.4 ms**, byte-identical output (640×480 and 800×600). Per-triangle binning was tried and **is slower** (36.0 ms serial / 21.5–23.8
parallel) — reverted with the number recorded. **Persistent** pool implemented (round-robin, no lock in the loop): 640×480 drops from
31.0 ms (1 thread) to **14.0–15.1 ms** (12), against 15.4–16.6 with per-frame
spawn; byte-identical output. Binning only for large items or tiles remains.

Interactive viewer on the GPU: `--interactive --backend vulkan` presents via an SDL
texture (no swapchain). Mesh buffers are now **cached between frames**:
`begin_frame` dropped from ~5.8 ms to 0.01 ms; `resolve` (readback) 2.46 ms at 480×360.
The interactive camera now uses `--distance` (before it was fixed at 6 m, went into the wall).

`--present`: real Vulkan window (swapchain + blit + FIFO present). Verified under
**Xvfb/X11** (screen capture with rendered geometry; ~5 ms/frame at 640×480 without
vsync). Pending: exercise it on the desktop's Wayland WSI, and recreate the swapchain on
resize more broadly (today only on `VK_ERROR_OUT_OF_DATE_KHR`).

Camera orbit fixed: the formula was still Z-up (x/y plane, z height) in a
Y-up space, so the side arrows raised/lowered the camera in an ellipse. Now
`eye = (t.x − d·cosP·sinY, t.y + d·sinP, t.z + d·cosP·cosY)`; constant height
verified at 4 yaws; pitch limited to ±1.35 rad. The user confirmed 120 fps at
1080p with `--present` before this fix.

Free camera: `--fly` (or key `F`) decouples the camera from the player — WASD in the
view direction, Q/E down/up, Shift 4×, right button + mouse turns. Verified
headless: 600 frames of `--auto-forward` move the camera parallel to the view vector
(`(-7.61,14.76,-64.19)` → `(-3.95,12.39,-69.54)`).

Keyboard input fixed: rotation by state (not auto-repeat), `D`/`F`
used the wrong variable, yaw inverted, strafe `(cos yaw, 0, sin yaw)` and mouse
signs. WASD "did nothing" in walk mode because the hall cell is not
walkable — `F` (now working) switches to the free camera.

Keyboard on Wayland: the user's SDL delivers arrows/Tab/numeric but **not letters**
(keysym unresolved). Movement is now read from `SDL_GetKeyboardState` by
scancode, and `Tab` toggles fly/walk; `SDL_VIDEODRIVER=x11` is the solution when the
letters do not arrive (verified on Xvfb).

GPU filtering: mipmaps generated by blit + trilinear sampler with anisotropy up to 8
(before: nearest, 1 mip, `maxLod = 0` → textures crawling while walking).
`DAO_VK_NEAREST=1` keeps the exact mode of the parity tests (measured difference
between the two modes: 15.3% of pixels).

**Known, deferred**: on Wayland SDL does not deliver keysym for letters/space (only
arrows, Tab, numeric and modifiers); it is not a viewer bug — `SDL_VIDEODRIVER=x11`
works. Movement already uses scancodes to reduce the impact.

Floor shimmering: **cause found** — `Tvi_DomeFloor_1_0` (z 0.00..0.18) and
`Tvi_DomeFloor_2_0` (z −0.20..0.00) in the same place: bottom face of one and top of the
other coplanar at z=0. **Backface culling** was missing. Now on by default in
both backends (GPU: frontFace CW + CULL_MODE_BACK; `DAO_CULL=0` turns it off): contention
drops from 1600 → 33 pixels and software×Vulkan is at 0.29%.

Global culling **reverted** (the level mixes winding: the floor disappeared). What stayed:
models stacked at the same XY go down 1 mm → contention 1600 → 558 pixels; the remaining pair
is missing (same material, different placements). Culling is now opt-in.

History: confirmed as depth contention (it disappears with
`DAO_VK_NODEPTH=1`). Already done: removal of **21 duplicate placements** (same file +
position + orientation) and optional per-draw depth bias
(`DAO_VK_DEPTHBIAS=1`). Reversed-Z and `GREATER_OR_EQUAL` tie-break were measured and
discarded. Still to do: identify the exact pair of floors (ask the user for coordinates).

## Next Move (previous)

Placing several actors of an area at the same time: read the placed creatures,
resolve `TemplateResRef` → `.utc` → appearance → parts, assemble each body and
draw them with the placement matrices (instancing by repeated mesh,
per-actor culling). The data path already exists (`bind_actors`,
`assemble_body`, `placement_matrix`); what is missing is a `dao-area-view` that joins the three.

Skeleton, skinning and **bind** deformation done and validated. **32-bit**
animation **resolved**: the decoder read the three 10-bit fields bottom-up;
the correct rule (source: ThedasIO, `ani/description.py:decode_quat32`) is to
read them top-down (bits 22/12/2), scale `(field-512)/(sqrt2*511)`,
index in the 2 low bits naming the omitted component (reconstructed positive) and
renormalization. Done in Python and C++. `root`/`neck01` stopped jumping ~180°;
`c_chicken.wkf` renders an intact chicken with a swinging leg; `p.ani`
stays exact; `compare_animation.py` 0 failures; regression in
`test_decode_field_order_high_to_low`. Details in
`docs/native/phase-22-animation.md`.

**64-bit animation also resolved** (humanoids, `kind=4`, 21/21/20 bits, and the
48-bit variant `kind=3`), in Python and C++, with clip parity
(`unsupported_64` = 0) and smooth humanoid pose clips.

Next step: `.cut` structural **ready** (Python+C++, 3,156 checks, 0
divergences, `CURV` curves decoded), `.cub` **ready** (blend tree) and
`.dlg` **ready** (1,754 checks, identical digest) and GUI **inventoried** (68
`.gfx` Scaleform, `CFX`+SWF, 38,459 tags; no indexed `.bik`/audio).
Next: render one frame of `mainmenu.gfx` (shapes/sprites/text/atlas).
Then talk table merge order, base/`_f` choice and container
search order (the last two corroborated statically, see
`docs/reverse-engineering/phase-21-recomp-cross-check.md`).

The open hypotheses — search order inside the package, module activation,
`_ll`/LODs, `AreaGridData` — remain for confirmation by runtime observation.
If code analysis is resumed, the first step is a dump of the decrypted image, not new searches in the on-disk file.

## Relevant Files

- `src/dao_port/content_catalog.py`
- `src/dao_port/resource_inventory.py`
- `src/dao_port/resource_container.py`
- `src/dao_port/resource_index.py`
- `native/CMakeLists.txt`
- `native/include/dao/bytes.hpp`
- `native/include/dao/content/campaign.hpp`
- `native/include/dao/content/catalog.hpp`
- `native/include/dao/content/container.hpp`
- `native/include/dao/content/resource_index.hpp`
- `native/include/dao/content/resource_manager.hpp`
- `native/include/dao/content/talk_table.hpp`
- `native/include/dao/content/talk_table_set.hpp`
- `native/include/dao/gff3/gff3.hpp`
- `native/include/dao/gff4/gff4.hpp`
- `native/include/dao/hash/fnv1a.hpp`
- `native/include/dao/json/writer.hpp`
- `native/include/dao/physics/pose.hpp`
- `native/include/dao/runtime/runtime.hpp`
- `native/include/dao/physics/phy_scene.hpp`
- `native/include/dao/physics/opf_scene.hpp`
- `native/include/dao/xml/xml.hpp`
- `native/include/dao/world/area_layout.hpp`
- `native/include/dao/world/area_objects.hpp`
- `native/include/dao/world/area_templates.hpp`
- `native/include/dao/world/area_scene.hpp`
- `native/include/dao/world/area_collision.hpp`
- `native/include/dao/world/model_collision.hpp`
- `native/include/dao/world/navigation.hpp`
- `native/include/dao/world/room_layout.hpp`
- `native/src/content/campaign.cpp`
- `native/src/content/catalog.cpp`
- `native/src/content/container.cpp`
- `native/src/content/resource_index.cpp`
- `native/src/content/resource_manager.cpp`
- `native/src/content/talk_table.cpp`
- `native/src/content/talk_table_set.cpp`
- `native/src/gff3/gff3.cpp`
- `native/src/gff4/gff4.cpp`
- `native/src/physics/pose.cpp`
- `native/src/runtime/runtime.cpp`
- `native/src/physics/phy_scene.cpp`
- `native/src/physics/opf_scene.cpp`
- `native/src/world/area_layout.cpp`
- `native/src/world/area_objects.cpp`
- `native/src/world/area_templates.cpp`
- `native/src/world/area_scene.cpp`
- `native/src/world/area_collision.cpp`
- `native/src/world/model_collision.cpp`
- `native/src/world/navigation.cpp`
- `native/src/world/room_layout.cpp`
- `native/src/xml/xml.cpp`
- `native/tools/dao-container-scan.cpp`
- `native/tools/dao-gff3-dump.cpp`
- `native/tools/dao-area-scan.cpp`
- `native/tools/dao-gff4-scan.cpp`
- `native/tools/dao-gff4-values.cpp`
- `native/tools/dao-phy-scan.cpp`
- `native/tools/dao-opf-scan.cpp`
- `native/tools/dao-rml-scan.cpp`
- `native/tools/dao-content-catalog.cpp`
- `native/tools/dao-resource-index.cpp`
- `native/tools/dao-area-layout-scan.cpp`
- `native/tools/dao-area-collision-scan.cpp`
- `native/tools/dao-resource-manager.cpp`
- `native/tools/dao-area-scene.cpp`
- `native/tools/dao-area-objects.cpp`
- `native/tools/dao-area-templates.cpp`
- `native/tools/dao-campaign.cpp`
- `native/tools/dao-runtime.cpp`
- `native/tools/dao-talk-table.cpp`
- `native/tools/compare_gff3_hash.py`
- `native/tools/compare_gff4_structure.py`
- `native/tools/compare_gff4_values.py`
- `native/tools/compare_phy_scan.py`
- `native/tools/compare_opf_scan.py`
- `native/tools/compare_rml_scan.py`
- `native/tools/compare_content_catalog.py`
- `native/tools/compare_resource_index.py`
- `native/tools/compare_area_layout_scan.py`
- `native/tools/compare_area_collision_scan.py`
- `native/tools/compare_resource_manager.py`
- `native/tools/compare_area_scene.py`
- `native/tools/compare_area_objects.py`
- `native/tools/compare_area_templates.py`
- `native/tools/compare_campaign.py`
- `native/tools/compare_runtime.py`
- `native/tools/compare_talk_table.py`
- `native/tests/container_tests.cpp`
- `native/tests/gff3_tests.cpp`
- `native/tests/gff4_tests.cpp`
- `native/tests/gff4_values_tests.cpp`
- `native/tests/physics_tests.cpp`
- `native/tests/room_layout_tests.cpp`
- `native/tests/content_index_tests.cpp`
- `native/tests/area_layout_tests.cpp`
- `native/tests/collision_tests.cpp`
- `native/tests/area_scene_tests.cpp`
- `native/tests/area_objects_tests.cpp`
- `native/tests/area_templates_tests.cpp`
- `native/tests/campaign_tests.cpp`
- `native/tests/runtime_tests.cpp`
- `native/tests/talk_table_tests.cpp`
- `native/tests/talk_table_set_tests.cpp`
- `docs/native/phase-1-container-core.md`
- `docs/native/phase-2-gff3-core.md`
- `docs/native/phase-3-gff4-structure.md`
- `docs/native/phase-4-gff4-values.md`
- `docs/native/phase-5-physics.md`
- `docs/native/phase-6-room-layout.md`
- `docs/native/phase-7-resource-index.md`
- `docs/native/phase-8-area-layout-navigation.md`
- `docs/native/phase-9-model-area-collision.md`
- `docs/native/phase-10-area-scene-resource-manager.md`
- `docs/native/phase-11-area-objects.md`
- `docs/native/phase-12-campaign.md`
- `docs/native/phase-13-runtime-shell.md`
- `docs/native/phase-14-talk-table.md`
- `docs/native/phase-15-area-templates.md`
- `docs/native/phase-16-talk-table-set.md`
- `docs/native/phase-17-template-references.md`
- `src/dao_port/gff4.py`
- `src/dao_port/gff3.py`
- `src/dao_port/area_objects.py`
- `src/dao_port/area_templates.py`
- `src/dao_port/module_config.py`
- `src/dao_port/area_resources.py`
- `src/dao_port/area_layout.py`
- `src/dao_port/room_layout.py`
- `src/dao_port/navigation.py`
- `src/dao_port/physics_scene.py`
- `src/dao_port/collision_scene.py`
- `src/dao_port/phy_scene.py`
- `src/dao_port/model_collision.py`
- `src/dao_port/area_collision.py`
- `src/dao_port/area_scene.py`
- `src/dao_port/resource_manager.py`
- `src/dao_port/runtime.py`
- `src/dao_port/talk_table.py`
- `src/dao_port/talk_table_set.py`
- `src/dao_port/index_cache.py`
- `tests/test_content_catalog.py`
- `tests/test_resource_inventory.py`
- `tests/test_resource_container.py`
- `tests/test_resource_index.py`
- `tests/test_gff4.py`
- `tests/test_module_config.py`
- `tests/test_area_resources.py`
- `tests/test_area_layout.py`
- `tests/test_room_layout.py`
- `tests/test_navigation.py`
- `tests/test_physics_scene.py`
- `tests/test_collision_scene.py`
- `tests/test_phy_scene.py`
- `tests/test_model_collision.py`
- `tests/test_area_collision.py`
- `tests/test_area_scene.py`
- `tests/test_resource_manager.py`
- `tests/test_runtime.py`
- `tests/test_index_cache.py`
- `tests/test_gff3.py`
- `tests/test_area_objects.py`
- `tests/test_area_templates.py`
- `tests/test_talk_table.py`
- `tests/test_talk_table_set.py`
- `docs/reverse-engineering/phase-1.md`
- `docs/reverse-engineering/phase-2-launch-and-dlc.md`
- `docs/reverse-engineering/phase-3-content-manager.md`
- `docs/reverse-engineering/phase-4-resource-containers.md`
- `docs/reverse-engineering/phase-5-resource-index.md`
- `docs/reverse-engineering/phase-6-gff-module-config.md`
- `docs/reverse-engineering/phase-7-area-resources.md`
- `docs/reverse-engineering/phase-8-executable-protection.md`
- `docs/reverse-engineering/phase-9-xbox360-recomp.md`
- `PROJECT_STATE.md`

## Important Context

- Player head: `chargenmorphcfg.xml` (`packages/core/data/misc.erf`)
  lists 84 `.mop` in `packages/core/data/chargen.rim` (GFF4 `MOP ` V1.0,
  `23008` name, `23000` meshes, `23001` `t1_skn_*`/`t3_*` textures, `23014`/
  `23015`/`23018` sliders, `23022` three strings). All reference
  `<race><sex>_uhm_basa_0`, `_uem_basa_0`, `_ulm_basa_0`; only the hair varies.
  `apr_base` `10050` = `*_hed_dcp_*` is decapitation, not a living head.
- Container order: layer precedence → `Priority` → **highest patch
  number** → path. 792 names appear in more than one `.erf` patch; 169 of 201
  sampled have different content between oldest and newest.
- `_ll`/`_lowlod` are **not** LOD: 0 `X`/`X_ll` pairs in either direction.

- Analyzed game: `DAOrigins.exe`, SHA-256
  `400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd`.
- Local installation root: set `DAO_ROOT` to your game directory (not committed).
- The observed virtual entry point is `0x00DED2EE`; the PE RVA value is
  `0x009ED2EE`.
- The real catalog contains 19 AddIns, 9 Offers and 19 items with `Enabled=1`.
- The installation contains 10,506 ERF/RIM containers recognized as ERF V2.x:
  10,142 V2.0, 346 V2.2 and 18 V2.1 ASCII.
- Do not assume that strings without direct xrefs are dead; the game uses
  parsers, tables and indirect references.
- Native build: `cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release`,
  `cmake --build native/build`, `ctest --test-dir native/build --output-on-failure`.
- `.are`/`.utp`/`.utc` are **GFF V3.2** (`ARE ` + `V3.2`), with labels by
  name and length-prefixed strings; `.rml` is GFF V4.0 with numeric
  labels.
- Each area's `.are` lives in the module's layout RIM
  (`modules/<module>/data/al_*.rim`), not in the environment RIM.
- Steam's `DAOrigins.exe` has an encrypted `.text` (entropy 7.997 per 64 KB
  block), entry point in `.bind` and intact imports: CEG wrapper. No code
  conclusion should be drawn from searches in the on-disk `.text`.
- Inviolable rule: the installation pointed to by `DAO_ROOT`/`ROOT` is read-only. No tool may create,
  modify, delete, rename or replace files in it.
- The current index is heuristic and must not be confused with the definitive
  order of the original engine.
- The installation has no `override` directory; real patches are in
  `modules/single player/patch`, `packages/core/patch` and
  `packages/core_ep1/patch`.
- Collisions are not only language: 44,184 of the 48,337 names collide with no
  language variation at all, so the override between containers is mandatory.
- The `CIF` is not XML: it is GFF V4.0 type `CIF V0.1`. Strings include the NUL
  terminator in the length; the model removes the NUL, the GFF4 reader preserves the data.
- `CIF` resrefs are at most 16 characters and may differ in case from the
  real name on disk; all content resolution must be case-insensitive per
  component.
- `al_char_stage`, referenced by the `char_stage` debug area, does not exist on
  disk. Debug content may be missing and does not indicate a corrupted installation.
- The environment's main RIM holds the `.rml` of all rooms and some shared
  models; the `_x_y_z.rim` RIMs contain the models exclusive to
  one room. A `.rml` without a room RIM may be correct.
- `gpu.rim` is texture (DDS), not geometry. `.arl` is layout, rooms and navigation;
  `.opf` is PhysX static collision. The three have distinct roles.
- `NAVI` lists can exceed 1.6 million elements; never decode
  the whole `ARL` with `read_gff4`. Use `read_gff4_selected` with `skip`.
- Talk tables are GFF V4.0 `TLK V0.2`: a single field `19001` with a list of
  `STRN` structs (`19002` `uint32` id, `19003` `string` text). The installation
  has 811 `.tlk`, 557,037 entries and 139,131 empty `0xFFFFFFFF` sentinels; the
  only duplicate is that sentinel. The largest file has 194,753 entries, so
  the GFF4 readers accept an explicit `max_elements` (talk table uses 10,000,000)
  without loosening the default 100,000 limit of the other formats.
- Talk table text is preserved as stored (embedded/trailing NULs) and
  the digest uses UTF-8, because there is Russian and Polish text; do not use Latin-1.
- Talk tables are selected by campaign package, module directory
  and enabled Addins, with an exact language suffix. An Addin's `core`
  directory uses `<addin>_c_<language>.tlk`; module/package use `<name>_<language>.tlk`.
  The `_f` variant is sparse, does not exist in English and stays separate from the base; there
  is no language fallback nor automatic `_f` choice.
- Offers have no observed `Enabled` bit in the catalog; their tables only enter
  with an explicit `--offer`. In the campaign's English base set (40 tables,
  237,587 ids) there is no text conflict; repeated ids with diverging text become
  `conflict`, without an assumed winner.
- Of the 5,532 numeric `LocName.string_ref` of the readable templates, 5,521
  resolve in the default set. Ten belong to Offers and one (`458760`,
  `str200ip_sec_spl_fire.utp`) does not exist in any English `.tlk`.
- `Conversation` (UTP) and `DialogResRef` (UTC) point to `.dlg`; `EventScript`
  points to `.ncs`. The association is empirical: 1,497/1,520 dialogue uses,
  129/129 `Conversation` and 916/918 script resrefs match in the index; there is no
  `.nss`-only, so no fallback is attempted. The targets are neither read nor
  executed, and missing ones (`ss_ghoul_*`, `openthedoor`) remain `not_found`.
- RIM/ERF payloads are read only in memory by
  `resource_container.read_entry`, with a size limit; nothing is extracted to
  disk nor decrypted.
- `_ll` references in `.rml` are low-LOD variants without their own resource in
  the installation. Do not treat them as missing base content without evidence from
  the binary.
- `AreaGridData`, `AreaGridHeight`, `AreaGridRoomID` and `AreaGridLink` have one
  entry per cell; `AreaGridLinkID` is empty in the whole installation.
  `den510c` has no pathfind export and must be accepted without navigation.
- The `.opf` has two `uint32` at the start (total size and XML size),
  then the `NxuStream2` document and a binary "cooked" block after
  `</NXUSTREAM2>`. Do not interpret the bytes after the closing tag as XML.
- `AreaGridHeight / 16` is Z in world units. The scale was confirmed
  by comparing the `.opf` Z limits with `min/max(AreaGridHeight)/16` in the 116
  environments with triangle geometry.
- `AreaGridData` only takes 1, 9 and 10 in the whole installation. In `lak100d`, 10 is flat
  floor, 9 appears in sloped bands (walls/slopes/stairs) and 1 in
  flat patches. The exact semantics have not been confirmed in the binary yet.
- `.opf` collision is only the environment's static geometry. The models have `.phy`
  inside the room RIMs; the reader already exists, but it still needs to be integrated into the
  area loader.
- `.phy` is self-contained: `shape.position` already includes the bake compensation.
  Composing `.phy` + `.rml` is equivalent to `globalPose ∘ localPose` of the `.opf`; do not
  add the two transformations again.
- Not every `.phy` has geometry: 4,532 of the 10,838 have shapes. Models without
  collision are a valid case and do not indicate a read failure.
- `.phy` `6240` is not a geometric scale; `6076` is the PhysX build scale.
  Neither should be applied to the vertices.
- PC GFF4 uses platform `PC  `, little-endian and UTF-16LE strings; the
  engine looks fields up by label and uses the default when the field is missing. The
  depth limit is 64, with a real maximum measured of 37 in the model hierarchies.
- PC ERF/RIM V2.0/V2.2 have a UTF-16LE signature and 72/76-byte tables;
  ASCII V2.1 of 44 bytes also appears in the environment RIMs of Addins. The 346
  V2.2 containers have flags `0x21` (encryption `2`) and are DLC content
  unreadable without the key.
- Facts from the Xbox 360 recomp are in
  `docs/reverse-engineering/phase-9-xbox360-recomp.md`; no code from the
  repository was copied. Addresses, XEX/STFS/XMA, Xenos tiling and the Xenia
  renderer do not apply to the PC port.
- Shared models (props, stairs, vegetation) are not in the environment
  directory: they live in `packages/core/data/modelhierarchies.erf`. The
  area collision resolution queries the environment RIMs first and then the
  global index.
- `area_collision` is read-only and does not write the `TriangleSoup`; converting
  the whole `lak100d` area takes ~33 s, almost all of it in the global index.
