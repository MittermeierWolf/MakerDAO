# Phase 44 — Cutscene playback sampler (`.cut` / `.stg` / `CURV`)

Status: data path complete in Python and C++ (identical digests) and cutscene
frames render through `dao-area-view --cut` (authored camera, cut actors bound
to area creatures by tag, active clips posed). Together with the follow-up
phases below, playback now also covers ambient NPCs, head tracking, color
fades, looping pose clips, static/linked/weapon models and aged morph faces.

## Cutscene playback capabilities (summary through phase 44.20)

- `.cut` / `.stg` / `CURV` / `.cub` sampler with Python↔C++ shared digests;
  authored cameras and FOV, actor transforms/JumpToPlace/JumpToCamera/ground
  snap/camera-rig look-at, visibility, weighted animation layers, loop wrap.
- Actor binding by mapping tag, role templates (`--cut-role`, `--party`,
  `--owner`), `creatureResRef` fallback, static `modelResRef` bodies,
  `ActionLinkToActor` (27) props, `ActionDrawWeapon` (41) equipped weapon
  meshes on `Prop01`/`Prop02`, FaceFX VO lip-sync (`SpeakLine`/`AnimateFace`,
  `.fxa`/`.fxe`), FSB voice audio, subtitles, LookAt type 28 with smoothing
  and eye realignment, category-50 conversation turn offset, `da_colorfade`
  overlay in still and interactive paths, ambient area NPCs with idle
  patterns advancing with the cut.
- Still open: full face shader (age normal map, BSSRDF, facial hair/makeup
  tint masks), `da_dof`/`da_bloom`/`da_motionblur`, cut/placeable scripts
  driving ambients, sound/gore/AutoAdjustHeight actions, sheathed weapons.

## What was added

- `cutscene.py` / `cutscene.hpp|cpp`: complete action-track decoding —
  priority, named frame-buffer params, animation clip/speed/offset/flags,
  active-camera id, jump targets, locstring strref + lipsync/VO bank, sound,
  visibility, head tracking, link/draw-weapon/gore fields, actor origin/final
  transforms and mapping tag; top-level area, stage, FPS, resources, LOD origin.
  Top-level names corrected (`0x1389` = end script, `0x1398` = FPS).
- `stage.py` / `stage.hpp|cpp`: `.stg` (`STG V1.0`) reader — named placements
  and camera rigs, with canonical digest.
- `curve.py` / `curve.hpp|cpp`: `CURV` evaluation — base value, clamping, key
  epsilon, cubic Bezier (bisection, 20 iterations, epsilon 1e-5) in float32,
  linear and step kinds.
- `cutscene_playback.py` / `cutscene_playback.hpp|cpp`: samples at time `t`
  the active camera (events on `0x15ea`), its pose and FOV, every actor's world
  transform (origin + MoveSpline/Rotate, JumpToPlace override, stage transform)
  and active animation clips (clip name, clip time, weight).
- `native/tools/dao-cutplay.cpp`: CLI for one cut at one or more times.
- `native/tools/dao-area-view.cpp`: `--cut <name.cut> --cut-time T` renders one
  cutscene frame offscreen.  It loads the cut + `.stg` (for the stage placement
  and camera rigs), maps cut actors to area creatures by tag (or the suffix
  after `:`), overrides their transforms with the sampled world pose, poses
  them from the active cub node clips (per-channel weighted layers) and uses
  the sampled camera pose/FOV.  Rooms and props default on and the HUD off in
  this mode.  Role actors (`PLAYER`, `HENCHMAN n`, ...) that have no area
  creature are spawned from a template given by `--cut-role <tag|role>=<utc>`
  (repeatable); `--player <utc>` in cut mode is shorthand for
  `PLAYER=<utc>` and does not also draw the walking body.
- `native/tools/compare_cutplay.py`: Python ↔ native parity over cut digest,
  stage digest and playback digests at 5 times per cut.
- Native test `cutscene_playback_tests`; Python tests
  `tests/test_cutscene_playback.py`.

## Commands

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
native/build/dao-cutplay "$ROOT" --cut 113900.cut --time 1.0 --verbose
PYTHONPATH=src .venv/bin/python native/tools/compare_cutplay.py "$ROOT" --limit 60
PYTHONPATH=src .venv/bin/python -m dao_port.cutscene_playback "$ROOT" 113900.cut --time 1.0
```

`dao-cutplay` prints `area`, `stage`, `stage_digest`, `digest` and one
`sample <t> <digest>` line per time; `--verbose` also prints the camera and
each actor's position, orientation and active clips.

Render a cutscene frame (the area is the cut's `EnvArea`; rooms/props default on
in `--cut` mode):

```fish
SDL_VIDEODRIVER=dummy native/build/dao-area-view "$ROOT" \
    --area arl150ar_tavern --cut 113900.cut --cut-time 1.0 \
    --offscreen native/build/scratch/cut_113900_t1.bmp --width 1280 --height 720
# cutscene 113900.cut t=1 area=arl150ar_tavern stage=lloyd_tavern.stg camera=3 fov=28 actors=11
# cut actor arl150cr_lloyd clips=2 pos=9.60547 -7.15611 0.046041
# wrote "native/build/scratch/cut_113900_t1.bmp" (1280x720)
```

Sample times checked in `113900.cut`: t=1.0 uses the `lloyd_pc_mcu` rig (FOV
28) and shows Lloyd's front in a medium close-up; t=2.5 plays the full-body
`mh.dg_tn_180_l_rn_5p` clip; t=3.1 switches to Secondary Camera (`cam_pc` rig,
FOV 25, over-the-shoulder) — with `--cut-role
"PLAYER=player_placeholder_human_m"` it renders the two-shot (Lloyd's back in
the foreground, the player facing camera in the midground); t=4.0 returns to
the wide `cam_flee` curves.  Foreground tavern props still occlude the t=4.0
wide shot; DOF/bloom and pose effects are not applied yet (color fade is, see
below).

```fish
SDL_VIDEODRIVER=dummy native/build/dao-area-view "$ROOT" \
    --area arl150ar_tavern --cut 113900.cut --cut-time 3.1 \
    --cut-role "PLAYER=player_placeholder_human_m" \
    --offscreen native/build/scratch/cut_113900_t31_role.bmp --width 1280 --height 720
# cut role PLAYER template=player_placeholder_human_m
# cut actor arl150cr_lloyd clips=2 pos=9.60547 -7.15611 0.046041
# cut actor PLAYER clips=3 pos=9.5162 -4.79059 0.04604
```

`--cut-frames N --cut-fps F` renders a sequence starting at `--cut-time`
(`t_i = cut_time + i/F`) without rebuilding the scene: each frame re-samples the
cut, moves/re-poses the bound actors (transform + weighted clip layers), follows
the active camera, and writes numbered files next to `--offscreen`
(`stem_0000.bmp`, `stem_0001.bmp`, ...).  Eight 640x360 frames of `113900.cut`
from t=0.5 at 1 fps completed in 1.7 s (`native/build/scratch/seq113900_*.bmp`,
contact sheet `seq113900_sheet.png`); the sequence shows the camera cuts
(3 → 5 → 3) and Lloyd's clip/placement changes, and at t=3.5 the over-the-
shoulder two-shot with the PLAYER role.

Each cut actor's `pose_<N>` cub clip is applied as the base layer (sampled at
`t * pose_speed`, weight 1) before its active action clips blend over it, so
background actors keep their authored idle pose instead of the bind pose; the
`cut actor ... clips=N` log counts the pose layer too.  Verified on
`117920_irving_fade_in.cut` t=2.5 (Jowan/Isolde use `pose_8`/`pose_0`,
`native/build/scratch/pose117920_t25.bmp`).

Pose transitions follow `Actor::UpdatePose`: `previous_pose` plays until
`transition_delay`, then `transition_<prev>_<cur>` (its parsed length)
cross-fades over the previous pose for the first 0.5 s, then `pose_<N>` plays at
`(t - delay - length) * pose_speed`; `transition_delay` (`0x1462`) is parsed and
sampled with `previous_pose`.  Additive `.ani` clips (`AnimationIsAdditive`,
`0xFAB`) are composed after non-additive layers as
`q = slerp(identity, delta, weight) * q` instead of replacing channels; this
fixed the raised "ballet" arm when `mh.po_l_arm_07`/eyelid overlays were treated
as absolute (verified fresh frames: `113900.cut` t=0.2 `fix113900_t02.bmp`, t=1.0
`fix113900_t10.bmp` now show Lloyd with arms down, hands at his apron).

GAD root motion is sampled from the action's flat `gad_positions` /
`gad_rotations` key lists (`0x1520`/`0x1521`) and applied as stage-local offset
+ orientation at category 20 (after placement, before extended/blended GADs),
matching `ApplyGadStep`/`AddExtendedGadAtEnd`/`ApplyExtendedGads`.  Verified on
`113900.cut`: Lloyd's cut actor position moves from base `(9.605,-7.156)` to
`(9.870,-7.381)` at t=2.5 and `(9.871,-9.213)` at t=3.5
(`gad113900_t2.5.bmp` / `gad113900_t3.5.bmp`); the t=3.5 shot now shows the
tavern with Lloyd having walked out of the fixed shot, matching the GAD walk.
`henchmanActor`-only first-rotation and the extended-GAD flag edge cases are
approximations; all sampled cut tracks use `blend_gad == 0`.

Speak lines (`ActionSpeakLine`, 23) are sampled per actor as
`speak_strref`/`speak_lipsync_set`/`speak_vo_bank` while the track is active.
Every cut frame logs `cut line <actor> strref=<n> "<text>"` (text from the
layered `.tlk` tables); with `--cut-subtitles` the active line is drawn in a
bottom-center panel through the HUD text path (real font or 5x7 fallback).
Verified on `113900.cut`: t=1.0 logs and draws
`Get away from me! Get away from me! Ahh! Someone!!` (strref 113900,
`subs113900_t10.bmp`); in the 5-frame sequence t=0.5..4.5
(`subseq113900_0000..0004.bmp`) the subtitle is visible through t=3.5 and gone
at t=4.5 (line ends 4.03).  Lip-sync/VO playback is still open.

`ActionChangeVisibility` events are sampled per actor (`visible`, last event at
or before `t`); the renderer skips invisible cut actors in both still frames
and sequences and logs `visible=0/1` in the `cut actor` line.  Verified on
`107028_kill_zevran.cut`: OWNER at t=1.0 logs `visible=0`, at t=7.8 logs
`visible=1` (`native/build/scratch/vis107028_t1.0.bmp` /
`vis107028_t7.8.bmp`, rendered with `--cut-role OWNER=player_placeholder_human_m`).

`ActionShake` (20) shots are applied at category 50: the parser reads the
shake parameters (`0x15e0`..`0x15e9`) into the cut digest and the sampler
rebuilds the 100 Hz MSVC-rand noise tables (`CutsceneShake_MakeNoise`) scaled
by the track's curves; type 1 post-multiplies the actor's stage-local
orientation, type 2 adds the xyz delta to the stage-local position.  Verified
against the Python oracle across `compare_cutplay.py` 150 cuts × 5 times
(0 mismatches): e.g. `100082.cut` Primary Camera local orientation delta
`(0.0002162, 0.0001442, 0.0002883)` at t=1.0 and
`(-0.0003612, -0.0002406, -0.0004814)` at t=5.0; `100334.cut` noise peak
0.080 rad at t=53.34.  `cameraTurnOffset` (conversation turn offset) is not
part of the cut camera pose and remains unmodeled.

Cut actors are also resolved to creatures without an area tag: after role
overrides, an actor's real `.template` (`0x1452`, when not `tools_null`), the
part after `:` in a `<role>:<template>` tag (e.g. `HENCH:gen00fl_dog`), or the
whole tag is tried as a `.utc` before spawning a cut-only creature.  A
200-cut scan found 253 actors with a real template and 586 whose tag resolves a
`.utc` directly.  Creatures already placed by the area with the matching
tag/suffix are bound instead of duplicated.  Because several cut actors can
share one tag (`100306.cut` has three `urn110cr_chantry_guard`), bindings use
per-tag/suffix occurrence cursors and each body stores its sampled actor index
for sequential frames; the three guards now stand at their own positions
(`-14.687,6.454`, `-21.558,7.211`, `-18.733,0.683`) instead of stacking at the
first one.  `auto100306_t10.bmp` shows the role-placed warden/owner and an
auto-spawned guard in one coherent shot; `auto100082_t15.bmp` logs
`cut auto HENCH:gen00fl_dog template=gen00fl_dog`.

Camera framing uses the engine's own projection conversion confirmed in
`Phase-44` (horizontal FOV → vertical `fov / aspect`, passed to
`PerspectiveFovRH`); 113900.cut t=1 at 1280x720 is re-rendered in
`native/build/scratch/fov113900_t10.bmp` with the corrected FOV (28/1.777 =
15.75° vertical instead of the earlier 16.02° geometric conversion).

`da_colorfade` frames are composited in software over the finished frame
(`out = scene * (1 - alpha) + colour * alpha`) after supersample reduction.
Verified on `117920_irving_fade_in.cut` (t=0 fully black mean 0, t=0.75 half
mean 0.054, t=1.5 full mean 0.107; `native/build/scratch/fade117920_*.bmp`).
`da_dof` and `da_bloom` are parsed in the sample but not rendered yet.

`ActionJumpToCamera` now resolves its rig the way `InitStageCamera` does:
`camera_default` (`0x15c2`) treats the track name as a `.stg` placement and
uses the placement's `11004` `default_camera` rig; `camera_henchman` (`0x15c3`)
takes the default camera of the first `JumpToPlace` place of the henchman actor
(cut top `0x13ba`, matched by tag or the suffix after `:`); otherwise the name
is the `CAMR` tag directly.  A resolved rig supplies pose and FOV; an unresolved
rig keeps the engine action defaults (local position 0, identity orientation,
FOV 60), overriding the `CameraFOV`/MoveSpline/Rotate tracks as category 10
runs after category 0.  `ActionJumpToPlace` now applies its `look_at` place:
the orientation is replaced by the Z-axis yaw toward the look-at place using
`Vector3::ToAngle` (`atan2(-dx, dy)` degrees converted with the engine's
0.017453279 rad/deg constant), then the stage transform.  Placement actions are
taken in track order so the last active `JumpToPlace`/`JumpToCamera` wins, and
unresolved targets use the engine's zero/identity local pose.  1,200 cuts were
scanned for the fields: 1,582 `JumpToCamera` tracks, 392 with `camera_default`
(98 of 99 in a 300-cut sample resolving through the placement); 4 of 921
`JumpToPlace` tracks in a 120-cut sample set `look_at`, all resolving; no
`camera_henchman`/`henchmanTag` use in 1,200 cuts.  Verified on
`100954.cut` t=5 (Primary Camera now on the `cam2_1_2` rig pose
`-2.297,-3.832,1.279`), `115952.cut` t=1 (OWNER `look_at pc` turns from
`(0,-0.4809,0.8767)` to `(0,-0.9704,0.2413)`), and `113410_hannah_bless.cut`
t=1 (`camera=3 fov=25` on the resolved `cam1_2_2` rig, rendered frame
`native/build/scratch/cut113410_t10.bmp`; its `looking_at_type 2` pitch
amendment arrived in phase 44.3).  Python and native sample
digests match on 100954 t=5 (`2f327fddb7e133c2`), 115952 t=1
(`18bcfe70b221b897`), 103021 t=1 (`15dc7c6be13c2340`) and 113410 t=1
(`676cf25e71d98ba7`).

`ActionSnapToWalkmesh` (type 38) and the `JumpToPlace` snap are now driven by a
host ground query (`ground_height(x, y, ceiling)` = highest collision surface
at or below ceiling): the sampler traces `z + 2.0`, retries `z + 100000.0`, and
leaves the pose alone on a miss, matching `Actor::SnapToWalkmesh`.  Category
order is honored: `JumpToPlace` snaps the world pose at category 10 before GAD,
`ActionSnapToWalkmesh` snaps the post-GAD world pose at category 30, and shake
runs in world space at category 50 (stage-local shake deltas are rotated by the
stage orientation).  `dao-cutplay --ground` resolves the cut's area `Layout`
environment, loads world collision and queries it through the new
`dao::world::height_below`; the Python oracle uses `collision_scene.height_at`.
The viewer (`dao-area-view`) re-samples the cut with the area collision soup
after room geometry is assembled, updates live actor worlds and the cut camera,
and passes the same query on each sequence frame.  Measured: `115952.cut`
t=1 (`arl100ar_redcliffe_village`, 198,071 collision triangles) grounds OWNER
from `z=3.0436` to `2.2771` and matches the Python digest; `113900.cut` t=1.5
stays grounded at `0.0460` (tavern collision has only 12 model triangles).
`compare` script check over `113900.cut` and `115952.cut` × 5 times with
`--ground` = 10/10 identical digests; rebuilt `ctest` 40/40.

Camera-rig look-at amendments now run after the stage transform:
`looking_at_type 2` (`ApplyLookAtPitch`) finds the source/target actors by
their `JumpToPlace` places at the `JumpToCamera` track start, shifts by the
ground deltas and source/target appearance heights and pitches around the
camera world X axis; types `1`/`3` (`ApplyLookAtHeight`) add the average of
the primary/secondary places' ground delta (plus `height - 1.75` for type 1)
to camera z.  `sample_playback` takes an optional `actor_height` callback
(default 1.75, the engine `GetHeight` fallback); the viewer fills it from the
template appearance row (`apr_base.gda` fields `10038`/`10039`, male/female,
now exposed by the appearance reader in both languages; the column assignment
is inferred from the values).  120-cut sample of 119 resolved camera rigs:
`looking_at_type` `{0: 67, 1: 16, 2: 15, 3: 21}`.  Measured effect: `115952.cut`
t=1 (type 2, `from pc`, `primary teagan`, Redcliffe ground) moves the camera
from `(247.7907, 291.8536, 4.7086)` to z `3.9990` and tilts the orientation
`(-0.0110,-0.0053,0.4431,0.8964) -> (-0.0216,-0.0106,0.4430,0.8962)`; ground
parity over `113410_hannah_bless.cut` and `115952.cut` × 5 times is 10/10
identical digests (with default heights), and both suites pin synthetic
type-2/type-1/type-3 cases.  `113410_hannah_bless.cut` t=1 rendered at 640x360
with role templates and the new height + ground inputs
(`native/build/scratch/cut113410_t10_after.bmp`) frames the over-the-shoulder
two-shot of OWNER and PLAYER with both actors grounded.

## Phase 44.4 — FaceFX VO lip-sync and interactive cut playback

- **Readers/evaluator.** `native/include/dao/world/facefx.hpp` +
  `native/src/world/facefx.cpp` mirror `src/dao_port/facefx.py`: BIOE 1710
  `.fxa`/`.fxe` decoders, canonical FxActor/FxAnimSet/pose digests, curve
  evaluation (`Hermite` default / linear mode 1), face graph pass
  (`FxCompiledFaceGraph::Update`), bone pose evaluation and conversion
  (z-up cm -> Y-up m, `(w,x,y,z)` -> `(x,z,y,-w)`). `dao-facefx` prints the
  canonical digests, animation table and pose digests at `--time`.
  `native/tools/compare_facefx.py` runs both implementations over the index:
  **32 resource pairs (all readable `.fxa` × 20 sampled `.fxe`), 0 mismatches,
  0 errors**; `tests/test_facefx.py` and `native/tests/facefx_tests.cpp` pin
  smoothstep/linear curves, graph->bone conversion and canonical digests.
- **Track/model data.** `.cut` now also reads `0x15bc` `fa_head_move` and
  `0x15bd` `no_vo_in_game` on the SpeakLine/AnimateFace tracks; `.mmh` field
  `6248` is exposed as `ModelHierarchy.facial_blueprint` in both languages
  (`hf_uhm_basa_0.mmh` -> `humanfemale.fxa`, `hm_...` -> `humanmale.fxa`,
  `ef_...` -> `elffemale.fxa`). These extra fields are not part of the existing
  canonical digests.
- **Viewer face rig.** Each cut role/body whose UHM head names a blueprint binds
  the `.fxa` bones to the skeleton (`bind_face_rig`): BFS from `Neck` (level 0,
  stopping at `headBase`), from `headBase` (level 1, stopping at `mouthBase`),
  from `mouthBase` (level 2); 36 of 38 blueprint bones match the 104-node
  humanoid skeleton. `update_cut_face_pose` picks the latest started
  SpeakLine/AnimateFace on the actor, resolves `<strref>_m` (or `_f` when the
  PLAYER template is female and the voice bank has a `_f.wav` sample),
  evaluates the anim at `t - track.start + start_time` (clamped to
  `anim.end_time`), and applies `rotation = faceRotation * localRotation`,
  `translation += faceTranslation` to bound nodes at levels `>= fa_head_move`.
  `ActionAnimateFace` (44) always uses `_m` and stays silent; `no_vo_in_game`
  lines skip voice and face.
- **Voice playback.** The interactive cut mode (`--cut ... --interactive`;
  `--cut-subtitles` shows the line) opens an SDL 48 kHz stereo S16 audio device
  (`SDL_QueueAudio`), finds the loose `<bank>.fsb` under
  `modules/single player/audio/vo/en-us/vo/` (and addin dirs), reads the sample
  with the native FSB reader and decodes its raw MP3 payload with libavcodec +
  libswresample (`CMAKE` finds FFmpeg via pkg-config; LGPL, viewer only).
  Trigger time is `track.start + max(0, -anim.start_time)` for a facial anim,
  or `track.start` when no face player/anim exists; the clock loops at the cut
  duration, Esc quits. Measured on `113410_hannah_bless.cut`: line text
  `"Blessed art thou..."`, voice `arl110cr_hannah/113410_m` decodes to
  **513,792 stereo frames (10.68 s) at 48 kHz, peak 16947**; interactive 90
  frame headless run (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`) printed
  one line trigger and one voice. `model.py`/`model.cpp` expose the same
  `6248` blueprint field (the Python reader uses `_optional_string`).
- **Visual evidence.** `113410_hannah_bless.cut` rendered with
  `OWNER/PLAYER/HENCHMAN 1=player_placeholder_human_m` at 640x360: static
  t=1 face opens while t=0 is closed, and a 5-frame strip (t=0..2 s, 0.5 s
  step) shows closed -> slightly open -> open -> closing -> closed with no
  deformed geometry. (The role templates are placeholders; the cut's actors
  otherwise use their mapped UHM/`humanmale.fxa`/`humanfemale.fxa` rigs.)
- **Still open:** head tracking (28), `_f` event existence via FEV events
  (currently FSB sample presence), real-time audio/video sync against a
  sound instance's exact playback clock (viewer triggers on the computed
  trigger time, not a polled sound position), and automatic role templates
  from campaign/origin data.

## Phase 44.5 — cut NPC mapping, software hair tint and Vulkan cut frames

- **Cut cast mapping.**
  * `HENCH:`/`HENCHMAN ` actors are now hidden unless `--cut-role` supplies a
    template, matching `Conversation::ResolveObjectTag` / `CutscenePlayer::Bind`
    (see the RE phase-44 section). `113410_hannah_bless.cut` now shows only
    OWNER and PLAYER instead of all ten potential companions.
  * `OWNER` is bound to the nearest active area creature to its sampled world
    position (limit 8 m; printed as `cut map OWNER -> ... (nearest owner X m)`).
    For `113410_hannah_bless.cut` this is `arl110cr_hannah` (0.276 m), replacing
    the placeholder even when `--cut-role OWNER=player_placeholder_*` is still
    passed. `--cut-role OWNER=<real utc>` overrides the auto mapping.
  * Plain mapping tags resolve to the nearest active area creature with that
    tag, and cut-only actors keep the explicit/auto suffix `.utc` fallback
    (`cut_actor_index` uses the sample array position, not the actor id).
  * Probe over 60 cuts with `OWNER`: 50 bind a creature within 8 m; displaced
    stages (`100954.cut` 37.9 m, `115952.cut` 9.8 m) do not bind (no invented
    owner). This is a viewer approximation until conversation context exists;
    **reminder: party selection / active party state** is required to decide
    which `HENCH` companions belong in cutscenes (and to resolve `HENCHMAN n`
    slots automatically). See Open below.
- **Software hair tint fix.** `SoftwareBackend::rasterise_triangle` fell through
  from the luminance-tint branch into the ordinary `texel * tint` branch, which
  overwrote the hair colour with raw packed texels (purple/blue hair). The
  ordinary branch is now the final `else`. New test
  `test_hair_luminance_tint_not_overwritten` in `render_tests.cpp` pins it.
  Measured on the `113410_hannah_bless.cut` frame: 0 blue/purple pixels in
  software and Vulkan (was 8,945 in software), and the side-by-side shows both
  backends agreeing (Hannah's grey hair, player's dark brown hair). Normal area
  renders (walk test) get the same fix.
- **Vulkan cut frames.** The cut camera path left the framing heuristic's
  `distance` at `inf` from cut-role bounds; `near_plane` became `inf`, so
  the projection's z row was NaN. The software rasteriser ignored z, but
  Vulkan clipped the entire frame (a flat clear-colour image). Cut scenes now
  skip the actor/room framing heuristics and force a finite distance before
  near/far. Verified: `dao-area-view ... --cut ... --backend vulkan --offscreen`
  writes a full frame; `--cut-frames 2` writes numbered Vulkan frames;
  `--backend vulkan --interactive` cut playback ran 60 frames headless (dummy
  SDL), triggered the line and decoded voice.
- **Validation:** `compare_cutplay --limit 30` 0 mismatches (sampler digests
  unchanged); `compare_facefx --limit 5` 23 pairs 0 mismatches; `ctest` 41/41;
  `pytest` 451 passed / 17 skipped.
- **Reminder for the future:** when party selection/roster exists, feed the
  active party (the engine's `CCParty::activePartyIds`) to the cut viewer so
  `HENCH` actors resolve by `tagText` and `HENCHMAN n` by slot, and use the
  conversation owner id for `OWNER` instead of the nearest-creature
  approximation.

## Validation

- `dao-cutplay` on `113900.cut`: area `arl150ar_tavern`, stage `lloyd_tavern.stg`,
  stage digest `4bc39c5c0a53398d`, cut digest `7dfa5f4c03a18fb3` (identical in
  Python), t=1 playback sample digest `518d2c122c8fd156`.
- `compare_cutscene.py --limit 120`: 120 checks, 0 mismatches.
- `compare_cutplay.py --limit 150`: 150 cuts × 5 times, 0 mismatches;
  cut digests and `.stg` digests also equal.
- `compare_facefx.py`: 32 pairs (all readable `.fxa` × sampled `.fxe`),
  0 mismatches, 0 errors; native `dao-facefx` golden digests: `humanfemale.fxa`
  `d3753feda0a00433`, `113410_m.fxe` `3a97c96b50b33c00`, pose t=0.3
  `7dc5d47c7ef9967d`, t=1.0 `bb74610d9e6bb26f` (Python identical).
- `ctest`: 41/41 (includes `facefx` and `cutscene_playback`);
  `pytest`: 451 passed, 17 skipped.
- FaceFX render/lip-sync evidence: `native/build/scratch/facefit_face_tile.png`
  (5 frames, 113410 cut, mouth closed/open cycle, no deformation); interactive
  cut mode audio decode `frames=513792 peak=16947`.

## Phase 44.6 — head tracking (`ActionHeadtracking` 28) sampled and applied

- **Sampler:** `ActorSample` gained optional `headtrack` (`target_actor_id`,
  `turn_speed`, `realign_start`, `realign_cont`) in `src/dao_port/cutscene_playback.py`
  and `native/.../cutscene_playback.hpp|cpp`; the cut parser default for speed
  is now the engine's 1.0. Canonical digest encodes active flag + four fields;
  `compare_cutplay --limit 30` is 0 mismatches. Old digest constants in earlier
  sections of this doc are historical (pre-44.6).
- **Viewer:** loads `look_at.gda`/`anim_base.gda` (`packages/core/data/2da.erf`)
  and the base V2.0 `humanoid_overlay.anb` (`packages/core/data/anims.erf`),
  which maps `lookcenter/up/down` to `mh_o.headmid/high/low.ani`
  (head/neck bones) and `lookeyescenter/up/down` to `mh_o.eyemid/high/low.ani`
  (eye bones); the V2.2 addin copies stay opaque. Runs the decompiled `LookAt` /
  `PartLookAtController` smoothing against each actor's crust hook 5 eye
  placement (then hook 6, then 1; `.mmh` field 6235 attached to `Head`) and
  target actor eye, and appends the additive layers to the cut pose. For
  stills and `--cut-frames`, the viewer first replays the cut from t=0 at cut
  fps (1/fps substeps) so the head-tracking state is the engine's at that time;
  interactive playback shares the state and resets it on loop.
- **Observed:** 80-cut / 693 type-28 tracks; Head and Eyes have clips, Body
  has none. `113410_hannah_bless.cut`: OWNER target -1 from 0.697 s, PLAYER
  target OWNER from 0.998 s; rendered Vulkan t=0 vs t=2 shows the player's
  head/neck turning toward Hannah with the torso/shoulders upright (earlier
  using `humanoid_ranged_overlay.anb`'s torso clips rotated the whole torso and
  was corrected). Frames render via `--cut-frames 5 --cut-fps 0.5` and
  interactive Vulkan path unchanged.
- **Tests / validation:** new `test_headtracking_active_window_and_defaults`
  (Python) and `test_headtracking_sample` (native) pin window/flag/default
  handling; `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches. RE facts/addresses in
  `docs/reverse-engineering/phase-44-cutscene-playback.md` (Head tracking
  section).

## Phase 44.7 — ambient area creatures in cut playback

- The cut viewer now keeps ambient `.are` creatures alive during `--cut`
  playback instead of drawing only cut cast actors: area creatures not bound to
  a cut actor (no alias, not in cut tag/suffix table, not a synthetic role
  object) are assembled at their area placements as live bodies using the
  deterministic crowd idle pose (`idle_for(tag)` hash -> `cs_crowd.idle01`,
  `crbck01` or `cridl01` with per-tag phase). Cut actors still follow the stage
  sample and cut layers; the LookAt/final refresh paths skip ambient bodies
  (`cut_actor_index < 0`) so their palette is not replaced by bind pose.
- **Evidence:** `arl110ar_chantry` has 17 `.are` creatures; `113410` binds
  `arl110cr_hannah` to `OWNER` and synthesizes PLAYER, leaving 16 ambient
  creatures; the Vulkan t=2 frame shows an additional Chantry woman behind
  Hannah (and a figure at the right edge), with no duplicate Hannah or broken
  mesh. `area ... creatures 18, tried 18, bound 18`; `npc animation 18 live
  actor(s)`. Interactive cut playback advances ambient idle clips with `dt`.
- **Remaining:** cut-specific scripts and placeable interactions still do not
  drive ambient NPCs; their `AMBIENT_ANIM_PATTERN` is now honoured (phase
  44.8), including the kneeling `praying` loop and `sit_on_ground`.
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches (sampler data unchanged); Vulkan
  `--cut-time 2.0` render `native/build/scratch/ambient_t2.bmp` checked.

## Phase 44.8 — ambient animation patterns honoured

- `dao-area-view` now reads `AMBIENT_ANIM_PATTERN` from each ambient creature's
  `.utc` `VarTable`, parses `ambient_anim_patterns.gda` + `anim_base.gda` and
  maps the first reachable type-5 loop through the base V2.0 `humanoid.anb`
  tree names to a clip (`humanoid.anb` node `ambcrpry_loop` ->
  `mh.am_cr_pry_lp.ani`, `wi_sitground_lp` -> `mh.wi_sit_grnd_lp.ani`). The
  same resolver is used for `--idle`/interactive ambient bodies and for cut
  playback; pattern 0/unresolvable patterns fall back to the `cs_crowd` idle
  hash.
- **Chantry data (`arl110ar_chantry`):** old_f_2/child_f_2/child_m_2 pattern 32
  `praying` -> 650 Enter -> 652 Loop; child_f_1/child_m_1 pattern 23
  `sit_on_ground` -> 921 Loop; old_f_1 pattern 62 has `-1.99` and falls back to
  idle. At `113410` t=2 the background old woman is crouched/kneeling (praying
  pose) instead of standing; no T-pose or deformations.
- **Not interpreted yet:** fractional part of pattern floats (`.01`, `.03`,
  `.99`; negative `-1.99` is a scripted/dynamic pattern).
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; Vulkan frame
  `native/build/scratch/ambient_pray_t2.bmp` checked.

## Phase 44.9 — ambient NPC loops advance with cut playback

- Ambient live bodies now store their initial deterministic phase and
  `dao-area-view` refreshes them with `set_animation_time(ambient_base_time +
  cut_time)` from `refresh_cut_bodies_final`. The cut playback branch in the
  interactive loop `continue`s before the normal `advance_animation(dt)` sweep,
  so without this the ambient crowd stayed frozen on its initial pose while
  cut actors moved. Stills, `--cut-frames` and interactive playback now all
  sample the ambient loop from the cut timeline; wrapping the cut resets
  `cut_play_time` to 0 and thus the ambient phase; normal non-cut interactive
  playback still uses `advance_animation(dt)`.
- **Verified:** `--cut-frames 3 --cut-fps 1 --offscreen .../ambmove.bmp`
  (t=1/2/3) renders with the ambient praying/sitting bodies on their pattern
  loops; `native/build/scratch/ambmove_crops.png` checked. Sampler digests
  unchanged.
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.10 — caller-supplied active party and conversation owner

- Cut cast mapping now accepts `--party` (ordered `activePartyIds` templates:
  slot 0 leader/PLAYER, slots 1.. companions) and `--owner <area tag|utc>`.
  `PLAYER` uses `--player` when given else the slot-0 party template;
  `HENCH:<resname>` scans slots 1.. by template `Tag` (lowercase, resolved
  from the `.utc` `Tag` field; resref fallback), binds an already-placed area
  creature with that tag or spawns the selected template; `HENCHMAN <n>` uses
  slot `n`; absent members stay hidden with `cut hide`. An explicit owner that
  matches an area creature tag binds that object (log `explicit owner`), a
  readable `.utc` spawns the owner template, and an unresolvable value hides
  OWNER with an error; the nearest-area-creature <=8 m fallback remains when
  `--owner` is omitted.
- **Verified:** `113410_hannah_bless.cut` with
  `--party player_placeholder_human_m,gen00fl_alistair,gen00fl_dog --owner
  arl110cr_hannah` logged explicit owner map (0.276 m), bound dog + Alistair
  and hid 8 unselected companions (20 creatures rendered); `400105.cut`
  `--party player_placeholder_human_m,gen00fl_alistair,gen00fl_dog,gen00fl_leliana`
  bound `HENCHMAN 1/2/3` to slots 1/2/3. Still requires actual game state/roster
  data to fill these flags automatically.
- **Validation:** `ctest` 41/41, `pytest` 452 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches (sampler unchanged); viewer renders
  `native/build/scratch/party_test.bmp` and `henchman_test.bmp`.

## Phase 44.11 — category-50 conversation camera turn offset handoff

- The Python and native playback samplers gained an optional
  `conversation_turn_offset` input (degrees, default zero) and a
  `conversation_camera_turn_offset` output, encoded in the shared canonical
  digest after `camera_fov`. The active camera actor applies
  `(1 - t/3) * input` to its orientation while `t <= 3.0` at the category-50
  boundary, then active `ActionShake` type-1 deltas on that camera actor are
  added to the handoff offset. Tests
  `test_conversation_camera_turn_offset_scales_and_hands_off` (Python) and
  `test_conversation_camera_turn_offset_handoff` (native) pin the scaling,
  orientation, cutoff and zero-after-3 s behavior.
- Viewer/tool: `dao-area-view` and `dao-cutplay` accept
  `--conversation-turn-offset x,y,z`; `dao-cutplay --verbose` prints
  `turnOffset`. Defaults are zero so existing renders/frames are unchanged;
  the full conversation runtime that feeds the previous offset and consumes
  the handoff is still future.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; `dao-area-view` with
  `--conversation-turn-offset 30,10,0` rendered `native/build/scratch/turn_test.bmp`.
- **Open:** `da_dof`/`da_bloom` lack a decompiled renderer implementation (only
  `.ffx.xml`/`.fxo` assets in the install); `realignStart`/`realignCont`, real
  party/game-state auto-feed, and script-driven ambient behaviour remain.

## Phase 44.12 — realignStart/realignCont eye-orientation realignment

- Viewer LookAt now implements `Actor::RealignOrientation` and the
  `ActionHeadtracking` realign flags: `.mmh` hook local rotation field 6048 is
  parsed alongside translation 6047; per-frame `eye_hook_model_rotation` is
  built from the posed parent rotation; per-LookAt `eye_offset_rotation`, the
  category-20 realign boundary (including t=0 and active `realignCont`), 10°
  tolerance gate, sticky `realignForced`, and `realignStart` at action start
  are applied. The eye orientation passed to target recomputation is
  `actorOrientation * eyeOffsetRotation`. `DAO_LOOKAT_DEBUG` reports the
  realign state/offset.
- **Verified:** `113410_hannah_bless.cut` t=2 offset for PLAYER is
  `(-0.0095, 0.0179, 0.0107, 0.9997)` (~1.1°) with normal frames;
  `400668_friend_leaves.cut` flags `start=1 cont=1` for PLAYER/OWNER/Nida
  friend updated each frame and rendered normally; Vulkan still
  `native/build/scratch/realign_vk.bmp` succeeds. `--party` with no value now
  prints the active-party syntax error.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.13 — realign flag lifetime and walkmesh trace mask

- **Correction:** `Actor::Advance` clears `realignWanted`,
  `realignSkipsToleranceTest`, and `realignForced` at the start of each frame.
  `dao-area-view` now resets them per simulated frame: the initial t=0 update
  and `realignStart` first-frame update happen once, `realignCont` re-arms
  each active frame, and flags without cont no longer stay sticky. Verified on
  `113410` (PLAYER t=2 offset remains `(-0.0209, 0.0147, 0.0045, 0.9997)`) and
  `400668` (active `realignStart+realignCont` updates each frame).
- **Walkmesh trace filter:** `append_phy_soup` now uses the engine's
  `TraceGroundHeight` query mask `0x24` and skips collision-mask bit
  `0x01000000` (`GetFlagByte(...) & 1`), matching `RaycastAllRay`.
  Measured 504 `.phy` shapes: `0x82002020` ×278 accepted, `0x80010000` ×168
  previously wrongly accepted now excluded, `0x81000002` ×47 high-flag
  character shapes excluded, `0x80000100` ×11 excluded. `.opf` static-scene
  soup remains unfiltered (XML group not mapped).
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; software/Vulkan frames
  `native/build/scratch/groundfix.bmp`, `groundfix2.bmp`, `realign_vk.bmp`.

## Phase 44.30 — exact room membership and light falloff from decomp/shaders

- Collision soup triangles carry ARL `EnvRoomID`; `.phy` box shapes are
  tessellated; `CollisionSoup::room_at` mirrors `IAreaLayout::RoomAt` (raycast
  down from `z+2`, mask 0x20, first valid room id). Actor lighting picks the
  light set for that room (Castle Cousland player now room 4).
- Point-light attenuation replaced by the exact `ch1.psh`/`face0.psh` formula
  `cos²(pi/2 * saturate(distance/reach))` in software and Vulkan.
- Moving actors no longer receive `_ll` `nalt` ambient (`ChooseForMoving`
  passes `chooseAmbient=false`; global ambient is 0 at normal detail).
- **Verified:** `DAO_LIGHT_DEBUG` reports `hrt201d_4.rml` and `ambient=0.000`;
  shaders disassembled with `D3DDisassemble`; `ctest` 41/41, `pytest` 457
  passed / 17 skipped, `compare_cutplay --limit 30` 0 mismatches. Specular and
  `levelStatic` prop lighting remain pending.

## Phase 44.29 — room character lights for actors

- Parse room `_lc.mmh` static point lights (`nplt`, affectDomain 1) and
  `_ll.mmh` `nalt` ambient into per-room sets; apply the nearest room set to
  walk-mode `PlayerBody` and cut/ambient `ActorBody` draws in world space.
- Renderer: `DrawItem.world`/`world_lit`/`WorldLighting`; software per-vertex
  lighting in `render.cpp`; Vulkan per-draw uniform block and vertex-shader
  lighting in `dao_simple.vert`, `out_light` changed to RGB in both shaders;
  `kUniformSlotSize` 256→512.
- **Verified:** `DAO_LIGHT_DEBUG` for `bhn100ar_castle_cousland` selects room
  `hrt201d_8` (`Char_sun1` cool + `Char_bounce1` warm + `Char_ambient1`, reach
  600, ambient 0.225); software and Vulkan frames render without errors;
  `113410_hannah_bless.cut` t=5 (`hannah_lit2.bmp`) shows warm/cool directional
  shading on faces and clothing instead of the flat headlight.
- **Pending:** exact shader falloff formula calibration, exact room-grid
  membership, and applying `_ll` level lights to props.

## Phase 44.28 — `.mop` presets and default origin player

- Parse character-creator `.mop` morphs in `read_head_morph` (`0x59e6`
  scalar overrides, `0x59e7` vec4 overrides, `0x59ee` texture overrides,
  defaults from `face.mat.xml`); flatten scalar index semantics for
  `g_vFacialHairWeights` (2x4), `mml_fAgeBlendWeight` (6x4) and
  `mml_vTintMaskColours` (10x4).
- `dao-area-view --player-morph <mop|mor>` overrides the player head recipe;
  `dao-game` origins pass `HM_CPS_P01.mop` / `EM_CPS_P01.mop` /
  `DM_CPS_P01.mop` (first presets in `chargenmorphcfg.xml`).
- **Verified:** `DAO_MORPH_DEBUG` for `HM_CPS_P01.mop`: face
  `uh_hed_dwfa_0d`, age `uh_hed_elfa_0d` w=0.72, hair colour
  `(0.16,0.06,0.04)`, brow `(0,0,1,0)`, beard `(0,0.72,0,0.57)`; baked face
  texture shows dark brows, clean upper lip, chin patch and cheek/jaw
  stubble, matching the original Human Noble screenshot. `.mop` hair preset
  render sheet `preset_sheet.jpg` identifies P01 as the original swept dark
  hair. `ctest` 41/41, `pytest` 457 passed / 17 skipped, `compare_cutplay
  --limit 30` 0 mismatches.

## Phase 44.27 — walk-mode player face pipeline

- Extracted the `.mor` face layers into shared helpers (`FaceShadeInputs`,
  `bake_morph_face_texture`, `apply_morph_face_normal_map`,
  `is_face_material_name`) and wired `build_player_body` (the `dao-game`
  `--player` walking body path) to them: age diffuse, tint-mask palette,
  brow/beard mask with row-120 split, and DXT5nm normal-map vertex shading.
  Baked textures are owned by `PlayerBody::morph_textures`; palette-baked
  faces skip the clothing alpha skin mask.
- Verified `bhn100ar_castle_cousland --player player_placeholder_human_m`:
  `player face uh_hed_masa palette=1 hair=1`, eyebrows visible in
  `walk_player_brows2.bmp` (walk-mode player previously blank in
  `nobrow.jpg`). `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.26 — fix `.dds` suffix double-append for morph textures

- `dds_name` compared the last four characters with `"dds"` instead of
  `".dds"`, turning `uh_hed_stb_0t.dds` into `uh_hed_stb_0t.dds.dds`; the
  stubble/brow overlay never loaded (and material-bound normal maps with
  `.dds` were skipped). Fixed the suffix check; `DAO_MORPH_DEBUG` now reports
  `face hair ... loaded=1 512x512` and the face texture gets the brow/beard
  channel overlay. Row split (`sy<=120` brows, `>120` beard) kept.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.25 — skin tint mask alpha and brow/beard region split

- `DrawItem.tint_mask` samples the **alpha** channel (exposed-skin weight),
  matching `Character.mat` masks (`pf_rob_mora_0t` RGB=0, alpha=skin;
  `pf_cth_coma_0t` RGB=dye panels); updates software `render.cpp` and Vulkan
  `dao_simple.frag`. Fixes pale exposed-skin bodies vs tinted face/neck on
  Morrigan and other NPCs.
- Split `uh_hed_stb_0t` at row 120: rows <=120 drive the brow weight vector,
  rows >120 the beard/stubble weight vector, so brow weights do not paint the
  lower-channel beard region (Morrigan's G-channel soul-patch ghost hair).
- **Verified:** `113410` at 5 s with Morrigan in the party
  (`morrigan_fix2.bmp`): face/neck and chest/arm skin match; parsed hair
  debug prints `brow=(0,0.68,0,0)` for Morrigan. `ctest` 41/41, `pytest` 457
  passed / 17 skipped, `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.24 — face normal maps (DXT5nm decode, vertex-normal shading)

- Unpack DAO PC DXT5nm normal maps (`X` in alpha, `Y` in RGB grayscale, `Z`
  reconstructed) to RGB; blend `.mor` age normal maps in vector space by
  `face_age_weight`; perturb face-batch vertex normals from per-vertex
  tangents (triangle position/UV tangents orthogonalized against the vertex
  normal) and sample the normal map at each UV.
- Verified 113410 at t=5: wrong RGB decode made Hannah's profile dark/mottled
  (`hannah_normals.bmp`); corrected DXT5nm decode yields natural shading
  (`hannah_normals2.bmp`). Per-vertex only; per-pixel normal mapping,
  brow/stubble normal maps, specular/BSSRDF remain open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.23 — eyebrows and facial hair/stubble

- Parse `.mor` FaceM1 `g_vFacialHairWeights` (2 vectors: brow and
  beard/stubble channel weights) and `g_vFacialHairColour`; `ActorBody::
  finalize` bakes the `uh_hed_stb_0t` RGBA mask channel mix into the face
  diffuse after the age/palette passes, linear blend toward the hair colour.
- Verified 113410 at t=5 (`hannah_hair.bmp`): eyebrows visible on men/Hannah,
  no white/inverted masks, `DAO_MORPH_DEBUG` logs `hair=1`. Brow/stubble
  normal maps and strand shading still open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.22 — face tint-mask palette (skin/lips/eye shadow/blush)

- `read_head_morph` parses `FaceM1` `mml_vTintMaskColours` (10 `Vector4f`);
  `ActorBody::finalize` bakes the per-channel mask palette into the face
  diffuse for `_hed` materials (R lips, G eye shadow, B blush, A skin using
  `uh_hed_maka_0t` weights and `.mor` diffuse opacities/colours) and disables
  the clothing-style red-channel tint-mask path for that face so the global
  skin tint is not double-applied.
- Verified 113410 at t=5 (`hannah_palette.bmp`): no neon colours/artifacts,
  `palette=1` in `DAO_MORPH_DEBUG`; specular palette pairs and
  facial-hair/age-normal/BSSRDF effects remain open.
- **Validation:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.21 — floor payload resolution, creature heads, aged morph faces

- **Readable payloads first:** C++ `ResourceManager::read_resolution` uses
  `read_entry_payload` (inflates zlib) and both Python/C++ `candidate_order`
  rank non-V2.2 containers ahead of opaque V2.2 copies. Fixes `ltl400d`
  Kal'Hirol smith floor: room models 540 → 2,752 (unique 108 → 172), `rooms
  17 ... missing 742` vs 2,954 before, `floor_fixed.bmp` continuous.
- **Pre-baked creature heads:** `apr_base` `Head` `HED_DHLa` now resolves to
  `cn_hed_dhla_0.mmh` (`HED_DCPa` remains the human decapitation stump);
  `418933` hurlocks log `cn_hed_dhla_0.mmh`, `heads_fixed.bmp` shows heads.
- **Morph face material maps:** `read_head_morph` parses `FaceM1` (23002,
  0x59dc texture overrides, 0x59dd vector params) and `ActorBody::finalize`
  blends `mml_tDiffuse` + `mml_tAgeDiffuseMap` by the clamped sum of
  `mml_fAgeBlendWeight` components into a per-body texture. Hannah:
  `elfa_0d` base + `olda_0d` age, weight sum 1.14 → 1.0; user confirmed
  older; `hannah_aged_hd.bmp`. Age normal map / BSSRDF / facial hair /
  makeup tint-mask effects remain open.
- **Verified:** `ctest` 41/41, `pytest` 457 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches; frames
  `native/build/scratch/floor_fixed.bmp`, `heads_fixed.bmp`,
  `hannah_aged_hd.bmp`.

## Phase 44.20 — equipped cut weapons (`ActionDrawWeapon` 41)

- Parse primary-war-set `Equip_ItemList` entries (slots 3/4; skip `SetNumber`
  1), resolve item `.uti` `ModelVariation` via item-tag variation tables to
  `w_<slot>_<code><suffix>_0.mmh`, build static `ActorBody`s attached to
  parent `Prop01` (main) / `Prop02` (offhand/shield) with
  `parent.world * cut_node_world(node)`.
- Visibility follows the latest type-41 `ActionDrawWeapon` track with
  `start <= t` (`draw_weapon_main`/`draw_weapon_off`); absent/false tracks
  stay hidden (sheathed placement not implemented; baseitems column-hash node
  mapping not parsed, uses weaponparts right/left hand).
- **Verified:** `418933.cut` at t=0.5 logs 11 weapon bodies (hurlock
  longswords `w_lsw_dssa_0`, maces `w_mce_dsmca_0`, axe `w_axe_ax01a_0`,
  longbow `w_lbw_dslba_0`, shield `w_shd_dsla_0`) attached with `visible=1`
  at hand transforms (`DAO_CUT_DEBUG=1` `cut weapon attach ...`);
  frame `native/build/scratch/weapons_cut.bmp`.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.19 — `ActionLinkToActor` (27) for static cut models

- Loaded `weaponparts.gda` (row id → node code column `0x90028895`;
  right hand = `Prop01`, left hand = `Prop02`) and kept the driven actor's
  model-space skeleton node world matrices (`ActorBody::cut_node_worlds`,
  filled from `node_world_poses` in `apply_cut_layers`/`advance_animation`).
- Static `modelResRef` cut bodies now read active type-27 tracks at the sample
  time and, when the target actor body has the node, draw at
  `parent.world * node_world` with the parent's visibility.
- **Verified:** `418933.cut` `plc_arrow_01` (two type-27 tracks) follows
  `hurlock_lbow_axe` actor id 20 at t=0.1 and `hurlock_mace_dead2` actor id 26
  at t=0.4; `DAO_CUT_DEBUG=1` logs `cut link plc_arrow_01 -> actor ... node
  Prop01`; frames `native/build/scratch/arrow_link_0.1.bmp` / `_0.4.bmp`.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.18 — cub playback flags, looping cut pose clips

- Parsed `.cub` node `0xfbb` as `playback_flags` (bit 0 = NoLoop) alongside the
  legacy `links` tuple (same values; canonical digests unchanged), matching
  GFF4 `AnimationTreeNodeFlags` and `ModelAnimationTree::IsLooping`.
- `apply_cut_body_layers` now wraps clip sample time modulo clip length when
  the cub node loops (`(playback_flags & 1) == 0`) and clamps NoLoop nodes.
  This fixes `113410_hannah_bless.cut`: OWNER `pose_27`/`mh.dg_bless_lp.ani`
  (4.1 s at `pose_speed=1.44747`, period 2.83 s) previously froze the body
  after 2.83 s while head LookAt/eyejitter kept moving. Verified frames
  `native/build/scratch/hannah_loop_2.6.bmp`, `_3.0.bmp`, `_5.0.bmp`: Hannah
  cycles back from raised open hand to lowered arms and keeps moving at 5 s.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.17 — static `modelResRef` cut actors

- After mapping/role binding and before the creature fallback, a cut actor
  with a non-empty `modelResRef` (`0x1452`, excluding `tools_null`) whose
  `.mmh`/`.msh` resolves is built as a static `ActorBody` (model geometry
  appended at identity, optional skeleton parsed so cut type-4 clips can pose
  it, cut actor index/tag recorded). This renders doors/props/arrows as cut
  actors instead of hiding them.
- **Verified:** `418933.cut` (`ltl400ar_kal_hirol_smith`) now logs
  `cut model genip_door_dwn_lrg_r template=PLC_DoorLgDwf_01_0` and
  `cut model plc_arrow_01 template=plc_arrow_01`; frame
  `native/build/scratch/models_cut.bmp` renders the interior scene. VFX
  templates (`fxa_bloodslice_c`, `fxm_bld_splatter_p`, `fxa_bloodmid_c`) have
  zero submeshes / zero mesh chunks and remain without drawable geometry.
- **Validation:** `ctest` 41/41, `pytest` 455 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.16 — `OrientationFollowsCurve` (39) and `Curve::SlopeAt`

- Implemented `curve_slope_at` Python/native from DAODecomp
  `Curve::SlopeAt` (0x007D2760) and `Bezier::DerivativeAt` (0x007CCF90):
  linear, Bezier (same control/segment formula as the engine), step 0.
- `ActionMoveSpline` (17) now records `travelSlope` from curves 0..2; active
  `ActionOrientationFollowsCurve` (39, category 13) overrides stage-local
  orientation with `yaw_pitch_roll(ToAngle(travelSlope), 0, 0)` before GAD
  animation (20) is applied. Python and native stay in lockstep; digest format
  unchanged, actor orientation values change where type 39 is active.
- **Verified:** unit tests `test_curve_slope_linear_step_and_bezier` /
  `test_orientation_follows_move_spline_travel_slope` and native
  `test_orientation_follows_curve`; `compare_cutplay --limit 150` 150 checked,
  0 mismatches; `ctest` 41/41; `pytest` 455 passed / 17 skipped.

## Phase 44.15 — cut-only `creatureResRef` fallback

- Cut actors with no area mapping/role/template now fall back to the `.utc`
  named by `CutActor.creature` (`0x1458`, `CutsceneActorCreatureResRef`),
  matching `Actor::Bind`: after mapped object → `modelResRef` model node →
  `creatureResRef` assembled creature. Corrected the docs: `0x1452` is a
  model resref, not a `.utc`.
- **Verified:** `418933.cut` (`ltl400ar_kal_hirol_smith`) now spawns the
  previously invisible dead hurlocks (`hurlock_lsword_dead` →
  template `hurlock_lsword`, `hurlock_mace_dead` → `hurlock_mace`, etc.) in
  addition to tag-matched hurlocks; frame `native/build/scratch/creatures_cut.bmp`.
- **Remaining:** static `modelResRef` cut actors (VFX/props/doors such as
  `fxa_bloodslice_c`, `plc_arrow_01`, `PLC_DoorLgDwf_01_0`) need the model-node
  path; weapons attached by `ActionDrawWeapon` also remain unrendered.
- **Validation:** `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Phase 44.14 — interactive `da_colorfade` overlay

- Interactive cut playback now draws the sampled `da_colorfade` colour as a
  fullscreen blended quad through the backend (`draw_cut_fade_overlay`), so
  both the SDL software path and the Vulkan presenting path carry the fade
  (the presenting path never returns resolved pixels). Still/offscreen frames
  retain the exact surface blend.
- **Verified:** `404587.cut` at t=9.4 (fade track 8.13 s, 1.89 s to black)
  produced a black interactive frame `native/build/scratch/fade_inter.bmp`;
  sampler digest unchanged. `ctest` 41/41, `pytest` 453 passed / 17 skipped,
  `compare_cutplay --limit 30` 0 mismatches.

## Open

- Camera-rig look-at amendments (`looking_at_type` 1/2/3:
  `ApplyLookAtPitch`/`ApplyLookAtHeight`) are implemented; the
  `apr_base.gda` height column assignment is inferred and cut actors without a
  template fall back to 1.75 m.
- Auto-pick party/henchman templates for role actors from campaign/origin data
  (today the caller supplies `--cut-role`/`--player` templates).
- Apply `da_dof`/`da_bloom` effects as sampled/rendered actions (head tracking
  (28) is implemented in phase 44.6; only its `realignStart`/`realignCont`
  actor orientation realignment and absent-eye-hook fallback remain
  approximated).
- Voice/lip-sync (FaceFX + FSB MP3 decode + subtitles) is implemented in the
  viewer (phase 44.4); remaining: FEV event-existence for the rare `_f`
  suffix, and using the real sound-instance clock for audio/face sync.
- Settle action category ordering for overlapping actions; `cameraTurnOffset`
  from camera shake (`shake_type 1` adds its delta to the conversation turn
  offset, which is not sampled).

## Phase 44.31 — walk dialogue plays the line's cut scene

- `dao-area-view --interactive` walk mode now uses the dialogue line's attached
  cut scene instead of only the 2D text overlay. On T / Space / a numbered
  reply, the viewer:
  - decodes the line's embedded `CUT ` struct (`parse_cut_structure`) or its
    `CUTR` resref (`<name>.cut`, V2.2 still skipped);
  - resolves the stage from field 12100 through the current ARE `StageList`
    (and handles `ConversationStageAtCurrentLocation` per `SetStageByTag`);
    skips a named line cut whose stage is not placed in the current area;
  - loads the `.stg` and the line blend tree (`.dlb` or `.cub`, `ANBT`), applies
    authored cameras/poses/FaceFX/lookat/voice using the existing cut playback
    lambdas, binds `OWNER`/`PLAYER`/area actors to existing live bodies
    (a hidden synthetic `PLAYER` ActorBody is built from `--player` in
    interactive walk so the controlled `PlayerBody` is not duplicated), and
    hides the controlled player body while the cut runs;
  - ends at `CutsceneRunTime` (e.g. `bhn100cr_father` line 0 2.78 s,
    `bhn100cr_arlhowe` line 0 0.93 s), returning to the walk camera with the
    dialogue overlay still on the line; Space/T during a cut skips the cut and
    advances to the next line (starting its cut if it has one), digits choose a
    reply and Esc closes the conversation.
- Cut actors use the room's `_lc` figure lights when present, otherwise the
  room's `_ll` affectDomain!=1 levelStatic lights + `_ll` `nalt` ambient
  (rooms such as `hrt201n_12709` have no `_lc`; `_ll` has three domain-2 lights
  and ambient, making the bhn200 father/mother cut scene visible instead of
  black). Walking actors keep `ChooseForMoving` figure lights and ambient 0.
- Dialog parser contract extended (Python + both native parsers) with
  `cut_kind`, `cut_resref`, `stage_name`, `stage_at_current_location`; the
  dialog canonical token includes those fields.
- **Verified:** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` 200 checked / 0 mismatches;
  `compare_cutplay --limit 30` 30 checked / 0 mismatches. Headless walk runs:
  - `bhn200ar_castle_after_siege --at -68.847 47.176 3.0` T → father line 0
    cut `bhn200st_father_1.stg`, `.dlb` poses, duration 2.78 s, bound 3, voice
    `bhn100cr_father/26155_m`; auto-end then T → line 1 cut 6.65 s
    (`native/build/scratch/dialogue_cut_pose.bmp`,
    `native/build/scratch/dialogue_advance.bmp`);
  - `bhn100ar_castle_cousland --at -37.66 -4.17 0` T → Arl Howe line 0 cut
    `bhn100cr_arlhowe.stg`, duration 0.93 s
    (`native/build/scratch/howe_cut2.bmp`).
- **Remaining:** condition/script-aware conversation roots (Castle Cousland's
  father line 0 is the after-siege cut and is skipped there); lighting probe /
  render-flag confirmation for cut actors; full visual review of every origin
  area's dialogue cuts.

## Phase 44.32 — conversation stays in dialogue mode until it ends

This fixes the phase-44.31 behaviour where a finished line cut returned
immediately to free-walk and where a chosen reply was displayed as a PLAYER
line.

- `DialogSession::choose` now follows `Conversation::Advance(reply)`
  (`src/Conversation/CConversation.cpp:1320`): the selected reply runs on, its
  first child becomes the current NPC line, and a reply with no children ends
  the conversation. Reply nodes are not displayed as spoken lines; selecting
  Arl Howe's reply 1 goes straight to owner line 1's cut. `settle` keeps silent
  lines that carry cuts and closes on silent terminal nodes.
- Walk input is locked for the whole conversation (WASD, Q/E, arrows, mouse
  look/zoom, gait/fly toggles). `GameModeDialog::Update` only leaves the
  dialogue camera when the conversation finishes.
- Finished line cuts are held (`CutscenePlayer holdAtEnd=true`): play time is
  clamped at `CutsceneRunTime`, the audio is stopped, and the cut samples its
  last camera/pose while replies remain active. Choices are hidden until the
  cut reaches its runtime or Space/T skips it to the end; digits are ignored
  while the cut is running. Space/T with multiple replies skips the cut and
  keeps the held camera; it no longer ends the cut and returns to walk.
- Lines without a cut use the decomp `GameModeDialog::PlaceDialogueCamera`
  formula (speaker position/facing + eye attachment from the body skeleton or
  default height 1.75, controlled player position, 0.9 m offset rotated 15°,
  eye target with the decomp nudge, FOV 40/aspect, snap) and the same
  conversation lock. Choosing another reply transitions from the old cut to
  the child line's cut/dialogue camera; Esc or a terminal/exit reply restores
  the walk camera and input.
- `DAO_DLG_CAM_DEBUG=1` prints the computed no-cut camera/speaker/player/eye
  values.
- **Verified:** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` and `compare_cutplay --limit 30` 0 mismatches.
  Headless Arl Howe probes:
  - `native/build/scratch/howe_held.bmp` — 70 frames after T, cut 0.93 s held
    on final frame with replies; W held 30–50 (`travelled 0.00 m`);
  - `native/build/scratch/howe_flow.bmp` — digit 1, child line 1 cut 4.92 s;
  - `native/build/scratch/howe_exit_walk.bmp` — reply 6 → line 24 cut 2.93 s →
    T on silent terminal line 57 ends conversation; W moves 0.22 m.
- **Remaining (speaker header resolved in phase 44.33):** condition/plot-aware
  root selection (Castle Cousland father root 0 resolves to the remote mother,
  so its no-cut fallback frames her far away); module talk-table strings such
  as guard strref 152185 are missing from the 197911-string table (settle skips
  the owner line).

## Phase 44.33 — speaker display names in the dialogue header

- Replaced the raw `dialogue resref   speaker tag` header with the resolved
  CCObject display name: template `.utc` `LocName` (`CEXOLOCSTRING`) resolved
  through the core-first/module-second merged talk table (or inline language
  text), stripped of NUL/whitespace. Creator template parses are cached across
  a conversation.
- Names are resolved for the conversation owner, the `--player` template, and
  explicit speaker tags on lines (via the matching area creature's
  `TemplateResRef`, else the tag as a template name). A missing speaker uses
  the decomp `Missing - <tag>` label. `report_line` stdout and the overlay
  header both use the same display name.
- **Verified:** `native/build/scratch/howe_names.bmp` shows `Arl Howe` as the
  dialogue header (no resref/raw tag); headless stdout prints
  `dao: Arl Howe: Yes?` and, for the explicit `bhn100cr_mother` speaker in
  `bhn100cr_father.dlg`, `dao: Teyrna Eleanor: Maker's blood, what's
  happening? You're bleeding!`. `ctest` 41/41; `pytest` 457 passed / 17 skipped.
- **Remaining:** hero name comes from character creation/save in the real
  engine; the headless `--player` placeholder template resolves to its shipped
  `Cutscene Player Placeholder` LocName. Condition/plot-aware dialogue roots
  and the missing guard strref 152185 remain open from phase 44.32.

## Phase 44.34 — walk hover name, right-click talk, original dialogue layout

- Walk mode now draws the hovered creature's name from the Floaty layer's
  `FloatyStats` symbol (not from the conversation box) and starts that exact
  creature's conversation on right mouse button. The old `T` key remains as a
  debug convenience; the HUD hint reads `RMB TALK`. The phase 44.33 speaker
  header was removed from the dialogue box: `conversation.swf` has no name
  element, only the subtitle (`MainTextContainer_mc` on top) and replies
  (`ButtonContainer_mc` at the bottom).
- Hover name (`draw_floating_name_overlay`):
  - screen ray from the walk camera tests each area creature's AABB
    (`±0.45 m` xy, `z−0.05…z+1.85`), ignores actors farther than 20 m from the
    player, and picks the closest hit; disabled with `--no-hud`, noclip, mouse
    look, or an active dialogue/cut;
  - text is the template `.utc` `LocName` resolved through the merged talk
    table, falling back to the area tag; face is `nogard_text.ttf` (game
    `$BodyFont` "Dragon Text") at `14 × height/768` px; centre-aligned over the
    head at `z + 1.85 + 0.1` with a black shadow; colour comes from the
    creature's `Rank` row in `creatureranks.gda` (`HASH_COLOR` 3521861138; Arl
    Howe is rank 4 `#FF7F00`);
  - `DAO_HOVER_DEBUG=1` prints hover transitions.
- Right-click input: `SDL_MOUSEBUTTONDOWN` with `SDL_BUTTON_RIGHT` over a
  hovered creature calls `start_talk_with`, which begins that creature's
  dialogue (not the nearest one). The synthetic input path understands
  `rmb:1`/`rmb:0` so the real event handler is tested (`DAO_SIM_INPUT=...`).
  Without a hover target RMB still owns mouse-look as before.
- Conversation overlay now follows `conversation.gfx`:
  - top: the current line, centred over a full-width black 50 % `TextBacking`
    strip (`height = line height + 50 ✕ scale`, authored `1024×70`), Dragon
    Text 16 authored (`height/768` scale), colour `#ceb874`, 8-direction black
    outline; the strip is hidden with the text when the line is hidden (`--subtitles 0` + VO);
  - bottom: up to 6 replies (`Conversation.as` clamp), bottom-left at
    `x = width×73/1024`, `21 ✕ scale` row pitch, bottom margin `14 ✕ scale`,
    over a full-width 50 % black band (`ResponseBackground` `full` frame `175`
    authored high); colour `#ceb874`, outline; text `<n>. <reply>`; no header;
  - `--subtitles 0|1|2` maps the three options (none / conversations only /
    conversations + ambient); a line with VO is hidden only at level 0 and is
    re-shown `5000 ms` after the cut finishes when replies are pending
    (`Conversation.as::OnNPCLineFinished`); `--subtitles 2` is accepted for the
    ambient option (ambient runtime is not yet played by the viewer).
- Fonts now come from the install's `gui.erf` (`nogard.ttf` title,
  `nogard_text.ttf` body) through the new `FontFace::load_bytes`
  (`FT_New_Memory_Face`), with `--font` still as the debug override and the
  bitmap HUD as the no-FreeType fallback.
- **Verified:** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Headless (software, dummy SDL video) at 1280×720 from
  `bhn100ar_castle_cousland --at -40.5 -8.0 0`:
  - mouse at (656,250) over Arl Howe → `DAO_HOVER_DEBUG` logs
    `hover: bhn100cr_arl_howe`, `native/build/scratch/hover_name.bmp` shows
    orange `Arl Howe` above him; no dialogue box/header;
  - `DAO_SIM_INPUT="5:rmb:1,6:rmb:0"` at (656,250) starts
    `bhn100cr_arlhowe` (`talk: ...`, line 0 cut 0.93 s); frame 100 with
    `--subtitles 1` (`native/build/scratch/hover_talk.bmp`) shows `Yes?` on
    top and six replies at the bottom, no speaker header;
  - `--subtitles 0` at 960×540: frame 110 has the top line hidden
    (`sub0_hidden.bmp`), frame 410 shows it again after the 5 s delay with the
    replies still offered (`sub0_revealed.bmp`);
  - `find_strref 34245` resolves `Arl Howe`; template `Rank` comes from
    `bhn100cr_arl_howe.utc` (`Rank=4` in `creatureranks.gda` → `16737792`).
- **Remaining:** non-cut lines do not yet look up their `HasVO` sample in the
  conversation VO bank (they are treated as no-VO for the 5 s hold); hover
  picking is an AABB ray rather than the engine's cursor/physics pick; hover
  height uses a fixed 1.85 m instead of the creature's `GetHeight(false)`;
  reply selection is still numeric digits (no mouse highlight), and the
  Floating health bar / hostile flags (`flags` bits 2/4/8) are not drawn.

## Phase 44.35 — plot-conditioned replies, automatic line chains, held idle

- **Gender/race/class choices are plot-conditioned replies, not separate UI
  logic.** `.dlg` lines store a condition struct (field `12208`, `PLOT`):
  `12300` plot GUID, `12301` flag, `12302` expected test (byte, default 1),
  `12303` condition script. Both dialogue readers now expose
  `condition_plot_guid`, `condition_plot_flag`, `condition_plot_test`,
  `condition_script`, plus `skip` (`12214`) and `no_vo_in_game` (`12216`); the
  canonical dialog token appends them (lockstep Python/native).
  `gen00pt_class_race_gend.plo` (GUID `64F06DB1ED4B49F18DF326A0B1C2D06C`) has
  `GEN_CLASS_MAGE=256`, `ROGUE=257`, `WARRIOR=258`, `GEN_GENDER_FEMALE=259`,
  `GEN_GENDER_MALE=260`, `GEN_RACE_DWARF=261`, `ELF=262`, `HUMAN=263`. Arl Howe
  line 0's two replies are `25281` "Your son is interested in me?" (flag 259)
  and `25279` "Your daughter is interested in me?" (flag 260); line 11's
  Delilah/Thomas replies are flag 260/259. `DialogSession` now filters offered
  replies, reply children and roots with `Conversation::IsLineAvailable`'s
  plot/script predicate (`PlotConditionHolds`; `zz_return_false` is the only
  shipped condition script). The viewer derives the eight character-creation
  flags from `--player` (`human_m`, `human_f`, `elf_*`, `dwarf_*`) with
  `--hero-gender male|female`, `--hero-race human|elf|dwarf`, `--hero-class
  warrior|rogue|mage` overrides; other plot GUIDs are unset.
- **Single empty replies auto-continue.** `Conversation::OfferReplies` stores
  the first empty reply and `GameModeDialog::Update` calls `TakeReply(0)`
  automatically when the offered list has exactly one empty entry and
  `continueWaitsForClick` is false; a reply with no children/terminal line ends
  through `TakeReply(-1)`/`Advance`. The viewer now drains consecutive single
  empty replies and terminal lines after the line cut ends (or immediately for
  no-cut lines), so Arl Howe line 12 (`3.83 s`), 16 (`8.43 s`) and 17 (`9.83 s`)
  play without Space/T; a line with `no_vo_in_game` still waits for input.
- **Held line cut keeps idle animation.** `CutscenePlayer::Update` state 3 only
  clamps `accumulator/frame` to `lastFrame` while `!ended`; after `ended` the
  clock continues past `CutsceneRunTime` and `Step(dt, playAll=false)` updates
  tracks whose stop is the `1e10` sentinel. The `.dlb` `pose_0`/`pose_4` nodes
  have `playback_flags=0` (looping), so the conversation actors and ambient
  loops keep breathing/animating while replies are chosen. The viewer's
  `dialogue_cut_ended` branch now advances `cut_play_time += dt` instead of
  pinning it at `dialogue_cut_duration`; camera curves clamp at their final
  keys while pose and ambient loops continue.
- **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Headless Arl Howe runs (dummy SDL video, software backend):
  - male (`player_placeholder_human_m`): line 0 choices include
    `Your daughter is interested in me?` and omit `Your son...`; line 11
    choices include `Delilah` and omit `Thomas`;
  - female (`--hero-gender female`): line 0 choices show
    `Your son is interested in me?` and omit `Your daughter...`;
  - after choosing female/male reply 2 at line 0 and reply 1 at line 11, the
    log advances through lines 12, 16 and 17 with no key events after the line-11
    choice (`DAO_SIM_INPUT` only had the RMB and two digit events);
  - `hold_a.bmp` (frame 100) vs `hold_b.bmp` (frame 180) differ in the scene
    region (28,356 pixels >12/255, bbox x 0–640, y 34–278) with identical
    framing/UI: held pose/ambient loops are animating while replies wait.
- **Remaining:** only the character-creation plot GUID is populated; other plot
  GUIDs are treated unset until area/plot scripts drive a plot manager
  (`GetPlotFlag`/`SetPlotFlag` in the VM), so progress-gated dialogue branches
  remain unmodelled. Condition scripts other than `zz_return_false`, line
  seen/used tracking (`12206` visibility), `ConversationLineFastPath` (12215)
  reply reordering, and `skip` (`12214`) remain unimplemented. Non-cut speaker
  VO sample lookup for `HasVO` is still open from phase 44.34.

## Phase 44.36 — NTRY/RPLY graph roles, pose continuity across cuts

- **The `.dlg` node template is `NTRY` (spoken entry) or `RPLY` (reply).**
  Both readers now expose `DialogLine.kind` from the GFF4 node template label
  (`NTRY`/`RPLY`; canonical token ends `|kind`). `DialogSession` is role-aware:
  - a `RPLY` node is never displayed or offered as a spoken line; taking it
    follows its first available non-`RPLY` child (`Conversation::Advance` /
    `FirstAvailable`);
  - a `NTRY` line offers only available `RPLY` children with non-empty text;
    an empty `RPLY` child is kept as `firstEmpty` and becomes the single empty
    reply only when no non-empty replies exist (`OfferReplies`);
  - a silent `NTRY` cue with no cut routes through its empty reply or direct
    entry child; a terminal `NTRY` ends through `TakeReply(-1)`/`Advance`.
  This fixes the Duncan/Father scene where nodes 90→223 (`RPLY` empty, speaker
  PLAYER)→91 (`NTRY OWNER`, "your son", flag 260) or 93 (`NTRY OWNER`,
  "your daughter", unconditional fallback)→224/225→92/94 (father "my sons" /
  "my daughter"): the "If I might be so bold…" lines are `dao: bhn100cr_duncan`
  spoken lines, never player choices, and the hero gender selects the
  matching pair. A static `--talk` run at `--at -18.13 -2.98 0.38` prints
  father 25797 → Duncan "your son…" → father "my sons" for male, and Duncan
  "your daughter…" → father "my daughter" for `--hero-gender female`.
- **Conversation participant pose continuity.** `Cutscene::Actor::
  UpdatePoseTransition` reads/writes `Conversation::Participant.poseId` and
  `poseTime` across each line cut: a new cut actor takes the participant's
  previous pose id when present, continues `poseTime` into the previous pose
  during `transitionDelay`/`transitionLength`, and `Actor::UpdatePose` updates
  the participant pose clock each tick. Same-pose consecutive lines therefore
  continue the pose loop at `(t * poseSpeed + poseTimeIn)` instead of
  restarting at 0; changed poses blend `pose_<prev>` at `t + poseTimeIn`
  through `transition_<prev>_<cur>` and start the new pose after the blend.
  The viewer now keeps per-body participant pose state (`poseId`, `poseTime`)
  plus per-line previous-pose/time-in state, cleared only on conversation
  start/end; line transitions no longer reset the pose. `DAO_POSE_DEBUG=1`
  prints each line's `prev/cur/time_in/delay/transition`; Arl Howe line 0→11
  shows the carried pose clock (`time_in` ~2.1/3.7/4.1 s for player/father/Howe
  when the next cut starts) instead of 0.
- **Verified:** `ctest` 41/41 (new `dialog_session` tests for reply-node
  routing and conditional child entries); `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Static Duncan check for male/female as above; `--hero-gender`
  still selects the character-creation plot flags.
- **Remaining:** participant `ambientAnimPattern`/post-conversation ambient
  restore is not modelled; facial/lipsync animation timing is still on the
  cut clock rather than per-participant state; pose continuity covers line-cut
  `pose_<N>`/transition clips only (action clips still restart with each line
  cut, as `CutscenePlayer` creates a fresh line cut). Plot progress beyond
  character generation remains open.

## Phase 44.37 — NPC hover glow, talk range, persistent LookAt across lines

- **Hover glow (exact engine values/shader formula).** `CCCreature::SetGlow(1)`
  uses `g_glowColorFriendly = {120/255, 100/255, 50/255}` (hostile `{130/255,
  40/255, 40/255}`); `GameModeExplore::SetHoverObject` → `SetMouseOver` →
  `UpdateGlow`/`SetGlow` drives it. The character shader's `mml_vTintColor`
  (CTAB register **c29** in `ch1.psh.fxo`, **c48** in `face0.psh.fxo`)
  applies `(1 - tint.a) * saturate(colour / (1 - tint.rgb))` after lighting;
  `Object::SetTintColor` leaves the object's tint alpha at 0, so the friendly
  glow boosts the actor's lit colour by `1/(1 - {120,100,50}/255)` per channel
  (warm brightening, textures preserved). `DrawItem.glow[4]` implements the
  formula in both the software and Vulkan backends (push constants grown to
  128 bytes; `dao_simple.vert`/`.frag` match); `ActorBody::draw(..., glow)`
  applies the friendly pair only to the hovered walk-mode NPC (disabled during
  dialogue). Verified `glow_hover.bmp` vs `glow_nohover.bmp` (1280×720): 4,300
  pixels >3/255 change, bbox (603,0)-(926,339), sum RGB Δ
  (+113320,+33538,-3684), the orange name tag unchanged in position; render
  and Vulkan tests pin the formula (`100,150,200` → `188,246,248`-range warm
  boost).
- **Right-click talk requires proximity.** `GameModeExplore::
  PerformActionOnTarget(action 3)` → `Orders::Talk` →
  `CCCreature::QueueStartConversation`; `CSCommandHandler::StartConversationStart`
  computes a walk-up distance `max(3.0, appearance radius 0.6 +
  kCreatureReachDistance 1.0) = 3.0 m` when the target has no `.utc`
  `InteractRadius` (the shipped creature templates sampled carry no such
  field). Because the viewer has no talk-order pathing, RMB now starts the
  conversation only when the player is within 3.0 m of the hovered NPC and
  otherwise prints `talk: <tag> is too far (X m > 3.0 m)` and does nothing
  (same near-check style as door `E`, but measured to the NPC centre as
  `StartConversationStart` does). Verified: far spawn `(-40.5,-8)` at 4.77 m
  logs too far and no conversation; near spawn `(-39.2,-5.2)` at 1.85 m opens
  `bhn100cr_arlhowe` line 0.
- **Head LookAt state persists across dialogue line cuts.** The creature's
  `LookAt` is engine state on the creature/conversation participant;
  `EC::Cutscene::Actor::Reset` clears to neutral only when
  `FindConversationParticipant() == 0`, and `ActionHeadtracking::Update`'s
  first frame only enables/sets speed/target. The viewer previously called
  `reset_cut_lookat()` at the end and start of every line, snapping the
  head/eye controller to identity; it now keeps `LookAtState` (controller
  rotation, blend weights, `eyeOffsetRotation`) across lines, resets only the
  per-line action clock/track index (`continue_cut_lookat_to_next_line`), and
  calls the full reset only on conversation start/end or static cut replay.
  `DAO_LOOKAT_DEBUG=1` on Arl Howe line 0→11 now logs `lookat new action
  OWNER ... state=1` (previously the reset forced `state=0` and identity
  rotation); eye-offset realign follows the engine's category-20 rules.
- **Verified:** `ctest` 41/41 (incl. new render/Vulkan glow tests); `pytest`
  458 passed / 17 skipped; `compare_dialog --limit 200` 0 mismatches;
  `compare_cutplay --limit 30` 0 mismatches; far/near RMB and glow pixel checks
  above.
- **Open:** hostile glow colour is implemented in the shader/test data but the
  viewer has no combat hostility simulation so it always uses the friendly
  colour; hover glow is for walk-mode NPCs only (not placeables, whose
  blue-violet highlight remains the earlier approximation); LookAt state is
  per body and not reset on non-cut line gaps; remaining phase 44.36 opens
  (`ambientAnimPattern`, action-clip continuity, VM plot manager) unchanged.

## Phase 44.38 — cut actors with no pose (`pose == -1`) keep their ambient idle (fixes the bind-pose “T-pose”)

- **Observed:** in Duncan's conversation (`bhn100cr_duncan.dlg`, wide shot
  line 78, external cut `25781_m.cut` with cub `25781_m.cub`) one grey-haired
  noble briefly stands in the bind A/T-pose in the wide hall shot. The cut
  has `bhn100cr_arl_howe` pose **0**, `PLAYER` pose 0, `bhn100cr_guard1`
  pose 0, but `OWNER` (Duncan) and `bhn100cr_father` have **pose -1**
  (and another `bhn100cr_guard` slot with no mapping also pose -1). This is
  not an Arl Howe pose bug: the grey-haired figure in that shot is one of
  the pose -1 actors.
- **Engine rule:** `EC::Cutscene::Actor::Actor` sets `usesPose = pose != -1`;
  `Actor::UpdatePose` begins `if (!usesPose) return;`, and `Actor::Reset`/
  destructor removes pose clips only under `usesPose`. A `pose == -1`
  actor never removes or replaces the mapped creature's animation — the
  creature's existing blendtree/idle continues through the cut. Our viewer
  set `use_cut_layers = true` and pushed no base layer when
  `actor_sample.pose_clip` was empty, so `ActorBody::apply_cut_layers`
  started from skeleton bind pose (arms-out A-pose, read as T-pose).
- **Fix (general, not per cut):**
  - `apply_cut_body_layers` now pushes the body's ambient idle clip as a
    looping base layer (`ambient_base_time + cut_time`) when the cut actor
    has `pose == -1`, and records `participant_pose.pose_id = -1` for the
    conversation participant transition bookkeeping.
  - The same ambient fallback applies when an actor names a `pose_<N>` node
    absent from its `.cub`/`.dlb` (instead of leaving the mixer with bind
    pose); `DAO_CUT_DEBUG` reports `cut pose clip missing`.
  - The engine's transition rules still apply for valid poses: previous
    pose until `transitionDelay` (weighted by `1 - animationWeightSum`),
    `transition_<prev>_<cur>` for its clip length (0.5 s blend), then
    `pose_<cur>` at `(t - delay - transitionLength) * poseSpeed`.
  - Debug hooks kept for QA: `--talk-node`/`DAO_TALK_NODE=<n>` starts a
    conversation session at a line node for inspecting its cut directly;
    `DAO_LAYER_DEBUG=<tag>` prints that body's cut layers each sample;
    `DAO_POSE_DEBUG` logs `usesPose=0 ambient=...`.
- **Verified:** `DAO_TALK_NODE=78` with `DAO_POSE_DEBUG=1` logs
  `pose: bhn100cr_father usesPose=0 ambient=cs_crowd.cridl01.ani` and
  `pose: bhn100cr_duncan usesPose=0 ambient=cs_crowd.crbck01.ani`; the
  rendered 640×360 line-78 frame (`node78_fix.png`) shows the grey-haired
  noble and Duncan in normal arms-down idle poses in the wide hall shot
  with the central player figure and background guard (the same framing as
  `animation.jpg`). No per-line data was edited.
- **Why this class does not require per-cutscene fixes:** this was a missing
  engine-level fallback in the shared cut-actor layer mixer. Invalid/missing
  pose data now degrades to ambient idle for every dialogue/cut across all
  areas. Continue to fix root rules (pose/transition, LookAt, camera, stage,
  script/VO) in the shared layer and validate data-driven defects with sweeps
  (scan cuts for `pose -1`, absent cub pose/transition nodes, unbound actors);
  only genuinely authored scene differences (camera curves, stage placement,
  per-actor pose ids) stay data-driven.
- **Open:** the viewer uses its selected ambient idle clip (the creature
  animation pattern in the engine is retained per mapped creature; the cut
  `ambientAnimPattern` field is read as 0 on these actors); the Line-78
  `bhn100cr_guard` slot without mapping remains unbound; participant pose
  clock after a `pose -1` line is modelled as reset; no automated all-cuts
  audit is committed yet.

## Phase 44.39 — all-dialogue/all-cut pose audit

- **Tool:** `src/dao_port/cut_audit.py` (reusable audit logic/tests) and
  `native/tools/audit_cuts.py` (CLI). It reads `DRAGON AGE` installation data
  read-only, skips V2.2 protected payloads without decrypting, audits every
  loadable `.cut` plus all `.dlg` embedded and CUTR cuts, parses each cut's
  `.cub`/`.dlb`, resolves the area/inferred area from `.are` creature tags,
  and writes a full JSON/TSV report. Parallel worker processes make a full
  sweep practical (~3m30s on this install with 10 workers; sequential ~15 min).
  - Also refactored `cutscene.read_cut_structure` (shared with
    `read_cut_bytes`) and added `DialogLine.cut_struct` (excluded from
    canonical digest/equality) so embedded `.dlg` cuts are parsed from one
    GFF4 read instead of two.
  - Classifications: `master`, `camera`, `owner`, `player`, `henchman`,
    `creature` (matches an area creature tag), `non_creature_area_object`,
    `utc_template_actor` (tag resolves a standalone `.utc`),
    `helper_actor` (cut helper/model/VFX tag, no area-object shape/no `.utc`),
    `actor_unknown_area`, `unbound_actor`.
  - Findings: `pose_minus_one` (all `pose == -1` slots, engine ambient
    fallback), `empty_cub` (cut has no `.cub`/`.dlb` authored; checks skipped),
    `missing_cub`, `missing_pose`, `missing_transition`, `missing_clip`,
    `unbound_actor`, `dialogue_missing_cut`, `malformed_embedded_cut`,
    `unreadable_cut`, `unreadable_dialogue`.
- **Full sweep result (this install, `--workers 10`, JSON/TSV in
  `native/build/scratch/cut_audit.{json,tsv}`):**
  - 3,156 `.cut` files audited (542 V2.2 skipped), 1,754 `.dlg` files
    audited (81 V2.2 skipped), 32,534 embedded cuts + 2,719 CUTR refs (0
    missing, 0 unreadable), 35,306 cubs parsed (384 empty, 0 missing), 288,431
    actor slots. Area resolved for 22,869 scenes; unresolved for 12,821
    (mostly role-only cuts).
  - 107,403 findings:
    - `pose_minus_one`: 92,216 — camera 45,499, master 35,668,
      helper_actor 3,891, utc_template_actor 3,564, creature 2,596,
      unbound_actor 458, player 201, non_creature_area_object 166,
      henchman 144, owner 21, actor_unknown_area 8. All are handled by the
      shared ambient-idle base-layer fix; they are informational, not
      per-scene edits.
    - `empty_cub`: 384 — embedded cuts with an empty cub field
      (`str510_morrigan.dlg` 127, `str000_ariane.dlg` 60,
      `str200_sec_mys_art.dlg` 47, `str210_statue.dlg` 44, ...). This is
      authored absence, not a missing resource; per-actor pose checks are
      skipped for them (e.g. `str000_ariane` line 1 uses stage
      `2p_200_bronze_r.stg`, actors pose 0). The phase 44.38 missing-pose
      ambient fallback covers them.
    - `missing_pose`: 4 — `cir100_carroll.dlg` lines 24/25 (`pose_100` on
      OWNER), `ntb100cr_gheyna.dlg` line 7 (`pose_100` on HENCHMAN 1),
      `zevran_main.dlg` line 13 (`pose_134` on OWNER). These are real authored
      pose ids absent from the `.dlb`; viewer falls back to ambient idle.
    - `missing_transition`: 382 — 270 with delay 0, 112 with delay >0; top
      nodes `transition_130_17` (21), `transition_0_2` (15),
      `transition_2_0` (14); roles owner 160, creature 98, henchman 80,
      player 36, unbound 8. Engine's `UpdatePose` clears an unresolvable
      transition clip (delay/previous-pose fallback still applies), so these
      are authored omissions rather than bind-pose risks.
    - `unbound_actor`: 14,417 candidates — `utc_template_actor` 9,808 (party
      companions / standalone creature templates e.g. `gen00fl_alistair` 850,
      `gen00fl_shale` 778, `pre100cr_knight_1` 379), `helper_actor` 3,891
      (VFX/med_move/final/behind/side/lookat/noble crowd anchors),
      `non_creature_area_object` 167 (placeable/door actors), genuinely
      unmatched `unbound_actor` 551 (top tags `den100ip_card_1` 130,
      `ntb100cr_elf_male_06` 46, `ntb100cr_halla_wounded` 42). These are
      audit leads for viewer template spawning/cut placeables or area-tag
      mismatches, not all defects.
  - `dialogue_cut_references` in JSON lists the dialogue line refs for
    affected external cuts (2,711 cuts referenced).
- **Usage:** `.venv/bin/python native/tools/audit_cuts.py "<install root>"
  --workers 8 --json native/build/scratch/cut_audit.json --tsv
  native/build/scratch/cut_audit.tsv --examples 8`; `--limit N` for smoke
  tests, `--no-dialogues`, `--no-infer-area` flags. Unit tests:
  `tests/test_cut_audit.py` (7 scene/role/empty-cub/unit tests plus the
  existing cutscene/dialog parser regressions).
- **Validation:** full `pytest`, `ctest` 41/41, `compare_dialog
  --limit 200` 0 mismatches, `compare_cutplay --limit 30` 0 mismatches;
  audit rerun produced the counts above.
- **Next triage from the audit:** inspect the 4 missing pose ids and the
  551 genuinely unmatched named actors; check whether cut template actors
  (`utc_template_actor`) should be spawned by the viewer when no area body
  exists; audit helper/placeable actor handling separately from creature
  binding. No further per-cut fixes are implied by `pose == -1`.

## Phase 44.40 — dog cut (25693_m) stage placement: do not place a stage when the cut has no StageResRef

- **Symptom:** interacting with `gen00fl_dog` in `bhn100ar_castle_cousland`
  (`dog00cr_main.dlg`) showed the first two cut scenes (the room/map missing)
  as an unrendered beige void with the characters floating outside the
  building.
- **Data:** `dog00cr_main.dlg` root `200` links `461` → `201`. Line 200's
  line cut references `25693_m.cut`: `area='bhn100ar_castle_cousland'`,
  `stage=''` (empty StageResRef), `duration=20.0 s`; the line's field 12100
  `ConversationStageName` is `zz2p_100_dog`; actors/camera tracks are
  world-space near the castle kitchen (`bhn100cr_gilmore` ≈ (-66.1,38.5,3.0),
  `PLAYER` ≈ (-66.8,38.8,3.0), camera ≈ (-64.95,41.44,4.36)). Line 201's
  embedded cut has `stage='dog_intro.stg'` and works with the placed
  `zz2p_100_dog` stage.
- **Engine rule (DAODecomp):** `GameModeDialog.cpp:802` calls
  `lineCutscene->SetStageByTag(conversation->GetLineStageName(line))` and
  ignores a false return. `CutscenePlayer::SetStageByTag`
  (`src/Conversation/Cutscene.cpp:2860`) begins
  `if (g_clientExoApp != 0 && !stageResRef.empty() && tag.size() != 0)`;
  when the cut has no StageResRef it returns immediately, leaving
  `stagePosition=(0,0,0)` / `stageOrientation=identity` (ctor line 6593) and
  never loads the stage template (`stageResource` is only loaded inside
  SetStageByTag line 2897). The cut's track coordinates are therefore used
  directly without any stage-placement transform.
- **Viewer bug / fix:** the viewer always called `stage_world_placement` (or
  `stage_at_current_location`) using `stage_tag = line.stage_name.empty() ?
  loaded.stage : line.stage_name`, even when `loaded.stage` was empty, then
  passed the non-identity `zz2p_100_dog` placement to `sample_playback`.
  That transformed world-space cut coordinates to around (-1.39,83.39,7.36),
  outside castle rooms, leaving geometry unrendered. The viewer now gates
  the SetStageByTag emulation on `!loaded.stage.empty() &&
  !line.stage_name.empty()`; otherwise placement is identity, `cut_has_stage`
  is false and no stage template is loaded. Only a cut with both the stage
  resref and line stage tag resolves/loads the stage and placement.
- **Verified:** `DAO_TALK_NODE=200 DAO_CUT_DEBUG=1` logs
  `stage='' line_stage='zz2p_100_dog' placement='' (0.000,0.000,0.000)` and
  camera `(-64.95,41.44,4.36)` with slots around the kitchen; rendered frames
  `dog_fixed.png` (early shot with Gilmore/player in front of walls) and
  `dog200_late.png` (dog close-up in the storage room) show all geometry;
  `DAO_TALK_NODE=201` still places `dog_intro.stg` via `zz2p_100_dog` and
  renders the bark shot with the dog visible. Full validation: `ctest` 41/41,
  `pytest` 465 passed / 17 skipped, `compare_dialog --limit 200` 0,
  `compare_cutplay --limit 30` 0.
- **Open:** raw `<desc>`/`<DogName/?>` dialogue markup and `<act>` choices are
  still displayed literally in subtitles/choices (separate dialogue text
  formatting task); first-cut dog helper actors (`ss_dog_breath_sniff`,
  `bhn100_dog_swt`, static wood/stone cut props) remain unbound helper actors
  from the phase 44.39 audit; stage lookup for multiple same-tag stage entries
  still takes the first match rather than `FindNearestNamedEntry` distance
  ordering when positions differ (here entries are ~1 cm apart).
