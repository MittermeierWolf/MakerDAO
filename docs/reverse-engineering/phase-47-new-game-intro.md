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
  `bdc200`); `bed100`/`bec110` differ from the current `kOrigins` Dalish/City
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
