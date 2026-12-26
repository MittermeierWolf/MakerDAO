# Phase 47 reverse engineering: new-game intro cutscenes and final actor placement

Read-only extraction from the local Ultimate Edition install and DAODecomp
commit `594ba3be1a8c93af7f4a84696b7559d992bb3d23`. No game data files were
modified or copied into the tree.

## Cut resources in the new-game chain

Extraction command (from the repository root; resource manager opens the
install read-only):

```fish
PYTHONPATH=src .venv/bin/python - <<'PY'
import hashlib
from pathlib import Path
from dao_port.resource_manager import ResourceManager
from dao_port.cutscene import read_cut_bytes
root = Path("/path/to/Dragon Age Ultimate Edition")
rm = ResourceManager(root)
for name in ["game_intro.cut", "bhn100cs_intro.cut", "bhn100cs_intropt01.cut"]:
    r = rm.resolve(name)
    b = rm.read_resolution(r)
    s = read_cut_bytes(b)
    print(name, len(b), hashlib.sha256(b).hexdigest(), r.winner.container,
          s.area, s.stage, s.duration, s.end_script)
    for a in s.actors:
        for t in a.tracks:
            if t.type_id in (23, 42):
                print(" ", a.tag, a.mapping_tag, t.type_id, t.start, t.end,
                      t.movie, t.strref, t.vo_bank, t.no_vo_in_game)
PY
```

Observed facts:

| resource | container | size | SHA-256 | area | duration | end_script |
|---|---|---|---:|---|---|---:|---|
| `game_intro.cut` | `modules/single player/data/designercutscenes.erf` | 4,738 | `91f3859f774c007b0e47eea84adab3fee9f68f58b4a9bb6d66985cd4b8cbf9c2` | empty | 212.96666 | `gen00cs_cutscene_end` |
| `game_intro_localized.cut` | same | 4,766 | `d814d835da5b4fb86d078b852c4605fe32fa68abceeddc74e6399097a8663d67` | empty | 198.0 | `gen00cs_cutscene_end` |
| `bhn100cs_intro.cut` | `modules/single player/data/al_bhn01al_castle_cousland.rim` (3 containers tie, all 130,610 B) | 130,610 | `53b99fcf68f265a7959f178056d6fc852cc38ec9efffe6d8d108d8d3c44ee99b` | `bhn100ar_castle_cousland` | 55.666668 | `gen00cs_cutscene_end` |
| `bhn100cs_intropt01.cut` | `modules/single player/data/designercutscenes.erf` | 975,314 | `67bd46a45667b51dbbe23e5dd9b5ea21c8141904fd2bcf914469b9e375b05cda` | — | — | no action type 42 (PlayMovie) |
| `bhnsplashscreen.cut` | designercutscenes.erf | 6,694 | `e11cddd8caeda89f3c348d96813b269543284d5055cf4e7f5d065ac88ca97673` | — | — | — |

`game_intro.cut` has 3 actors; the MASTER actor's action tracks are:

- type 42 (PlayMovie, GFF4 field label `0x166C` / `CutsceneActionPlayMovie`)
  `movie='game_intro_head'`, start `0.0`, end `1e10` (sentinel = no end);
- type 42 `movie='game_introduction'`, start `21.733333`, end `1e10`;
- twelve type 23 SpeakLine tracks (strrefs 264043, 264044, 377696, 264045,
  377697, 264046, 264047, 264048, 264049, 264050, 377698, 264051), first
  start 20.933333, last end 203.166672, `vo_bank='cutscene_intro'`,
  `no_vo_in_game=0`.

Movie files (read-only `sha256sum`):

- `packages/core/data/movies/game_intro_head.bik`
  `3cf68e0d4f91f586f2ba90dd98cb66b703d3e5d6ff9eda1d3ea77ebfee516704`
  duration 21.733312 s;
- `packages/core/data/movies/game_introduction.bik`
  `72b37506ff3e8f91b946138fabd0e9b7521f94cb22a36803a3101351ce3fce1c`
  duration 186.266480 s;
- `modules/single player/data/movies/hn_intro_pt01.bik`
  `838e07b339b797232406cfcba792a77bec560736e85138ff410af7eeadfc6754`
  duration 27.666672 s.

The human-noble origin cut (`bhn100cs_intro.cut`) has 17 actors and one
PlayMovie action: MASTER `hn_intro_pt01`, start `0.0`, end `1e10`. Its Speak
tracks (all `vo_bank='bhn100dg_introduction'`):

| actor | strref | start | end |
|---|---:|---:|---:|
| MASTER | 51549 | 0.0 | 9.46 |
| MASTER | 51550 | 12.47 | 19.71 |
| MASTER | 51551 | 21.1 | 33.24 |
| `bhn100cr_father` | 138702 | 34.9 | 37.58 |
| `bhn100cr_arl_howe` | 138704 | 37.77 | 47.37 |
| `bhn100cr_father` | 138707 | 47.03 | 55.62 |

The movie plays over the first 27.67 s of the cut; the 3D actors become
visible at 27.67 s while MASTER's third narration line continues until 33.24 s.

Other origin intro cuts extracted for reference:

| resref | container | size | area | duration | PlayMovie |
|---|---|---:|---|---:|---|
| `bhmcs_intro.cut` | designercutscenes.erf | 190,938 | `bhm500ar_tower_harrowing` | 61.166668 | `bhmcs_intro` |
| `bdncs_intro.cut` | designercutscenes.erf | 9,072 | `bdn120ar_royal_palace` | 76.333336 | `bdncs_intro` |
| `bdccs_intro.cut` | designercutscenes.erf | 911,798 | `bdc200ar_slums` | 56.666668 | none |
| `bed100cs_intro.cut` | `al_bed100ar_forest_clearing.rim` | 136,758 | `bed100ar_forest_clearing` | 54.266666 | `dalish_elf_intro` |
| `beccs_intro.cut` | designercutscenes.erf | 6,330 | `bec110ar_players_house` | 43.4 | `cityofelf_intro` |

## Bound actor final placement

`bhn100cs_intro.cut` mapping tags and FinalPos/FinalOri (GFF4 labels
`CutsceneActorMappingTag`, `CutsceneActorFinalPos`, `CutsceneActorFinalOri`):

| mapping tag | actor tag | FinalPos (x,y,z) | FinalOri (x,y,z,w) | ARE spawn position |
|---|---|---|---|---|
| `bhn100cr_father` | `bhn100cr_father` | (-41.2739, -5.6162, 0.4049) | (0, 0, 0.5351, 0.8448) | (-39.43, -4.55, 0.05) |
| `bhn100cr_arl_howe` | `bhn100cr_arl_howe` | (-37.7185, -4.1750, -0.0186) | (0, 0, 0.7042, 0.7100) | (-37.66, -4.17, 0.0) |
| `bhn100cr_howe_guard` | `bhn200cr_cousland_guard` | (-37.1979, -5.2355, 0.0606) | (0, 0, 0.7234, 0.6904) | (-35.19, -1.11, 0.0) |
| `bhn100cr_howe_guard2` | `bhn200cr_cousland_guard` | (-37.3056, -3.5892, 0.0081) | (0, 0, 0.8347, 0.5507) | (-35.56, 0.26, 0.0) |

A fifth mapping (`bhn000ip_door_double`) matches a placeable row; the engine's
cutscene cleanup deliberately leaves placeables alone (see below), so the
viewer applies `--apply-cut-final` only to `creature` rows.

DAODecomp facts (`src/Conversation/Cutscene.cpp`, GFF4 labels at
`include/Gff4/FieldIds.h`; addresses are GOG 1.05.13263.0):

- `Actor::Actor` (0x007DFC60, ~line 5971) reads
  `CutsceneActorFinalPos`/`CutsceneActorFinalOri` into `Actor::finalPos` and
  `Actor::finalOri`.
- The `CutscenePlayer` cleanup at 0x007E10A0 (~lines 6372–6420), for each
  bound `BindRecord` when `!record.putBack && !placeable` and the object's
  current position/facing still equal the recorded initial values, sets:
  `position = stagePosition + Quaternion::RotateVector(stageOrientation, finalPos)` and
  derives facing from `stageOrientation * finalOri` applied to `(0, 1, 0)`,
  zeroes z and normalizes.  If the object moved during the cutscene it stays
  where it was moved; `putBack` bindings restore the recorded position instead.
- `CutscenePlayer::BindObjectToActor` (0x007E30B0, ~line 6728) records the
  object's position/facing/copy; `CutscenePlayer::ReplaceActorModels` at
  0x007E36B0 (~lines 6909–6916) sets `putBack=true` when there is no
  conversation or when `stageAtCurrentLocation` holds for the party leader,
  otherwise `putBack=false`.
- `CVirtualMachineCommands::LOADCUTSCENE` (0x0066D230) calls
  `BindObjectIdToActorByTag(tag, objectId, true)` for the script's
  actor-tag/replacement-object pairs.
- `ActionPlayMovie` (ctor 0x007DCF20, Update 0x007CE740) reads the 0x166C
  string, appends `.bik` when there is no dot, resolves the movie path and
  calls the movie preloader/player.  The `ActionPlayType` dispatch table
  (Cutscene.cpp ~5550) maps type **42** to PlayMovie.
- End scripts of these cuts are `gen00cs_cutscene_end` (the standalone
  `script.ldf` declaration for `LoadCutscene` is action id 647), which reads
  cutscene caller locals (`CUTSCENE_SET_PLOT`, `CUTSCENE_SET_PLOT_FLAG`,
  `CUTSCENE_TALK_SPEAKER`) and can call `SetPlot`.  No trigger script literal
  for `bhn100cs_intro.cut` exists in the .ncs corpus (whole-corpus scan);
  the port therefore drives the human-noble chain from the extracted start
  area table instead of claiming an unverified script caller.

## Port decisions recorded by this extraction

- `game_intro.cut` is followed by the origin cut for each start area whose
  `*cs_intro.cut` resource matches that area (`bhn100`, `bhm500`, `bdn120`,
  `bdc200`); `bed100`/`bec110` differ from the former shell table's Dalish/City
  Elf areas and were left untouched pending an origin-area correction.
- The cut scene movie track is rendered full-screen as an opaque overlay
  while its PlayMovie interval is active and the movie file has not ended;
  a later-starting PlayMovie track supersedes an earlier one (the same movie
  player is reused).  Movie audio is decoded by FFmpeg and queued on the SDL
  audio device; the cut's SpeakLine tracks during a movie still supply
  subtitles but their VO trigger is suppressed to avoid double playback.
- `--apply-cut-final <cut>` applies the stage-transformed FinalPos/FinalOri to
  matching creature rows before the gameplay viewer spawns bodies; the save
  writers sync changed ARE creature rows back into loaded saves.

### Cut clip records, doors, Bryce pose continuity (follow-up 2)

Cutscene playback follows `EC::Cutscene::Actor::Advance`/`ActionPlayAnimation`
and `RemoveAnimationsNotCovering`: a clip record stays in the actor tree after
its Stop (zero-duration base clips hold frame 0 from Start; finite clips hold
the clamped sample at Stop - 0.001) until a later **non-additive** animation
action with `start <= t` and `end > track.end` removes it.  Additive face/look
clips (`.f_*` names or `mh_o.` prefix) never remove records; weight is sampled
at the record's own time and clips with weight <= 0 are dropped
(`src/dao_port/cutscene_playback.py`, `native/src/world/cutscene_playback.cpp`).

- **Double doors (`bhn100cs_intro.cut`):** actor `bhn000ip_door_double`
  (template `PLC_DbFerDrB_01_0`) is a rigid model with 2 sub-meshes, no
  skeleton.  Cub nodes: `prp_door_dbl.opentoclose__2` (0.53 s base, zero
  duration), `proxy_hn_.ddoor__1` (2.0 s, 27.2667–29.2667), then
  `prp_door_dbl.opentoclose__3` (0.53 s, 32.2667–32.8).  The `.ani` rotation
  channel node names match the hierarchy sub-mesh names (`prp_lrgferdbledr...`),
  not skeleton bones.  `dao-area-view` now detects such skeleton-less cut
  actors whose clip channels target sub-meshes, builds a `DoorBody` leaf
  renderer at the cut actor's transform, samples the current clip/time from
  the playback sample, and skips the matching ARE placeable so the static
  closed door is not drawn over it.  Offscreen top-down frames at t=27.8 show
  the two leaves partly swung open; HUD at t=30 shows
  `proxy_hn_.ddoor` @2.00 and the actor at (-14.56,-4.01,0.41).
- **Bryce base pose:** removal of the zero-duration base now happens only
  when a later non-additive clip covers it (at t=45.067 for
  `cs_bryce.hn_intro__2`), so the opening frames use the authored hands-behind-
  back base (`clip=cs_bryce.hn_intro__2@0.00` at t=30 in the HUD) instead of
  ambient idle then a snap.
- **Line-cut FinalPos/FinalOri (`25781_m.cut`):** DAODecomp
  `CutscenePlayer::~CutscenePlayer` (via `CutscenePlayer::Bind`) applies
  `FinalPos`/`FinalOri` through the cut stage placement to bound objects whose
  stage is anchored (`putBack=false` for conversation line cuts).  The viewer
  now applies these in `end_dialogue_cut()` when a line cut is destroyed:
  transforms `FinalPos` by the line stage orientation and offsets by stage
  position, computes orientation as stage orientation * `FinalOri`, writes the
  matching ARE creature rows and body `home_world`, and updates player
  pose/yaw when a `PLAYER` actor was bound.  Verified with the Duncan opening
  talk and 4-creature limit: `dialog cut-final: bhn100cr_father` ->
  (-38.20,-9.01,0.02), `bhn100cr_arl_howe` -> (-37.22,-9.13,0.02), `OWNER` ->
  `bhn100cr_duncan` (-37.91,-8.57,0.02), applied 3 placements (the fourth
  bound guard is present in the full 40-creature pass).  This is the same
  cleanup that runs for every later dialogue line cut, not only the first
  hall cut.

### Cut debug HUD

`dao-area-view --cut-hud` (or `DAO_CUT_HUD=1`, or `H` during playback) draws a
top-left panel through the existing overlay text path: cut filename, current
time / duration, active camera slot/tag and FOV, then one row per cut actor
with slot, tag, pose (`ambient` or pose clip), dominant clip@time/weight,
visibility, area-space position, `map=<mapping_tag>` when different and
`speak=<strref>` when a line is active.  It is drawn in still, sequence and
interactive paths (dialogue line cuts show the line cut name/duration).

### Human Noble opening sequence, 26080 continuation, and player teleport (follow-up 3)

The opening is **not** an origin cut standalone pass and is not split by a
loading screen: `bhn100ar_castle_cousland.ncs` handles
`EVENT_TYPE_AREALOAD_SPECIAL` (40) by logging `AREALOAD_SPECIAL STARTING!`,
checking the once flag `AREA_DO_ONCE_A`, finding
`bhn100cr_father` with `UT_GetNearestObjectByTag` (action 360) and calling
its local `UT_Talk` wrapper (string `utlity_h.UT_Talk`) against that object.
That opens Teyrn Bryce's conversation automatically as the area loads.

Shipped dialogue facts (`bhn100cr_father.dlg`, 231 nodes, roots `0, 18, 19, 38, 61`):

- Root61 has no condition and is the opening conversation. Line61 is an
  `NTRY` OWNER line with empty text and cut resref `bhn100cs_intro`
  (line stage field `bhn100st_intro2`, while the cut's own stage field is
  empty).  Its single reply180 is an empty-text `RPLY` leading to line62.
- Line62 is OWNER text 26080 with cut resref `26080` (stage field
  `bhn100st_intro2`) and sets plot `4B60DEDA4A6F44049ECE62C49C4D1482`
  (`bhn000pt_talked_to`) flag4 = 1 (`BHN_TALKED_TO_FATHER`).
- Line63 onwards keep playing embedded cuts (`bhn100cr_father:line63`,
  `:line64`, etc.) and resref cuts (`26119.cut`, `26098.cut`, ...) with
  branching player replies; root38 requires `BHN_TALKED_TO_FATHER` and
  becomes the later "Shouldn't you be off to your brother" root, so
  root61 does not replay after the opening.
- The `bhn100cr_duncan.dlg` root78 (`25781_m.cut`) is a separate
  conversation; the port queues it after the opening conversation ends to
  keep the existing automatic Duncan introduction in the new-game chain,
  now after both halves of the Human Noble cinematic.

Cut data and engine placement rules:

- `bhn100cs_intro.cut` has an empty `StageResRef`.  DAODecomp
  `GameModeDialog` calls `CutscenePlayer::SetStageByTag(GetLineStageName(line))`,
  but `CutscenePlayer::SetStageByTag` starts with
  `if (g_clientExoApp != 0 && !stageResRef.empty() && tag.size() != 0)`;
  with an empty `stageResRef` it returns without loading a stage, so the
  line's `bhn100st_intro2` field is ignored and the cut's FinalPos values
  are world-space (father `-41.2739,-5.6162,0.4049`, Howe
  `-37.7185,-4.1750,-0.0186`, guards, etc.).  Applying the area stage
  placement to this cut would move the hall cast off-map.
- `26080.cut` is 15.0 s, area `bhn100ar_castle_cousland`, stage
  `bhn100st_intro2.stg`, 9 actors (Howe, OWNER=father, PLAYER, two guards,
  cameras, helpers).  SpeakLine tracks: OWNER 26080 at 0.0–5.70 and Howe
  26081 at 5.74–13.77.  The ARE stage `bhn100st_intro2` is placed at
  `(-37.2, -5.48, 0.02)` with identity orientation; the cut's stage-local
  FinalPos values transform to world positions, e.g. PLAYER local
  `(-0.546,-6.916,0)` -> world `(-37.746,-12.396,0.02)`, OWNER
  `(-0.785,-0.265,0)` -> `(-37.98,-5.74,0.02)`, Howe
  `(-0.753,0.76,0)` -> `(-37.95,-4.72,0.02)`.
- CutscenePlayer cleanup applies each line cut's FinalPos/FinalOri through
  its stage placement when the line cut is destroyed (at the next line or
  conversation close).  In one loaded area this gives line61 cut
  `bhn100cs_intro` -> empty reply180 -> line62 cut `26080` (player appears)
  -> remaining conversation with no loading screen between them.

Player location teleport bug (follow-up 3): `end_dialogue_cut` updated
`player_x/y/z` from the PLAYER actor's FinalPos, but the Jolt walking capsule
(`WalkBody::character`) stayed at its pre-cut position.  On the first movement
tick `character->move()` returned the old capsule position plus the small
step, and the walk branch overwrote `player_x/y/z` with that value — the
observed "cutscene moves me, then I move and snap back".  `dao::physics::Character`
now has `set_position` (Null backend assigns its kinematic position; Jolt
calls `CharacterVirtual::SetPosition` and zeroes linear velocity), and
`end_dialogue_cut` teleports the capsule and settles it before walking resumes.
Verified with simulated input: after the line62 cut placed the player at
`(-37.74,-12.40,0.02)`, pressing W produced `travelled 0.30 m final
(-37.57,-12.15)` instead of snapping back to `(-39.43,-4.55)`.

### Dialogue line cuts, ambient patterns from the ARE object, and skipped lines (follow-up 4)

Moving `bhn100cs_intro.cut` into Teyrn Bryce's conversation exposed three
things that had only worked in the standalone `--cut` pass, plus data the port
had been ignoring:

- **Per-placement ambient animation pattern.** Every creature row in
  `bhn100ar_castle_cousland.are` has its own `VarTable` carrying
  `AMBIENT_SYSTEM_STATE` and `AMBIENT_ANIM_PATTERN`; the shared `.utc`
  templates all leave `AMBIENT_ANIM_PATTERN` at 0. Reading only the template
  made every castle NPC fall into the port's old `cs_crowd` hash fallback:
  Duncan used `cs_crowd.crbck01.ani` (verified in a still render to be arms
  down, and its loop has the foot-shift the user reported as a small step
  back), instead of the placement's pattern 19 `arms_crossed`.
  Placement patterns in this area: Duncan 19, father 34 (`hands_behind_back`),
  Howe 11 (`listener_passive_1`, arms crossed enter/loop), guards 24/28/29
  (`guard_wander_*`, resolved to the `dghandsbehindback` loop), mother 85,
  praying guards 32 (`praying`), servants/scribes/squires 10/13/14/15/52/61/67/99,
  cat 2. Pattern rows resolve through `ambient_anim_patterns.gda` →
  `anim_base.gda` → `humanoid.anb`: pattern 19 value `802.99` floors to 802
  (`type 5 dg_armcr_lp` → `mh.dg_armcr_lp.ani`), which renders as arms folded
  across the chest (verified on Duncan). Pattern 0 now falls back to
  `anim_base` row 1 `pause` (`mh_m.p.ani`), the standing idle, not the
  `cs_crowd` clips.
- **Cut-only actors and static models inside dialogue line cuts.** The
  standalone `--cut` loader spawned synthetic roles (`--cut-role`) and built
  cut-animated rigid models; the dialogue line-cut loader only rebound
  bodies that already existed in the area. In `bhn100cs_intro.cut` (line 61)
  `CamFollowSoldier` and `GatesSoldier` have `CutsceneActorCreatureResRef =
  bhn100cr_guard` and no ARE placement, so with the new path they were not
  drawn and the guards clipped through a closed door. `dao-game` now passes
  `--cut-role CamFollowSoldier=bhn100cr_guard --cut-role
  GatesSoldier=bhn100cr_guard`; the viewer preloads synthetic hidden bodies
  (bound by tag during the line cut, hidden again afterwards) and the
  dialogue loader builds `bhn000ip_door_double` / template
  `PLC_DbFerDrB_01_0` through the same `DoorBody` leaf path while hiding the
  matching ARE door for the line (`dialog cut animated model ... leaves=2
  hidden_doors=1`, `dialog cut: ... actors=17 bound=6` with all 57 area
  creatures loaded).
- **ConversationLineSkip (line field 12214).** `bhn100cr_father` line 62 is
  OWNER 26080 with `26080.cut`, whose SpeakLine tracks already contain
  father 26080 (0.00–5.70) and Howe 26081 (5.74–13.77). Line 63 is Howe
  26081 again with an embedded cut, and its line field 12214 is 1 (`skip`).
  DAODecomp `Conversation::PlayLine` still calls `RunLineAction` for a
  skipped line but does not show it (or play its cut); `OfferReplies` then
  auto-advances through the first empty reply (`Advance(firstEmpty)`).
  `DialogSession::settle` now does the same: line 63's action runs, its
  cut/text are skipped, and the conversation goes directly to line 64
  (26082), removing the repeated Howe 26081 line.
- **Line 78 shoulder pose.** `25781_m.cut` OWNER (Duncan) has pose −1 and a
  body clip `mh.dg_f_5p_ng__1` (walk-in, weight curve 100 from 4.65 to 0 at
  5.07, track end 5.157, cut end 5.25). Its pose −1 base layer is now the
  placement's pattern 19 `mh.dg_armcr_lp` instead of `cs_crowd.crbck01`; the
  t=5.0 render shows Duncan upright with arms crossed (no shoulder slump),
  and line 79 switches to `pose_0` (`mh.po_pose_a.ani`).

### Cut movie vs framebuffer fade, staged cut placement, walk-in talk triggers (follow-up 5)

- **`bhn100cs_intro.cut` starts black:** the cut's MASTER actor carries a
  `da_colorfade` track (type 19) active from 0 s: keys black alpha 1 (0.0–3.2 s)
  and black alpha 1 → alpha 0 with `TimeToFade = 2.0` (3.2–5.2 s). The Bink
  movie `hn_intro_pt01` (27.666 s) starts at cut time 0 and its own first
  frame is already near black, brightening over the first second. DAODecomp
  `IGraphicsInternal.cpp::RenderFrame` when `MoviePlayer->IsPlaying()` renders
  **only the movie** (`DrawMovieFrame`), skipping scene draw and framebuffer
  effects. The viewer drew the movie first and then `draw_cut_fade_overlay`,
  so the cut's black fade covered the movie until 5.2 s. The fade is now drawn
  only when no movie frame was drawn (`cut_movie_drawn` false). Measured on
  the interactive line 61 start: 160×90 frame means 2.4 (t≈0), 35.7 (t≈0.5),
  60.5 (t≈1.0), 60.2 (t≈1.5) instead of remaining ~2 while alpha=1.
- **Staged cut placement when the cut has no area:** `25353_m.cut` (cook
  scene) has `AreaResRef` empty and `StageResRef = bhn100st_cook.stg`. The
  standalone `--cut` path called `stage_world_placement(manager, scene.area,
  scene.stage)` with an empty area and got the identity placement; the
  dialogue path already used `loaded.area.empty() ? area_name : loaded.area`
  and `line.stage_name`. Standalone `--cut` and `--apply-cut-final` now fall
  back to the current `.are` the same way (adding `.are` when missing).
- **Mabari/rat cut starts with the player walking in:** cook dialogue
  `bhn100cr_cook.dlg` line 52 (strref 25353, *"There he is, as brazen as you
  please, licking his chops after helping himself to the roast, no doubt!"*)
  plays `25353_m.cut` (5.5 s, stage `bhn100st_cook`, 8 actors). Its `PLAYER`
  track `mh.dg_f_5p_ng__1` (start −3.15, end 2.62, `play_gad=255`) uses GAD
  root motion to walk from `(-0.71, 0.93)` at t=0 to final `(0.67, -0.04)` by
  ~2.62 s; `gen00fl_dog` (`c_dog.wkf__1`) walks from `(-0.68, 1.93)` to
  `(1.01, 1.02)`. The similar `dog00cr_main.dlg` line 200 / `25693_m.cut`
  (20 s, `CutsceneStage` empty, world coordinates) walks `PLAYER` (final
  `(-66.79, 38.77)` + GAD offset) and `bhn100cr_gilmore` into the pantry by
  ~2 s; its line stage `zz2p_100_dog` is ignored because the cut has no stage
  resref (already the dialogue rule). In the first cut the player and dog are
  the GAD walk-ins; the cook scene is entered by walking into the ARE talk
  trigger `bhn100tr_cook_after_dog` at `(-66.51, 36.24)`.
- **`gen00tr_talk` talk triggers in the interactive host:** the trigger's
  `.utt` (`bhn100tr_cook_after_dog.utt`) names `EventScript gen00tr_talk` and
  carries `TRIG_TALK_SPEAKER=bhn100cr_cook`,
  `TRIG_TALK_ACTIVE_FOR_PLOT=A56E106980F44CBDA8E24F9696EDB6B8`
  (`bhn100pt_cook`), `TRIG_TALK_ACTIVE_FOR_FLAG=6` (`BHN_COOK_RATS_KILLED`),
  `REPEAT=0`, `DIALOG_OVERRIDE=NONE`. When the walking capsule enters a
  `gen00tr_talk` trigger, the viewer now evaluates the merged ARE+.utt
  variables directly: active/inactive plot-flag pairs via `PlotState`, speaker
  tag, dialog override, repeat-once tracking and `SET_PLOT`/`SET_FLAG` pairs;
  it then opens the speaker's conversation with the same `FirstAvailableStart`
  plot-conditioned root selection as right-click talk. Non-talk scripts still
  run through the script VM (`fire_trigger_volume`). `--plot <guid> <flag>`
  sets a persisted plot flag before interactive play (e.g. flag 6 to activate
  the cook-after-rats trigger). Verified: spawning at the trigger with
  `--plot A56E... 6` produced `trigger talk: bhn100tr_cook_after_dog
  speaker=bhn100cr_cook`, opened root 52 (*Cook: There he is...*),
  `dialog cut: bhn100cr_cook line 52 (25353_m.cut)
  stage=bhn100st_cook.stg ... actors=8 bound=3 duration=5.50s`, and
  `cut line OWNER strref=25353`. The stage render shows the kitchen interior
  with the player and cook bodies; that run loaded only 10 area creatures
  (`bound=3`: cook + two servants), so the dog body was not bound there. The
  ARE does place `gen00fl_dog` with mapping tag `gen00fl_dog`.
  `dao-trigger-run` also accepts `--plot GUID FLAG`.

### Opening chain skip handling and loading-time optimizations (follow-up 6)

- **Skipping line cuts no longer splits the Human Noble opening:** while a
  dialogue line cut is running, Esc used to fall through to
  `close_conversation()` and clear `pending_opening_talks`. That closed the
  father conversation on line 61 (`bhn100cs_intro.cut`) or line 62
  (`26080.cut`), so the player-appearance cut (26080) appeared only after
  manually talking to the father and the queued Duncan cut (line 78,
  `25781_m.cut`) never started. Esc on a running line cut now calls
  `skip_dialogue_cut_to_end()` and lets the automatic line chain continue
  (`talk: line cut skipped with Escape`); Space/T does the same for any
  choice count (previously only when `choices > 1`). Esc that closes a
  conversation no longer clears `pending_opening_talks`, so
  `--opening-talk-next` (Duncan) still starts. Verified with Esc at the
  first frame: line 61 skipped, line 62 `26080.cut` played immediately,
  line 89 ended, `opening talk:
  auto-starting bhn100cr_duncan`, line 78 `25781_m.cut`.
- **Container entry-table cache:** `read_entry_bytes` / `read_entry_payload`
  used `read_container(path)` to locate the entry and then `read_entry_bytes`
  called `read_container` again, re-reading and re-decoding the entire entry
  table for every MAO, DDS, mesh or animation lookup. `container.cpp` now
  caches parsed entry tables by path + file size + mtime (mutex-guarded, up to
  256 entries) and reads the stored entry bytes directly from that table.
  Public `read_container` is unchanged; file rewrites invalidate the key.
  `dao-area-view` room-collision `.phy` scenes are cached by model stem
  (`PhySceneCache`) rather than re-parsed for each of 2,640 placements; the
  150 material batches load their MAO/DDS in parallel (up to 8 threads, serial
  under `DAO_AREA_DEBUG` to keep debug output ordered).
  Measurements on `bhn100ar_castle_cousland`: room load 3,269 ms → 683 ms
  (`layout 7`, `phy 18`), material phase ~2.9 s → ~0.6 s, interactive startup
  (limit 4) ~15.3 s → ~2.5 s, (limit 40) ~4.0 s. `DAO_LOAD_TIMING=1` prints
  the room breakdown.
- **Movie-only new-game intro pass skips the area load:** `game_intro.cut` is
  a movie/camera-only cut (no mapped area actors). `dao-game` now invokes that
  standalone pass with `--creatures-only --limit 0`; `dao-area-view` allows an
  empty scene when a cut was requested. Loading-screen time for that pass
  dropped from 3,753 ms to 867 ms. Verified a movie frame still renders
  (`--cut game_intro.cut --cut-time 10 --creatures-only --limit 0 --offscreen`:
  mean 8.97, max 251 on 320x180).
- **Validation (follow-up 6):** build clean, `ctest` 44/44, `pytest` 478
  passed / 17 skipped; exact second-pass args with opening-talk chain reach
  Duncan normally and with Esc line-cut skipping.

## Follow-up: T-pose, dialogue plot actions, Duncan opening talk, Esc skip

### T-pose in the Human Noble real-time cut (`bhn100cs_intro.cut`)

Extracted animation tracks (`dao_port.cutscene` dump, real install):

- `bhn100cr_father` track 2: `cs_bryce.hn_intro__2`, start 0.0, end 0.0,
  speed 1.0; later `cs_bryce.hn_intro__1` 45.0667–49.7667 and blot/
  `cs_soldier.hn_intbry__1` 49.7667–64.5667.
- `bhn100cr_arl_howe` track 2: `cs_allistair.ritual4__3`, start 0.0, end 0.0;
  later `cs_allistair.ritual4__1` 33.8667–44.6333 etc.

DAODecomp `ActionPlayAnimation::Update` seeds the clip into the actor's clip
records at the action's `tLocal=0`; a zero-duration (`Start == Stop`) animation
track is therefore a persistent base clip until a later non-additive action
removes it, not an instant with no clip.  Our playback previously required
`start <= t <= end`, so the base clips disappeared after t=0.001 and the
skeleton fell back to bind/T-pose.  Python `cutscene_playback._actor_clips` and
C++ `world::actor_clips` now treat `track.end == track.start` as active from
`track.start` onward with a free-running local clock; the viewer also seeds a
cut actor's mapped creature ambient idle as `body.clip` when its cut pose is
-1, so gaps never render bind pose.  Verified by offscreen renders at t=30,
40, 50 s and `cut actor bhn100cr_father clips=2/5` (normal arm poses in
rendered frames).

### Script events and cut/area plot flags (phase 58)

- The VM now models module-object locals (`GetModule()` + `GetLocal*`/
  `SetLocal*`, including float locals) and records `BeginConversation` requests.
- `bhn100ar_castle_cousland.ncs`, run for engine order SPECIAL(40) /
  PRELOADEXIT(38) / POSTLOADEXIT(39), logs, sets AREA_DO_ONCE_A/ambient locals
  and on event 38 resolves `bhn100cr_father` via `UT_GetNearestObjectByTag` and
  requests `BeginConversation(PLAYER, bhn100cr_father, "")`.
- Dialogue line/end script actions run through the same VM and share the
  viewer's module locals.  `gen00cs_cutscene_end` runs when a `--cut-once`
  cut leaves, reads `CUTSCENE_SET_PLOT`/`CUTSCENE_SET_PLOT_FLAG`/
  `CUTSCENE_TALK_SPEAKER` from module locals, and `SetPartyPlotFlag` writes
  through `PlotState` into the save writer.
- Verified flag/save round trip: with module locals `CUTSCENE_SET_PLOT =
  4B60DEDA4A6F44049ECE62C49C4D1482`, `CUTSCENE_SET_PLOT_FLAG = 3`, the
  `game_intro.cut` end script wrote plot words `(0,0,0,0) -> (8,0,0,0)` in
  `cut_save.das`; saving again from that loaded save kept `(8,0,0,0)`.
  Details and limits (`--script-var`, array approximation) are in
  `docs/native/phase-58-script-events.md`.
- Phase 59 executes `sp_module_start.ncs` event 19 (module locals
  `CUTSCENE_SET_PLOT=D5301...`, flag 13 `GEN_START_CHARGEN`, plus
  `LoadCutscene("game_intro.cut")`), shares module locals with trigger/placeable
  scripts, and wires Dalish/City origins:
  - `bed100ar_forest_clearing` event 38 -> `BeginConversation(PLAYER,
    bed100cr_tamlen)`; `bed100cr_tamlen.dlg` line 79 embeds `bed100cs_intro.cut`.
  - `bec110ar_players_house` event 40 sets `CUTSCENE_SET_PLOT=55557EE4...` flag 4,
    speaker `bec110cr_shianni`, `LoadCutscene("beccs_intro.cut")`; event 38 ->
    `BeginConversation(PLAYER, bec110cr_shianni)`.
  - `readarray` operand base fixed in both VMs; details in
    `docs/native/phase-59-module-start-and-origins.md`.

### Dialogue line/end plot actions (world state after Duncan)

GFF4 dialog facts (`include/Gff4/FieldIds.h`, DAODecomp
`src/Conversation/CConversation.cpp`):

- Line `Action` slot field 12209 has the same struct layout as `Condition`
  12208: `12300 ConversationPlotGuid`, `12301 ConversationPlotFlag`,
  `12302 ConversationPlotValue` (byte test; 255 == true), `12303
  ConversationScript`, `12304 ConversationScriptParameter`.
- Top-level `ConversationEnd` field 12003 carries the same five fields and is
  executed by `Conversation::~Conversation()` (`0x007F0F50`, ~line 932).
- `Conversation::RunAction` (~line 121) sets the plot flag via the party
  `PlotManager::SetPlotFlag(guid, flag, value != 0, true, ownerId)` and runs a
  script action if present.  `RunLineAction` is called for an entry line in
  `PlayLine` (~line 1355) and for the chosen `RPLY` reply in `TakeReply`
  (~line 1132).

Shipped Human Noble dialogue facts:

- `bhn100cr_father.dlg` root61 line61 has `resref` cut `bhn100cs_intro`;
  line62 text 26568 plays cut `26080.cut` and sets plot GUID
  `4B60DEDA4A6F44049ECE62C49C4D1482` (`bhn000pt_talked_to`) flag 4 = 1
  (`BHN_TALKED_TO_FATHER`).
- `bhn100cr_duncan.dlg` has roots (0, 41, 78); root78 (no condition) plays
  `25781_m.cut`; its final exit reply line249 (`RPLY`, no children) sets the
  same plot GUID flag 3 = 1 (`BHN_TALKED_TO_DUNCAN`); root41 requires that
  flag.
- `bhn100cs_intro.cut` has no script literal caller: it is the cut attached to
  father dialogue line61 (the GUI earlier auto-played the cut directly).  The
  port keeps the new-game auto cut and now auto-opens the Duncan conversation
  (tag `bhn100cr_duncan`) after `--apply-cut-final`, so the dialogue graph
  starts its `25781_m.cut` and its line actions progress plot flags.

### New-game Esc skip

`dao-area-view --cut-once` cuts accept `Esc` as an immediate skip: the pass
prints `cut playback: skipped with Escape`, stops cut audio/movie, exits 0, and
`dao-game` continues to the next intro pass or gameplay.  Verified with
`DAO_SIM_INPUT='5:esc:1,6:esc:0'`: one press exited the cut in 6 frames;
through `dao-game` two presses skipped `game_intro.cut` and `bhn100cs_intro.cut`
and reached the opening talk/logs.
