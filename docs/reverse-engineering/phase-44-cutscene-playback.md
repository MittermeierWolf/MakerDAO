# Phase 44 — Cutscene playback semantics (`.cut` actions, `CURV`, `.stg`)

Status: cutscene playback semantics are implemented in the Python oracle and
the C++ port (identical digests), and the viewer renders authored cutscene
frames interactively and offscreen through both backends. Sections below keep
the per-phase evidence in chronological order; phase numbers are not sorted.

## What cutscene playback covers now (phases 44–44.20)

- **Data readers:** `.cut` action tracks (`0x14b4`, 24 action ids observed),
  `.stg` placements/cameras, `.cub` blend-tree nodes including `playback_flags`
  NoLoop (`0xfbb`), exact `CURV` Bezier/linear/step evaluation, FaceFX `.fxa` /
  `.fxe` and FSB voice playback, `.mor` morph meshes/tints/material overrides.
- **Sampler (Python + C++, identical digests):** authored cameras/FOV, actor
  placement (`origin` + MoveSpline/Rotate, JumpToPlace, JumpToCamera, ground
  snap, camera-rig look-at), actor visibility, animation layers with speed,
  offset, weight curves and looping wrap, additive LookAt head tracking with
  eye-hook realignment, category-50 `cameraTurnOffset` handoff, `da_colorfade`,
  static `modelResRef` props, `ActionLinkToActor` (27) attachments and equipped
  weapon models (41/`EquipWeaponModel`).
- **Viewer:** `dao-area-view --cut <cut> --cut-time T` renders offscreen or
  `--interactive` (software or Vulkan); binds cut actors to area creatures by
  mapping tag or role (`--cut-role`), `--party` active-party slots, `--owner`,
  spawns ambient area NPCs with their ambient idle patterns advancing with the
  cut, applies FaceFX VO lip-sync + subtitles + FSB audio, software/Vulkan
  color fade, looping pose clips, linked/armed static props and head tracking.
- **Still open in the renderer:** full face shader effects (age normal map,
  BSSRDF, facial-hair/stubble, tattoo/makeup tint-mask layers), `da_dof` /
  `da_bloom` / `da_motionblur`, cut/placeable scripts driving ambient NPCs,
  script/sound actions (31), gore/AutoAdjustHeight and sheathed weapon
  placement. See "Recorded unknowns" below and phase 44.21.

## Sources and evidence

Facts about field *names* come from the public GFF4 label table recorded in
`docs/reverse-engineering/phase-39-external-oracles.md` (DAODecomp
`Gff4/FieldIds.h`); the runtime/action behavior was derived from the observed
data and the decompiled read-only facts noted below.  No code was copied.

Files hashed for the evidence below (payloads read in memory, never extracted):

| resource | container | SHA-256 |
|---|---|---|
| `113900.cut` | `modules/single player/data/designercutscenes.erf` | `7c2a5a83fc7c4f77ad70eae470f8fb6964b48d1eba1a0548a98a2d38454720bf` |
| `lloyd_tavern.stg` | `modules/single player/data/al_arl01al_redcliffe_villag.rim` | `5b923b1019cc6a929c370c5ad1cce2182bdbac891156ec08924bf75962b93fcd` |
| `den400cs_player_wakes_v2.cut` | `modules/single player/data/designercutscenes.erf` | `f90cb36dd8b28e8fa99188cd52564d8d484d9631b7e60867ef5abd5f66da8a8b` |
| `apr_base.gda` | `packages/core/patch/patch003.erf` | `42dba9ba6256b7223dd60cdc287184b7c8e19ef97f295146777d8f95f079dad1` |
| `113410_hannah_bless.cut` | `modules/single player/data/designercutscenes.erf` | `8652e090ad6fe051129f36d3ea281689eccd9f778ef55dd918a92aa938f854b4` |

## Top level (corrections to phase 24)

| label | type | meaning |
|---|---|---|
| `0xbc2` (3010) | `str` | `EnvArea` — the **area resref** the cutscene plays in (e.g. `arl150ar_tavern`). |
| `0x1388` (5000) | `float` | run time (seconds) |
| `0x1389` (5001) | `str` | end script name (e.g. `gen00cs_cutscene_end`); empty is normal. Not a "tag". |
| `0x138f` (5007) | `str` | `.cub` blend tree |
| `0x1390` (5008) | `str` | animatic (empty in the samples) |
| `0x1393` (5011) | `list` | camera-LOD curves (not the shot camera) |
| `0x1396` / `0x1397` | vec3 / quat | LOD origin position/orientation |
| `0x1398` (5016) | `int` | **FPS** (30 or 100), not a flag |
| `0x1399` (5017) | `str` | stage resref (`.stg`) |
| `0x139a` / `0x139b` | `int` | play-until-VO-completes / area-required (0/255) |
| `0x139c` | `float` | shadow radius |
| `0x13ba` | `str` | henchman tag |
| `0x13ec` (5100) | `list<str>` | resources (cub + `.ffx.xml` effect materials) |
| `0x1450` (5200) | `list` | actors |

`cut → area` is therefore explicit in the file; the tag-overlap heuristic of
`cut_area.py` is only needed for files that omit `0xbc2`.

## Actor (`0x1450`)

| label | meaning |
|---|---|
| `0x2` / `0x1451` / `0x1452` | tag / actor id / template resname |
| `0x1458` | creature resref |
| `0x1459` | camera target |
| `0x145b` / `0x145c` / `0x145d` | pose / pose speed / pose humanoid |
| `0x145e` / `0x145f` | **origin** position (vec3) and orientation (quaternion) in stage space |
| `0x1460` | mapping tag (e.g. `HENCH:gen00fl_sten`, `arl150cr_lloyd`) |
| `0x1463` / `0x1464` | previous pose / mapping required |
| `0x1465` / `0x1466` | **final** position and orientation |
| `0x1468` / `0x146a` | LOD / model scale |
| `0x1456` | action slots (see below) |

Evidence that the transforms are real quaternions/positions: for
`113900.cut`, `arl150cr_lloyd` has final pos/ori
`(-8.1204, -0.3030, -0.0106)` / `(0,0,0.81915,0.57358)`, identical to the
`lloyd_dead` placement in `lloyd_tavern.stg`.  For `gen00fl_sten` in
`113410_hannah_bless.cut`, origin `(-2.7669,1.6416,0)` with yaw 55° composed
with the MoveSpline/Rotate curves reproduces the stored final transform.

## Action types (`0x14b4`) and fields

Ids 4, 11, 13, 17, 18, 19, 20, 23, 24, 25, 27, 28, 31, 32, 33, 34, 35, 38, 39,
41, 42, 43, 44, 45, 46, 47 are observed in the corpus. Names (label table +
action switch in the executable):

| id | action | key fields |
|---|---|---|
| 4 | PlayAnimation | `0x1518` animation (cub node name), `0x1519` blendtree, `0x151a` speed, `0x151b` start offset, curve 0 = weight 0..100, `0x151d` play GAD, `0x1520`/`0x1521` GAD pos/ori keys, `0x1522` blend GAD, `0x1523` extend GAD, `0x1524` link-to-move sample list, `0x1525` apply-future-GADs |
| 11 | MakeActiveCamera | `0x15ea` target actor id |
| 13 | CameraFOV | curve 0 = FOV degrees |
| 17 | MoveSpline | curves 0/1/2 = local offset x/y/z |
| 18 | Rotate | curves 0/1/2 = yaw / pitch / roll degrees |
| 19 | FrameBufferEffect | `0x1591` effect name, `0x1592` named params (`0x1593` name, `0x1594` value, `0x1595` curve index, `0x1596` vector index), curves per param |
| 20 | Shake | curves + `0x15e0`..`0x15e9` |
| 23 | SpeakLine | `0x16` locstring strref, `0x15ba` lipsync set, `0x15bb` VO bank |
| 24 | JumpToCamera | `0x1` camera/place name, `0x15c2`/`0x15c3` default/henchman flags |
| 25 | JumpToPlace | `0x1` placement name, `0x15cc` look-at placement |
| 27 | LinkToActor | `0x15fe` target id, `0x15ff` node id, `0x1604`/`0x1605` |
| 28 | Headtracking | `0x15f4` target id, `0x15f5` speed, `0x15fc`/`0x15fd` realign flags |
| 31 | Sound | `0x1626` sound name, curves = parameters |
| 32 | ChangeVisibility | `0x1630` visible |
| 33/34/35 | Light radius/intensity/color | curves |
| 38 | SnapToWalkmesh | no extra fields |
| 39 | OrientationFollowsCurve | `Curve::SlopeAt` of the last active MoveSpline (17) curves; sets stage-local orientation to `FromYawPitchRoll(ToAngle(travelSlope),0,0)` (implemented phase 44.16) |
| 41 | DrawWeapon | `0x1662` main, `0x1663` off |
| 42 | PlayMovie | — |
| 43 | AutoAdjustHeight | — |
| 44 | AnimateFace | locstring + `0x15bc` |
| 45 | SetGore | `0x1676` value |
| 46/47 | SetFog / SkipMarker | — |

All actions carry `0x14b8` category/priority and active while
`start - 1e-4 <= t <= stop + 1e-4`.

## `CURV` evaluation (observed exact semantics)

Curve base value `0x14e6`, keys `0x14e7` (`VERT`: `5370` time, `5371` value),
segments `0x14e8` (`TRAN`: `5380` kind, `5381` control 1, `5382` control 2).

1. no keys → base value;
2. `t <= first_key_time` → first value; `t >= last_key_time` → last value;
3. if `|t - key_i.time| < 1e-4` → key value;
4. otherwise the segment `index .. index+1` is evaluated by kind:
   * **0** cubic Bezier with `P0 = key[index]`, `P1 = control1`,
     `P2 = control2`, `P3 = key[index+1]`; the parameter `s` is found by
     bisection on the time coordinate (max 20 iterations, stop when
     `|x(s) - t| <= 1e-5`), then `y(s)` is returned;
   * **1** linear interpolation;
   * **2** step/hold — the value of `key[index]` until the next key;
   * other → base value.

All float math is binary32 (`float`).  Corpus evidence: 30,187 segments sampled
contain kinds 0/1/2; the xbox recomp note "straight tangents = type 1" agrees.
The `in`/`out` control points are arbitrary (not always at 1/3–2/3), e.g.
`den400cs_player_wakes_v2.cut` FreeCamera tracks use 757-key step curves.

## Stage `.stg` (GFF4 `STG V1.0`)

`0x2af8` (11000) placements, `0x2af9` (11001) cameras.

* `PLAC`: `1` tag, `4` position, `5` orientation, `11004` default camera.
* `CAMR`: `1` tag, `4` position, `5` orientation, `11002` places in shot,
  `11003` FOV, `11006` looking-from place, `11007` looking-at primary place,
  `11008` looking-at secondary list (space-separated), `11009` looking-at type.

The stage's world placement is the ARE `StageList` object whose template or tag
matches the `.stg` resref.  Local stage coordinates map to world with
`world = stage.pos + Rotate(stage.ori, local)` and
`world_ori = stage.ori * local_ori`.

Evidence (`113900.cut`, area `arl150ar_tavern`, stage `lloyd_tavern`): ARE
stage object at `(9.5162,-5.7906,0.0459)`, quaternion `(0,0,0.70711,0.70711)`.
`lloyd_tavern.stg` placement `lloyd` = `(-1.3655,-0.0893,0.0001)` maps to
`(9.6055,-7.1561,0.0460)`, matching the area creature `arl150cr_lloyd` at
`(9.8593,-7.1603,0.0353)` (same spot; the cutscene keeps the blocking).  The
Primary Camera at local `(-10.793,-0.936,0.146)` maps to `(10.452,-16.584,0.192)`;
with the engine's `+Y` camera convention the world view direction at t=1 is
`yaw 99.9°`, while the vector to Lloyd is `yaw 95.1°` — a 4.8° offset, i.e. the
shot frames Lloyd as authored.

When `0x1399` is empty (e.g. `den400cs_player_wakes_v2.cut`) the cutscene
coordinates are already in the area frame and no stage transform is applied.

## Playback model

* **Actor placement**: base = origin pos/ori.  Active `MoveSpline` (17) sets
  `pos = origin_pos + Rotate(origin_ori, (c0,c1,c2))`.  Active `Rotate` (18)
  sets `ori = origin_ori * FromYawPitchRoll(c0, c1, c2)` with
  `FromYawPitchRoll = Rz(yaw) * Rx(pitch) * Ry(roll)` in degrees (verified:
  yaw -75.026 / pitch 2.944 / roll 0 → quaternion
  `(0.020378,-0.015645,-0.60874,0.79296)`).  Active `JumpToPlace` (25, category
  10) overrides the placement from the `.stg` `PLAC` named in `0x1`: position
  and orientation are copied, and when `0x15cc` (`lookAtTag`) is non-empty and
  names another place the orientation is **replaced** by the Z-axis yaw
  `FromAxisAngle((0,0,1), ToAngle(target.pos - place.pos))`, where
  `ToAngle(v) = atan2(-v.x, v.y) * 180 / 3.14159` degrees and the caller
  multiplies by `0.017453279346227646` to radians (`Vector3::ToAngle`
  `0x004EE570`; `ActionJumpToPlace::Update` `0x007DC720`).  A missing place
  leaves the local pose (0,0,0)/identity.  The world pose then gets the stage
  placement and `SnapToWalkmesh`.  `JumpToCamera` (24, category 10) overrides it
  with a `.stg` camera rig selected by `InitStageCamera` (inside
  `ActionJumpToCamera::Update` `0x007DF2F0`, DAODecomp `594ba3be`):
  * `camera_default` (`0x15c2`) non-zero: `0x1` names a `PLAC` place and the
    rig is that place's `11004` `default_camera`
    (`Stage::GetPlaceDefaultCamera`); a missing place/camera resolves nothing.
  * `camera_henchman` (`0x15c3`) non-zero: the rig is the default camera of the
    first `JumpToPlace` place of the henchman actor (cut top `0x13ba`
    `henchmanTag` matched against the bound creature tag).
  * otherwise `0x1` is the `CAMR` tag directly (`Stage::GetCameraPose`
    `0x007D1EA0`).
  A resolved rig supplies pose and FOV; an unresolved one keeps the action's
  constructed defaults (local position 0, identity orientation, FOV 60), which
  also override the `CameraFOV`/MoveSpline/Rotate tracks because category 10
  runs after category 0.  Observed: in a 1,200-cut scan there are 1,582
  `JumpToCamera` tracks, 392 with `camera_default`; in a 300-cut sample 98 of 99
  default cameras resolve through the place's `default_camera`, 11 of 384
  `JumpToCamera` tracks stay unresolved, and 4 of 921 `JumpToPlace` tracks carry
  a non-empty `look_at`.  No `camera_henchman` track and no non-empty
  `henchmanTag` were seen in 1,200 cuts.  All 3,162 actor action lists in a
  300-cut sample are non-decreasing in `0x14b8` category, which is why
  evaluating in file order matches the category ordering.
* **Actor idle pose base**: the actor fields `pose`, `pose_speed`, `previous_pose`
  and `transition_delay` drive `Actor::UpdatePose(t)`.  `usesPose` is
  `pose != -1`; `poseClip = pose_%d` is a **cub node** (e.g. `pose_0` →
  `mh.po_pose_a.ani`, `pose_8` → `mh.po_pose_b.ani`, dog `pose_2` →
  `c_dog.p.ani`).  It is sampled at
  `(t - transitionLength - transitionDelay) * poseSpeed + poseTimeIn` with
  weight `clamp(1 - animationWeightSum, 0, 1)`, where `animationWeightSum` is
  the sum of active action-clip weights (override/additive clips excluded).
  On a pose change `previous_pose` uses `pose_%d` and `transition_%d_%d` (clip
  length = `transitionLength`) to blend over `transitionDelay` (`0x1462`, e.g.
  `107028_kill_zevran.cut` PLAYER 8.58 s, `113900.cut` drunk 2.94 s); a missing
  transition clip leaves `transitionLength = 0`.  During `t < delay` the
  previous pose plays; for `t < delay + transitionLength` the transition clip
  plays at `t - delay` (cross-fading the previous pose over the first 0.5 s);
  afterwards the current pose plays at `(t - delay - transitionLength) *
  poseSpeed`.  The sample carries `pose_clip`, `pose_speed`, `previous_pose`
  and `transition_delay` (included in the digest); the renderer follows that
  sequence as the base layer, then overlays action clips channel by channel so
  unanimated bones keep the idle pose.
* **GAD root motion** (`ActionPlayAnimation`): the action carries two flat
  float lists — `gadPosition` (`0x1520`, `VectorKey` = time, x, y, z) and
  `gadRotation` (`0x1521`, `RotationKey` = time, x, y, z, w) — plus flags
  `play_gad` (`0x151d`), `blend_gad` (`0x1522`), `extend_gad` (`0x1523`) and
  `apply_future_gads` (`0x1525`).  `AnimClip::SampleVectorKeys` linearly
  interpolates positions and `SampleRotationKeys` slerps rotations (shortest
  arc), both at `tLocal = t - track.start` (not speed-scaled).  Animation
  actions run in category 20, after placement actions (JumpToPlace = 10) and
  before pose/extended-GAD/blend application.  With `blend_gad == 0`,
  `ApplyGadStep` adds the sampled offset to the actor's **stage-local**
  position and post-multiplies its orientation (`ori = ori * rot`);
  `RotateGadDelta` only pre-rotates by the stage-local orientation for the
  cutscene's `henchmanActor` and always by the accumulated extended GAD
  orientation (`ApplyFutureGads` flags), so for ordinary actors the keys are
  stage-local.  GAD keys are cumulative offsets from the action start (e.g.
  `mh.dg_tn_180_l_rn_5p.ani` walks to −2.94 m x by 2.03 s).  With
  `extend_gad`, the final key offset is added as an extended GAD once the clip
  reaches its end and persists per frame (`ApplyExtendedGads` adds position and
  pre-multiplies orientation); `blend_gad` instead averages weighted records
  and slerps identity→rotation.  `113900.cut` Lloyd moves from base
  `(9.605,-7.156)` to `(9.870,-7.381)` at t=2.5 and `(9.871,-9.213)` at t=3.5.
  The playback sample applies GAD before the stage transform, so the digest
  carries the moved world position/orientation.
* **Walkmesh snapping** (`ActionSnapToWalkmesh`, type 38, category 30):
  `Update` (`0x007DCD50`) reads the actor's world position, calls
  `Actor::SnapToWalkmesh` (`0x007DA4F0`) and applies the z delta to the
  placement.  `SnapToWalkmesh` runs `TraceGroundHeight` (`0x007D8EB0`) with
  range 2.0 and, if that misses, 100000: a downward ray from
  `(x, y, z + range)` with mask `0x24`, discarding hits whose mask high byte has
  bit 0 set, keeping the maximum hit z.  `ActionJumpToPlace::Update`
  (`0x007DC720`) calls the same snap once when it resolves, at category 10
  before GAD (20); `ActionSnapToWalkmesh` runs after GAD (30) and before shake
  (50).  The sampler takes the host's down-trace as `ground_height(x, y,
  ceiling)` (highest collision triangle at/below ceiling; Python
  `collision_scene.height_at`, native `height_below`), tries ceiling `z + 2.0`
  then `z + 100000.0`, and leaves the pose unchanged when the trace misses (the
  engine's failed trace or absent physics scene).  A 300-cut sample has 1,736
  type-38 tracks, 1,727 of them active `0..1e10`.  The viewer's `.phy`
  trace now applies query mask `0x24` and the `collisionMask & 0x01000000` hit
  filter (phase 44.13; `.opf` static-scene triangles stay unfiltered).  The
  `basePosition` bookkeeping in `ActionSnapToWalkmesh::Update` is still not
  reproduced: the sampled frame result (the grounded z) is what is modeled.
* **ActionShake (type 20)** runs at category 50 (after placement/animation).
  Its constructor builds three 100 Hz noise tables from `start`/`stop`, the
  seed (`0x15e3`), frequency (`0x15e4`), noise type (`0x15e5`), correlated
  (`0x15e6`), roughness (`0x15e7`) and ramps (`0x15e8`/`0x15e9`) via
  `CutsceneShake_MakeNoise` (`FreeFunctions.cpp`), then scales table `i` by
  `EvalCurve(i, j * 0.01)`.  The generator uses the MSVC CRT `rand()` LCG
  (`state = state * 214013 + 2531011`, `(state >> 16) & 0x7fff`): type 0 is
  uniform noise (optionally Gaussian-smoothed), type 1 is a single octave
  (`persistence 0`, `octaves 0`), type 2 is
  `octaves = clamp(3, 100, int(log2(1 / (frequency * 0.01))) + 1)` with
  `persistence = roughness`; each octave is cosine-interpolated at 100 Hz.
  `Update` samples integer index `int(tLocal / 0.01)` while `tLocal <= stop -
  start`: type 1 post-multiplies the actor's stage-local orientation by
  `FromYawPitchRoll(yaw, pitch, roll)` (and adds the delta to the
  conversation camera turn offset), type 2 adds the xyz delta to the
  stage-local position.  Example `100334.cut` camera shake peaks at 0.080 rad
  (t=53.34); `100082.cut` Primary Camera seed 100082 / freq 0.6 / type 1 /
  ramps 0.5 has local orientation delta `(0.0002162, 0.0001442, 0.0002883)`
  at t=1.0 and `(-0.0003612, -0.0002406, -0.0004814)` at t=5.0.
* **Additive animations**: `.ani` has `AnimationIsAdditive` (`0xFAB`) and
  `AnimationIsOverride` (`0xFAC`).  Clips with `isAdditive != 0` (e.g.
  `mh.po_l_arm_07.ani`, `mh_o.eyelids.ani`, `mh_o.eyejitter.ani`) store pose
  deltas near identity and must be **composed** onto the current pose, not
  substituted: `ComposeAdditiveRotation` does `q = Slerp(identity, delta,
  weight) * q` (`ExportValue::ComposeAdditiveRotation` in decomp), translations
  add `delta * weight`.  `ActionPlayAnimation` sets
  `isOverrideOrAdditive = IsOverride(clip) || IsAdditive(clip)` and such clips
  do not contribute to `animationWeightSum`.  Applying `po_l_arm_07` as an
  absolute rotation replaced the pose's shoulder quaternion with a delta near
  identity, straightening the arm overhead (the ballet-arm defect); additive
  layers must be applied after all non-additive layers.
* **Speak lines**: `ActionSpeakLine` (23) carries the line string id
  (`0x16`, resolved through the talk tables), `lipsync_set` (`0x15BA`) and
  `vo_bank` (`0x15BB`); it is active while `start <= t <= end`.  The sample
  carries `speak_strref`, `speak_lipsync_set` and `speak_vo_bank` per actor
  (included in the digest); the renderer logs the active line and can draw it
  as a subtitle.  Voice playback and lip-sync face animation are not applied
  yet (the engine's `ActionSpeakLine` drives the facial animation player with
  the lipsync set).
* **Actor visibility**: `ActionChangeVisibility` (32) carries a `visible`
  flag (`0x1630`, 0/1).  `Update` calls `actor->SetVisible(visible)`; `Reset`
  restores the mapped creature's active state (or true for an unmapped actor).
  Cut files express toggles as instant events (`start == end`, e.g.
  `107028_kill_zevran.cut`: OWNER hidden at 0.54, shown at 7.37; a prop hidden
  at 0.0, shown at 2.25, hidden again at 6.62), so the state at time `t` is
  the last event with `start <= t + 1e-4` (default visible).  The sample
  carries `visible` per actor (in the digest); the renderer skips drawing
  invisible cut actors and logs `visible=0/1`.
* **Screen frame-buffer effects** (`ActionFrameBufferEffect`, 19): a track has
  a named effect (`0x1591`, e.g. `da_dof`, `da_colorfade`, `da_bloom`), named
  parameters (`name`, `curve_index`, `vector_index`, default value) and curves.
  `Update(dt, tLocal)` evaluates each key's curve or default, sets the effect's
  `effect_time` runtime to `tLocal` (time since the track start), and enables
  the effect only when the actor is the master actor or the active camera actor
  (`actor->master || cameraActor == actor`).  `da_colorfade.ffx.xml`
  (`packages/core/data/global.rim`) declares `StartColour`/`EndColour` (RGBA)
  and `TimeToFade`; the end-frame `LinearFade` writes the colour
  `lerp(StartColour, EndColour, clamp(tLocal / TimeToFade))` with its alpha
  over the backbuffer.  Cuts express fade-in as alpha 1→0 black (e.g.
  `117920_irving_fade_in.cut`, t=0 opaque black, t=0.75 half, t=1.5 clear) and
  fade-out as alpha 0→1 black over the final seconds (`117581_fade_out.cut`).
  The playback sample carries `fade_active` and the evaluated RGBA colour,
  included in the digest.
* **Camera-rig look-at amendments** (`ActionJumpToCamera::PlaceStageCamera`
  `0x007DEAF0`, DAODecomp `594ba3be`): after the stage transform,
  `looking_at_type` (`11009`) chooses how the rig is corrected.  Look-at
  actor search is `CutscenePlayer::FindActorJumpedToPlaceAt` (`0x007D0360`):
  walk scene actors and their tracks, keep `type == 25` with matching target
  while `cameraTrack.start >= track.start && track.end >= best` (best starts 0,
  updated to `track.end`), returning the latest match.
  * **2 — `ApplyLookAtPitch` (`0x007DE220`):** requires both a source actor
    (place `looking_from` `11006`) and target actor (place
    `looking_at_primary` `11007`).  `dz = camera.z - sourceWorld.z`,
    `dz = (dz * sourceHeight/1.75 - dz) + sourceGround`, `targetOffset =
    targetHeight - 1.75 + targetGround`, project `targetWorld - camera` onto
    the camera world Y axis to get the horizontal distance, `angle =
    atan((targetOffset - dz) / distance)`, camera `z += dz` and
    `orientation = FromAxisAngle(worldX, angle) * orientation`.  World place
    positions are stage transforms of the `PLAC` positions; `sourceGround` /
    `targetGround` are `Action::GetGroundDelta` (`0x007DC890`): snapped place
    world z minus authored world z (0 when the trace misses).
  * **1/3 — `ApplyLookAtHeight` (`0x007DE060`):** average over primary and
    secondary places (`looking_at_secondary` `11008`, space-split tokens) that
    have a JumpToPlace actor at the camera start: `placeGround` plus, for type
    1, `actorHeight - 1.75`; add the average to camera z so the camera sits at
    the target eye level.  Type 3 uses ground only.
  * `Actor::GetHeight` (`0x007CE5E0`) = appearance height from
    `CAppearance::SizeFromAprBase` (`0x00748A40`), columns `10038` (male) /
    `10039` (female) of `apr_base.gda` (inferred from the values: human
    1.75/1.68, elf 1.60/1.55, dwarf 1.426, dog 1.338, ogre 3.03; hash
    columns `0x0dd1f4c1` / `0x1b23d645`), fallback **1.75** when no appearance
    record exists.
  * A 120-cut sample of 119 resolved `JumpToCamera` rigs has `looking_at_type`
    `{0: 67, 1: 16, 2: 15, 3: 21}`; the sampler takes an optional
    `actor_height` callback (default 1.75) and the ground trace; `115952.cut`
    t=1 has a type-2 rig (`from pc`, `primary teagan`) whose camera drops from
    `z=4.7086` to `3.9990` and pitches when both ground and look-at run.
* **Camera FOV pipeline (confirmed)**: `CutscenePlayer::GetCameraView` returns
  `outFov = viewFov / camera->GetAspectRatio()`; `CameraRig::GetCutsceneCameraView`
  copies that into `fieldOfViewDegrees`; `CClientExoApp` calls
  `renderer->SetFieldOfView(fieldOfViewDegrees)` and
  `PerspectiveCamera::BuildProjection` calls `PerspectiveFovRH(fovY, aspect)`.
  The `.cut`/`.stg` FOV values are therefore **horizontal degrees** and the
  engine's vertical FOV is the linear `hfov / aspect` (not the geometrically
  exact `2 atan(tan(hfov/2) / aspect)`; at 16:9 FOV 28 the engine uses 15.75°
  vertical vs 16.02° exact).  The renderer now uses the engine's conversion.
* **Active camera**: `MakeActiveCamera` (11) events on any actor switch the
  camera to the actor with `0x1451 == 0x15ea`; the last event with
  `start <= t + 1e-4` wins.  Its FOV is the active `CameraFOV` (13) curve 0,
  overridden by the active `JumpToCamera` rig's FOV (`11003`) when that action
  is running (category 10 runs after category 0); 45° when none applies.
  In `113900.cut`, MASTER has events `0→3`, `3.0→5`, `3.95→3`:
  - Primary Camera (id 3) has `JumpToCamera` target `lloyd_pc_mcu` active
    `0..3.54`: rig pos `(2.145,-0.794,1.166)`, FOV 28.  Through the stage it
    maps to a medium close-up of Lloyd's front (about 3.6 m away).
  - After 3.54 the Primary Camera falls back to its own curves
    (`cam_flee` position `(-10.793,-0.936,0.146)`, FOV 35 after t=3.64), the
    wide shot.
  - Secondary Camera (id 5) has `JumpToCamera` target `cam_pc` active all the
    time: rig pos `(-3,-1,1.776)`, FOV 25, an over-the-shoulder close shot.
* **Cut actor template resolution**: `CutActor.template` (`0x1452` =
  `CutsceneActorModelResRef`) is `tools_null` for role actors (`PLAYER`,
  `OWNER`, `HENCHMAN n`) and for many cut-only NPCs; a non-empty value is a
  **model** resref (e.g. `fxa_bloodslice_c`, `plc_arrow_01`,
  `PLC_DoorLgDwf_01_0`, 253 of 2,435 actors in a 200-cut scan), not a `.utc`.
  `CutActor.creature` (`0x1458` = `CutsceneActorCreatureResRef`) is the
  creature `.utc` used when no mapped object/model binds; in `418933.cut` the
  dead hurlock actors carry tags like `hurlock_lsword_dead` with
  `creature = hurlock_lsword`. A `<role>:<template>` tag names a creature
  template directly (`HENCH:gen00fl_dog` → `gen00fl_dog.utc`), and 586 actors'
  full tag resolves a `.utc`.  Tags are **not unique**: `100306.cut` has three
  `urn110cr_chantry_guard` actors at distinct positions, so bindings must be
  per tag occurrence, not a name→single-actor map.
* **Actor::Bind model order** (`src/Conversation/Cutscene.cpp:6880`,
  `CutscenePlayer::Bind`): mapped `mappingTag` object first; then non-empty
  `modelResRef` (`CreateModelNode`, `CreateModelNodeFromFile` when
  `crustTarget != -1`); else non-empty `creatureResRef` assembled through
  `CAppearance::LoadFromCreatureTemplate` + `BuildAppearanceModel` +
  `EquipWeaponModel` for slots 3 and 4. The viewer (phase 44.15) now falls
  back to `creatureResRef + .utc` after mapping/role/template attempts, so
  cut-only creature variants whose tag differs from the template
  (`hurlock_lsword_dead` → `hurlock_lsword`) render. Static `modelResRef`
  actors (VFX/props/doors) are spawned as static model bodies in phase 44.17;
  VFX templates such as `fxa_bloodslice_c` / `fxm_bld_splatter_p` /
  `fxa_bloodmid_c` have `.mmh` submeshes 0 and `.msh` chunks 0, so they yield
  no drawable geometry (their runtime effect is not a static model mesh).
* **Animation clips**: active `PlayAnimation` (4) with `start<=t<=stop`
  evaluates curve 0 as weight `clamp(v/100, 0, 1)` and
  `clip_time = speed * clamp(t-start, 0, stop-start-0.001) + offset`.  The clip
  name (`0x1518`) is a node name of the cut's `.cub`;
  `mh.cb_dagger_kill__1 → mh.cb_dagger_kill.ani` etc. (verified: 46/46 type-4
  names in three sampled cuts exist as `.cub` node names).

## Oracle and port

* Python: `src/dao_port/cutscene.py` (extended reader), `stage.py` (`.stg`),
  `curve.py` (evaluation), `cutscene_playback.py` (sampling + digest).
* C++: `cutscene.hpp/.cpp`, `stage.hpp/.cpp`, `curve.hpp/.cpp`,
  `cutscene_playback.hpp/.cpp`, tool `native/tools/dao-cutplay.cpp`.
* Digest contract: canonical little-endian bytes for `.cut` and `.stg`; the
  playback sample hashes camera id/pose/FOV and per-actor id/tag/pose/clips with
  floats quantized to 1e-5 so libm rounding cannot diverge.
* Validation: `compare_cutscene.py` 120/120 cut digests, `compare_cutplay.py`
  150 cuts × 5 times + stage digests — 0 divergences, plus 2 cuts × 5 times
  with a collision ground trace (`--ground`) — 0 divergences.  Python tests in
  `tests/test_cutscene_playback.py` (448 passed / 17 skipped); native test
  `cutscene_playback_tests` (ctest 40/40).

## VO lip-sync: FaceFX (`.fxa` / `.fxe`) and `SpeakLine` / `AnimateFace`

Facts read from DAODecomp (GOG 1.05.13263.0):

* **Engine path.** `FacialAnimationManager` (`src/Animation/FacialAnimationManager.cpp`,
  singleton `0x00C39F30`, ctor `0x0084D7E0`) starts the FaceFX SDK (`Initialize`
  `0x0084C720`, extensions `.fxa` / `.fxe`), caches anim sets
  (`LoadAnimSet` `0x0084E1E0`, `LoadAnimSetInternal` `0x0084DEA0`,
  `LoadAnimSetFromResource` `0x0084DBA0`, `LoadAnimSetFromHandle` `0x0084E070`),
  answers `GetAnimDuration` (`0x0084E3F0`), creates per-actor players
  (`CreatePlayer` `0x0084D3A0`) and ticks them in `UpdatePlayers`
  (`0x0084CAF0`). `FacialAnimationPlayer::ApplyPose` is `0x0084F550`;
  `Object::GetFacialAnimationPlayer` is `0x0054F840`.
* **Asset record.** `.fxa` = FaceFX actor blueprint (`FxActor` v3: master bone
  list `FxMasterBoneList` v2 with `default_<bone>` records, compiled face graph
  `FxCompiledFaceGraph` v0 with node type / min / max / operation / links,
  phoneme map `FxPhonemeMap` v0). `.fxe` = animation set (`FxAnimSet` v6 with
  group, owning actor and `FxAnim` v6 entries holding `FxAnimCurve` v1 keys
  `(time, value, inSlope, outSlope)` and values). Both are BIOE archives version
  1710 with the class-version directory and string table also decoded by our
  readers. `FxCompiledFaceGraph::Update` evaluates node types (1 = link-fn node,
  2 = time, otherwise track value plus link sum/product/attenuation with
  linkFnType 9, clipped to `[minimum, maximum]`); `FxActorInstance::Tick` drives
  curve time and `ApplyPose` (engine axes: FaceFX z-up cm and `(w,x,y,z)`
  quaternions are converted to Y-up m and `(x,z,y,-w)`).
* **Skeleton binding.** `Object::SetFacialAnimationPlayer` (`src/Rendering/Object.cpp`,
  `0x0054F840` neighbourhood) walks the skeleton tree from the node named
  `Neck`: level 0 = descendants of `Neck` up to (not including) `headBase`;
  level 1 = `headBase` descendants up to `mouthBase`; level 2 = `mouthBase`
  and all descendants. A node binds when its name equals a FaceFX bone name
  with the `default_` prefix stripped. `fa_head_move` is the play level; only
  bones with level >= head move are driven. Morph head `.mmh` field **6248**
  (`hf_uhm_basa_0.mmh` -> `humanfemale.fxa`, `hm_uhm_basa_0.mmh` ->
  `humanmale.fxa`, `ef_uhm_basa_0.mmh` -> `elffemale.fxa`).
* **`ActionSpeakLine` (23)** ctor `0x007DC0D0`, `Update` `0x007CF840`:
  fields `0x15ba` lipsync set, `0x15bb` VO bank, `0x16` locstring strref,
  `0x15bc` `faHeadMove` byte, `0x15bd` `isTextOnly` byte. `stop` is forced to
  `1e10`, so the action fires once when `tLocal < 0.001 && tLocal - dt <= 0`
  (skip in seek mode). `Conversation::BuildVoiceOverName` (`0x007F2B70`)
  builds `<bank>/VO/<strref>` and picks suffix `_f` only when the **party
  leader** is female **and** `SoundManager::EventExists(base + "_f")`, else
  `_m`. Non-text-only lines load `LoadSoundProject(bank)`, resolve the voice
  event and `LoadAnimSet(<strref><suffix>)`; the facial group name is the same
  string. `FacialAnimationPlayer::PlayAnimation(set, group, soundEvent,
  faHeadMove, false)` couples the facial clock to the sound playback position;
  the curve position starts at `-startOffset` (`startOffset = abs(start_time)`
  when the anim starts negative; measured in the base set: `113410_m` starts at
  `-0.301667`, `113900_m` at `-0.271667`), so the **voice is heard** when the
  curve position reaches 0, i.e. `track.start - start_time` (0.3017 s after
  the line starts for `113410_m`). If no face player/anim set exists the voice
  starts at `track.start` instead. `isTextOnly` lines do neither.
* **`ActionAnimateFace` (44)** ctor `0x007DD1B0`, `Update` `0x007CE9A0`,
  `SetPaused` `0x007CE990`: `0x16` locstring strref, `0x15bc` head move; set
  and group are both `<strref>_m` (hard-coded `_m`), plays silently at the
  action start (same lead-in offset) and re-seeks on seek mode.
* **Corpus evidence.** Index has **17 `.fxa`** (e.g. `humanfemale.fxa` in
  `packages/core/data/chargen.rim` 48,270 B, `humanmale.fxa`, `elfmale.fxa`,
  `elffemale.fxa`, `dwarfmale.fxa`, `qunarimale.fxa`; addin V2.2
  `toolsface.erf` variants stay opaque) and **59,634 `.fxe`** (a 300-entry
  sample resolves all in
  `modules/single player/audio/vo/en-us/facialanimations/modulefacialanimations.erf`;
  addin sets sit in their own face archives). Loose VO banks are 2,449 `.fsb`
  + 2,417 `.fev` in `modules/single player/audio/vo/en-us/vo/` and addin
  directories. `113410_hannah_bless.cut` lines have `no_vo_in_game = 0`;
  `113900.cut` `arl150cr_lloyd` line `113900`: strref 113900, bank
  `arl150cr_lloyd`, head move 0. `.fxe` curves are phoneme/gesture names
  (`jawOpen`, `pucker`, `upperLipCurlOut`, `frownLeft/Right`,
  `lowerLipUpLeft/Right`, `upperLipDownLeft/Right`, `jawRotateDown/Up`,
  `O_mouth`, `sneerLeft/Right`, `tongueUP`, `smileLeft/Right`,
  `E_GESTURE_*`, `E_Angry_Squint`), each key curve paired with the owning actor
  name. `113410_m` has 51 curves, `owningActor = humanfemale`, group
  `113410_m`, `-0.301667`..`10.6817`; `113900_m` (8,727 B) has 46 curves,
  `owningActor = humanmale`, `-0.271667`..`3.76166`.
* **Sound dependency.** `SoundManager::EventExists` lives in the
  un-reversed `fev` event table (4,713/729 resolved family keys are the
  current FEV ceiling, phase 40); the viewer approximates `_f` existence by
  checking the loose FSB bank for a `<strref>_f.wav` sample. VO sample payloads
  are raw MP3 frames (`ff fb`/`ff f3` sync; `arl110cr_hannah.fsb` 3,731,424 B,
  `113410_m.wav` decodes to 513,792 stereo 48 kHz frames = 10.68 s, peak 16947).
* **File hashes for the recorded captures.** `humanfemale.fxa` container
  `packages/core/data/chargen.rim` sha256
  `baa84094078f4ac69d3221cf1735e8399bbdb883e68cecbf0a7e2c58bc7abefe`
  (entry sha256 `a1cfcbc1bf2c379b2786b11730f26a762b8a0720310bbaa0c2956a705171eb76`);
  `113410_m.fxe` and `113900_m.fxe` container
  `modules/single player/audio/vo/en-us/facialanimations/modulefacialanimations.erf`
  sha256 `de2f07dfb3db6d8f3e718f92f43ca81e909350bd5002b51cac025cb43df43577`
  (entry hashes `dd16801264f3a79f9ad699f98028aa1bff62f4d72c00f3851f9b39ca94f16302` /
  `be80e1d41865278760e2dc8ed603d7afaf812b5ab6f7d630da28e15014b4dda6`);
  `arl110cr_hannah.fsb` sha256
  `529400b9bc54ef160a56b6d66dbb33350f08d6dde44d8b5cb0d400201a5ffed5`,
  `arl110cr_hannah.fev` sha256
  `fbe95fa6082aed61f76ed4f8bc4194e7aa3139ff21dda4893be3dae96a4716b0`.

## Cut actor mapping tags (`.cut` `0x1450` -> `0x1462` mapping tag)

Read from DAODecomp:

* `Conversation::ResolveObjectTag(tag, ownerId, includeInactive, index, found)`
  (`src/Conversation/CConversation.cpp`, `0x007F2D80`):
  * `OWNER` -> `ownerId` (the conversation owner; `0xFFFFFFFF` when no
    conversation);
  * `PLAYER` -> party leader (`CCParty::leader`);
  * `HENCH:<resname>` (length > 9, starts with `HENCH`) -> scan
    `CCParty::activePartyIds` from index 1, return the first creature whose
    `tagText` equals `<resname>`;
  * `HENCHMAN <n>` -> active party slot `n` (`activePartyIds[n]`, or -1 when
    slot >= size, and -1 if it would be `ownerId`);
  * any other tag -> `CCCreature::FindNearestByTag` on the creature with
    `ownerId` (or the party leader when the owner is not a creature).
* `CutscenePlayer::ResolveTag` calls `ResolveObjectTag(tag, ownerId, 0, n,
  found)`. `CutscenePlayer::Bind()` (`src/Conversation/Cutscene.cpp`,
  `0x007E36B0`) first resolves `mappingTag` (`0x1462`) unless it starts with
  `HENCHMAN` (those consume `henchmanCounter` in order); a resolved live
  object is bound with `BindObjectToActor` (`0x007E30B0`) and its object id is
  added to `usedObjectIds`. An unresolved tag falls through to `modelResRef`
  (`0x1452`/template, a model node) or `creatureResRef` (`0x1458`, a `.utc`
  creature template assembled with appearance/weapons); a cut-only actor with
  empty resrefs and `tools_null` therefore stays unbound and draws no model.
  The viewer resolves the `creatureResRef` fallback since phase 44.15.
* `CutscenePlayer::MoveHenchmanActorsToEnd` (`0x007D7E00`) processes
  `HENCHMAN <n>` actors after the fixed cast, sorted by slot character.
* **Consequence:** the `113410_hannah_bless.cut` file contains actors for every
  possible companion (`gen00fl_alistair`, `gen00fl_leliana`, `gen00fl_loghain`,
  `gen00fl_morrigan`, `gen00fl_oghren`, `gen00fl_shale`, `gen00fl_sten`,
  `gen00fl_wynne`, `gen00fl_zevran`, `HENCH:gen00fl_dog`), all with
  `mappingTag = HENCH:<name>` and template `tools_null`. The engine only binds
  the ones in the loaded party's `activePartyIds`; the rest have no model and
  are invisible. The cut does not encode the active party; that is game state.
  The viewer therefore hides every `HENCH:`/`HENCHMAN` actor unless a
  `--cut-role` supplies a template (party selection is a future system).
* `OWNER` is the conversation owner, which is not stored in the `.cut` as a
  creature tag. The viewer approximates it by the **nearest active area
  creature** to the `OWNER` sampled world position, limited to 8 m; in
  `113410_hannah_bless.cut` that is `arl110cr_hannah` at 0.276 m (next closest
  creature > 1.7 m). In a 60-cut sample, 50 have an `OWNER` creature within
  8 m; cuts whose stage is displaced from the area creatures (e.g.
  `100954.cut` 37.9 m, `115952.cut` 9.8 m) do not identify the conversation
  owner reliably. A real conversation context (`CutscenePlayer::ownerId`) is
  needed for those; the cut scene viewer must not invent one.
* **Viewer cast context (phase 44.10):** the viewer accepts caller-supplied
  runtime context matching `Conversation::ResolveObjectTag`:
  * `--party <slot0>,<slot1>,...` = `CCParty::activePartyIds` in slot order
    (`<utc>` templates without `.utc`); slot 0 is the leader/PLAYER source
    unless `--player` overrides it. `HENCH:<resname>` scans slots `1..` and
    matches by the `.utc` `Tag` (falling back to the template resref when the
    tag is unavailable); `HENCHMAN <n>` uses slot `n`. If the area already
    places a creature with the companion tag, that area object is bound
    directly; otherwise a synthetic creature is spawned from the selected
    template. Unselected companions stay hidden. Computed tags are printed
    (`cut party N member(s): [i] tag=utc`).
  * `--owner <area tag|utc>` resolves the conversation owner explicitly:
    a matching area creature tag binds the owner object (with its real
    placement used for the distance log), otherwise a readable `.utc` spawns
    the owner template; an unresolvable explicit owner hides `OWNER` with an
    error message instead of falling back. Without `--owner` the previous
    nearest-area-creature (<= 8 m) approximation remains.
  * Verified on `113410_hannah_bless.cut`: `--party
    player_placeholder_human_m,gen00fl_alistair,gen00fl_dog --owner
    arl110cr_hannah` prints `cut map OWNER -> arl110cr_hannah (explicit owner
    0.276268 m)`, binds `HENCH:gen00fl_dog` and `gen00fl_alistair` to templates,
    hides the other 8 unselected companions, and renders 20 creatures (17 area
    + PLAYER + those two companions). `400105.cut` binds `HENCHMAN 1/2/3` to
    active-party slots 1/2/3 (`gen00fl_alistair`, `gen00fl_dog`,
    `gen00fl_leliana`).

## Ambient area creatures during cut playback

* The `.cut` file only lists cut actors; ambient `.are` creatures are not in the
  cut cast and are not driven by cut actions. In `arl110ar_chantry` the `.are`
  places **17** creatures: `arl110cr_teagan`, `arl100cr_tomas`,
  `arl110cr_hannah`, `arl110cr_kaitlyn`, `arl110cr_old_f_1`,
  `arl110cr_old_m_ambient1`, `arl110cr_child_f_1`, `arl110cr_child_m_1`,
  `arl110cr_villager_ambient1`, `arl110cr_villager_ambient2`, `arl140cr_bevin`,
  `arl100cr_murdock`, `arl110cr_child_m_2`, `arl110cr_child_f_2`,
  `arl110cr_old_f_2`, `lite_fite_widow_irenia`, `lite_red_jetta`. Only
  `arl110cr_hannah` is bound to the `113410_hannah_bless.cut` cast (mapped to
  `OWNER`); the other 16 are ambient scenery in the original frame.
* Viewer rule (phase 44.7): when `--cut` is active, every area creature that is
  not bound to a cut actor and whose tag is not a cut actor/anchor/hidden tag
  is still assembled at its `.are` position/orientation as an ambient live
  body. Ambient bodies keep their deterministic crowd idle clip
  (`idle_for(tag)` hash over `cs_crowd.idle01/crbck01/cridl01` with per-tag
  phase) and are never overwritten by the cut clip layers or LookAt layers;
  synthetic cut-role creatures and cut-tag/hidden actors stay excluded. They
  remain in world placement while cut actors follow the stage sample. In the
  `113410` t=2 frame one additional Chantry woman is visible behind Hannah
  (and a figure enters at the right edge); there is no T-pose or duplicate
  Hannah. Cut-specific ambient animations/scripts (e.g. kneeling/praying
  poses) use the creature's `AMBIENT_ANIM_PATTERN` (phase 44.8 below); the
  standing fallback is still the crowd idle hash.

## Ambient animation patterns (`.utc` `AMBIENT_ANIM_PATTERN`)

* Creature `.utc` templates carry `AMBIENT_ANIM_PATTERN` in their `VarTable`.
  In `arl110ar_chantry` the values are:
  `arl110cr_old_f_2` / `arl110cr_child_f_2` / `arl110cr_child_m_2` = **32**
  (`praying`), `arl110cr_child_f_1` / `arl110cr_child_m_1` = **23**
  (`sit_on_ground`), `arl110cr_old_f_1` = **62** (`interact_sit_chair`, row
  value `-1.99`), and most other creatures (including Hannah) = 0 (engine
  picks a standing pattern).
* `ambient_anim_patterns.gda` (`packages/core/data/2da.erf`) columns:
  row id, name, type, count, up to 13 float entries. The float's integer part
  (`floor(v + 1e-4)`) is an `anim_base.gda` row id; the small fractional part
  (`.01`, `.03`, `.99`, `-1.99` for the scripted chair pattern) is an
  unconfirmed modifier/delay and is ignored for clip selection. `anim_base.gda`
  row fields: col3 type (`5` = loop, `4` = transition/enter/exit, `1` =
  pause/pose), col4 animation tree name, col7 next anim id. `humanoid.anb`
  maps those tree names to `.ani` clips.
* Observed chains:
  - pattern 32 `praying` value `650.99` → anim 650 (`Crouch Pray Enter`,
    `ambcrpry_enter`, next 652) → **652** `Crouch Pray Loop`
    (`ambcrpry_loop`) → `mh.am_cr_pry_lp.ani`;
  - pattern 23 `sit_on_ground` value `921.99` → **921** `Sit ground loop`
    (`wi_sitground_lp`) → `mh.wi_sit_grnd_lp.ani`;
  - pattern 117 `Praying Loop` `652.01` → **652** → same praying loop;
  - pattern 8 `priest_blessing` `803.02` → 803 Enter → 805 `Priest Bless Loop`
    (`dgbls_loop`) → `mh.dg_bless_lp.ani`;
  - pattern 9 `crouching_praying_1` lists `1.01, 905.01, 650.01, 652.01,
    651.01, 650.01, 652.01, 651.01, 906.01`; selecting the first type-5 loop
    yields 652 as well.
* Viewer (phase 44.8): reads `AMBIENT_ANIM_PATTERN` from the `.utc` VarTable,
  loads `ambient_anim_patterns.gda`, `anim_base.gda` and base V2.0
  `humanoid.anb` (V2.2 addin copies skipped), follows each entry's `next`
  chain until a type-5 loop and plays that clip with the deterministic tag
  phase; patterns with no resolvable clip (e.g. 62 with `-1.99`) or 0 fall
  back to the crowd idle hash. At `113410` t=2 the old woman behind Hannah is
  now crouched/kneeling in the praying pose instead of standing; the other
  `sit_on_ground` children are seated. The fractional part of the pattern
  values is not yet interpreted beyond floor() for the anim id.
* Ambient bodies advance **with the cut timeline** (phase 44.9): each ambient
  body remembers its deterministic starting phase (`ambient_base_time`) and
  every cut refresh samples `animation_time = ambient_base_time + cut_time`
  (mod the clip length, with the loop fade), so stills, `--cut-frames` and
  interactive cut playback all move their idle/praying loops; interactive
  loop-around resets the cut time to 0 and therefore the ambient phase too.
  Earlier interactive cut playback skipped the normal `advance_animation(dt)`
  path, leaving ambient NPCs frozen even though cut actors animated.

## Head tracking (ActionHeadtracking, type 28) and engine LookAt

Read from DAODecomp (`src/Conversation/Cutscene.cpp`, `src/Animation/LookAt.cpp`,
`src/Animation/PartConfig.cpp`, `src/Animation/PartLookAtController.cpp`):

* `ActionHeadtracking::ActionHeadtracking` `0x007DA820`: `0x15f5` speed
  (float, default 1.0 when absent), `0x15f4` target actor id (dword, default
  `0xFFFFFFFF`), `0x15fc` realignStart and `0x15fd` realignCont (bytes, any
  nonzero is true); `lookAtTime` starts at 0 (`+0x34`).
* `ActionHeadtracking::Update` `0x007D0D00`: first active frame calls
  `LookAt::Enable`, `SetTurnSpeedMultiplier(turnSpeed)`, and if `realignStart`
  sets `realignWanted/realignSkipsToleranceTest/realignForced` and calls
  `Actor::RealignOrientation(start + tLocal)`; each frame resolves
  `FindActorById(targetActorId)` (self target becomes null), calls
  `other->GetModelPlacement(&position, 0, 0, realign)` (the other actor's eye
  hook placement) and `SetTargetPosition(hasTarget, &position)`. Timing uses
  `step = 1/fps` and `while (step + lookAtTime <= tLocal) { lookAtTime += step;
  lookAt->Apply(step, false); }`.
* Corpus probe (80 cuts, 693 type-28 tracks): speeds ~0.33..1.0 (average
  ~0.7), 6 tracks with realignStart=realignCont=255, 2 with realignStart=255;
  target ids are cut actor ids (e.g. `113410_hannah_bless.cut`: OWNER target
  -1 from 0.697 s, PLAYER target 6=OWNER from 0.998 s, `HENCH:gen00fl_dog`
  target 4=Camera3).
* LookAt part settings come from `look_at.gda` (`packages/core/data/2da.erf`,
  sha256 `5c09c04f2db51fa75454ad56328ad3247a303acdba6aab5b79ace891342cad89`):
  row 0 Eyes, row 1 Head, row 2 Body. `PartConfig::Load` (`0x007F5C40`) reads
  the columns by hash: `0xe7e6a1ac` centreRow, `0xbdcc8db6` upRow,
  `0x351a7c8` downRow, `0xdb26d384` minSpeed, `0xb5a85ae` maxSpeed,
  `0xd7c2bef0` slowCos, `0x2f08bee7` fastCos, `0x7e06fd39` maxAllowedYaw,
  `0xdd4f889a` maxAllowedPitch, `0x926b199e` minAnimYaw, `0xa4877bf`
  maxAnimYaw, `0xdaf76ae3` minAnimPitch, `0xc04d2885` maxAnimPitch.
  All angles are degrees converted with `3.14159f/180`; slow/fast are
  half-angle cosines; allowed yaw/pitch are clamped to `[0, maxAnim]` and
  `[0, -minAnim]`.
  Observed rows:
  - Eyes: centre/up/down anim ids 12/13/14, min/max speed 360/360, slow/fast
    10/25, allowed yaw/pitch 20/10;
  - Head: ids 4/5/6, speed 20..200, slow/fast 20/55, allowed yaw/pitch 45/10,
    clip yaw/pitch range -45..45;
  - Body: ids 7/8/9, speed 96..96, slow/fast 10/25, allowed yaw/pitch 45/30.
* `anim_base.gda` (`packages/core/data/2da.erf`, sha256
  `2f8094bd41d99a9d9b7b8cf5b32e36735a69c9631493083c4b06116d0abcf822`) maps
  anim ids to names (`0x7a398af9`): 4..9 Look [Body] Center/Up/Down,
  12..14 Look Eyes Center/Up/Down. The humanoid overlay tree named by
  `apr_base.gda` column `0x4375dac6` is `humanoid_overlay.anb`
  (`packages/core/data/anims.erf`; base V2.0 copy sha256
  `957380c87f6ed86cf9f7dce2a4ed63fb8a217a03183a266f14082555e9e4ddd2`; the
  V2.2 addin candidates are never read) and loads these nodes/clips:
  - `lookcenter` -> `mh_o.headmid.ani` (`002a54a0...`), `lookup` ->
    `mh_o.headhigh.ani` (`9f017b8b...`), `lookdown` ->
    `mh_o.headlow.ani` (`bea2f677...`); additive, 6.0 s, channels
    `head_rotation`, `neck1_rotation`, `neck_rotation` (this is the real head
    controller, so torso bones do **not** move);
  - `lookeyescenter` -> `mh_o.eyemid.ani` (`815b9477...`), `lookeyesup` ->
    `mh_o.eyehigh.ani` (`80881827...`), `lookeyesdown` ->
    `mh_o.eyelow.ani` (`c3a410c1...`); additive, 6.0333 s, channels
    `eye_left_rotation`, `eye_right_rotation`;
  - there is no `lookbodycenter/up/down` node in `humanoid_overlay.anb`, so
    the Body controller still has no clips (`HasAnimationById` false), while
    Head and Eyes do. (An earlier implementation mistakenly used
    `humanoid_ranged_overlay.anb`'s `mh_c.b_look*` clips, which animate
    `lowerback/chest/chest1/chest2_rotation` and rotated the whole torso; the
    overlay is now resolved to the real `humanoid_overlay.anb`.)
* `PartLookAtController::Update` (`0x007F53E0`): clamps the target quaternion's
  yaw/pitch to `TurnLimit` (mix of allowed pitch/yaw by axis Z weight); picks
  angular speed by dot4(rotation, target) mapped between fastCos/slowCos and
  min/max speed, keeping the previous speed as a floor; steps by
  `newSpeed*dt` around `normalize(cross(rotation.GetYAxis, q.GetYAxis))`, or
  snaps to q when the remaining angle is within the step; clamps yaw/pitch to
  the clip range; computes centre=1-up (pitch>0) or 1-down (pitch<=0) and
  `time = sweepLength * (yaw-minAnimYaw)/(maxAnimYaw-minAnimYaw) + 1/30`.
  `NormalizedToClipTime` (`0x007F53C0`) and `StartClips` (`0x007F5A20`) use
  `sweepLength = centreLengthMs*0.001 - 1/30` (5.9667 s for the 6.0 s head
  clips, 6.0 s for the 6.0333 s eye clips).
* `LookAt::Apply` (`0x006CA990`) applies body (followBody=0), head
  (followHead=1), eyes (followEyes=1): each `ApplyPart` multiplies the target
  quaternion by the inverse of the controller rotation; `LookAt::Enable`
  (`0x006CAB00`) sets state 1, recomputes the target and resets speeds.
* `LookAt::RecomputeTargetRotation` (`0x006CA250`): direction = targetEye -
  ownEye; `world = FromYawPitchRoll(ToAngle(dir), Elevation(dir), 0)`
  (`ToAngle = atan2(-x, y)`, `Elevation = atan2(z, horizontal)`, Y-forward Z-up);
  `targetRotation = conjugate(eyeOrientation) * world`. Eye placement
  (`LookAt::GetModelEyePlacement` line 217) uses crust hook id **5**
  (`LookAt::GetModelEyePlacement` 0x006CA450; `Object::FindCrustHookNode`
  0x00547D20), then fallback **6**, then **1**. Crust hooks are `.mmh` object
  nodes with field 6235 = hook id (e.g. `CrustHook1`, `CrustHook2`): hook 5 is
  attached to skeleton node `Head` with local field 6047 trsl
  `(0.10297, -0.01896, ~0)`; hook 1 lives on a body part (`Chest1`). The
  skeleton `eyeLookAt`/`eyeLookAtBase` nodes are not the eye hook: they sit
  `0.736 m` in front of the model (`(0, 0.736, 1.738)`) and using them as the
  eye placed both actors' eyes almost on top of each other, reversing the
  target direction (head looked away from the speaker).
* Viewer implementation (phase 44.6): `native/tools/dao-area-view.cpp` loads
  `look_at.gda`/`anim_base.gda`, the base V2.0 `humanoid_overlay.anb` and the
  six additive `mh_o.head*` / `mh_o.eye*` clips, binds the layers to the
  skeleton (head/neck and eye bones), derives eye placement from model crust
  hook 5 (then 6, then 1; parsed from `.mmh` field 6235 with its parent node
  transform), reproduces the smoothing/weights and 1/fps substep timing, and
  for arbitrary still/cut-frame times replays the cut from t=0 to match the
  LookAt state. The V2.2 addin copies of `humanoid_overlay.anb` stay opaque;
  the loader picks the first non-V2.2 candidate. At `113410_hannah_bless.cut`
  t=2 the player target is 8.56° yaw left / 7.2° pitch down (toward Hannah), the
  hook eye is `(-10.133,1.118,1.795)` against Hannah's
  `(-11.255,1.503,1.645)`, and the posed head points at `(-0.938,0.322,-0.125)`
  vs the target direction `(-0.938,0.322,-0.125)`; head/neck turn while the
  torso/shoulders stay upright.
* The canonical playback encoding gained optional headtrack fields
  (active flag, target id, turn speed, realign flags) in both Python and C++;
  digest constants quoted in phase 44.1–44.5 are historical (pre-44.6).

## Conversation camera turn offset handoff (category 50, phase 44.11)

Read from DAODecomp `src/Conversation/Cutscene.cpp`:
* `CutscenePlayer::conversationTurnOffset` (`+0x180`) is copied from
  `Conversation::cameraTurnOffset` in `Conversation::MakeLineCutscene`
  (`src/Conversation/CConversation.cpp:857`).
* `Actor::UpdateBetweenCategories(fromCategory, toCategory, time)` runs when
  `fromCategory < 50 && toCategory >= 50`; after the optional `cameraTarget`
  orientation block, if `player->cameraActor == this && player->conversation`:
  it zeroes `conversation->cameraTurnOffset`, and while `time <= 3.0` sets
  `offset = (1 - time/3) * player->conversationTurnOffset`, post-multiplies
  the actor's stage-local orientation by `FromYawPitchRoll(offset.x, offset.y,
  offset.z)`, and stores `conversation->cameraTurnOffset = offset`.
  `ActionShake::Update` (`shake_type == 1`) then adds its sampled delta to
  that conversation offset when the active camera actor is shaking.
* Sampler (phase 44.11): optional input `conversation_turn_offset` (degrees,
  default zero) and output `conversation_camera_turn_offset` = scaled input
  while `t <= 3.0` + active shake type-1 deltas on the active camera actor.
  The camera actor's orientation applies the scaled input before shake.
  Canonical playback digest appends the 3 quantized values after `camera_fov`
  in lockstep Python/C++. Viewer and `dao-cutplay` accept
  `--conversation-turn-offset x,y,z`; `--verbose` prints `turnOffset`.
* `cameraTarget` (`0x1459`) was zero/-1 in a 300-cut scan, so its category-50
  orientation block is not observable in the sampled corpus. A real
  conversation runtime to feed/consume the turn offset is still future.

## Head-tracking eye-orientation realignment (realignStart / realignCont, phase 44.12)

Read from DAODecomp `src/Conversation/Cutscene.cpp`:
* `Actor::UpdateBetweenCategories` at category 20 (`fromCategory <= 20 &&
  toCategory > 20`) calls `GetLookAt()`; if `pose == -1 && previousPose != -1 &&
  time < 0.0001` it resets to neutral, clears `eyeOffsetRotation`, and sets
  `realignWanted/realignSkipsToleranceTest/realignForced`. If
  `HasHeadtrackingAction()` (`0x007D09C0`, true if any type-28 action exists):
  `time < 0.0001` sets `realignWanted = true`, `realignForced = true`, and when
  `player->state == 5` also `realignSkipsToleranceTest = true`;
  `HasRealignContAt(time)` (`0x007D0A50`) sets `realignWanted = true` for any
  active type-28 action with `realignCont`; then `RealignOrientation(time)`.
* `Actor::RealignOrientation` (`0x007D0B20`): `realignNow = realignForced ||
  (time >= nextRealignTime && periodicRealignment)` (`periodicRealignment` is
  false by default, so cut playback uses forced only); if
  `movedThisStep && !realignNow` clears `realignWanted`; passes
  `third = realignWanted ? &offset : null` into `GetModelPlacement`. If
  `!realignSkipsToleranceTest && !realigned`, compares
  `fabs(Dot4(newOffset, eyeOffsetRotation))` against
  `cos(10° * 0.017453279346227646 / 2)` and skips accepting when the existing
  offset is within the 10° tolerance; `realigned = third != null`;
  `SetEyePlacement` stores the accepted `eyeOffsetRotation` and sets dirty.
* **Correction (phase 44.13):** `Actor::Advance` clears `realignWanted`,
  `realignSkipsToleranceTest` and `realignForced` at the start of every frame
  before iterating actions; they are not sticky across frames. Only a
  `realignCont` active track re-sets `realignWanted` each frame, `realignStart`
  sets all three for the action's first frame, and `time < 0.0001` sets them
  on the first frame. The viewer now resets the flags per `drive_cut_lookat_at`
  frame (recorded after the initial sticky implementation).
* `LookAt::GetModelEyePlacement` (`src/Animation/LookAt.cpp:217`) computes the
  eye offset from the eye hook world rotation:
  `outUp = conj(eyeRotation=objectOrientation) * hookWorldRotation *
  s_modelEyeRotation * conj(headController.rotation)`, where
  `s_modelEyeRotation = FromYawPitchRoll(-180, 0, -90)`. In the skeleton's
  model space `hookWorldRotation` is `parentWorldRotation * hookLocalRotation`;
  the `.mmh` `crst` hook local rotation is field 6048 (quaternionf x,y,z,w,
  alongside field 6047 translation). For `hm_uhm_basa_0.mmh` the rest `Head`
  world rotation times `s_modelEyeRotation` is identity, which confirms the
  axes/order.
* `ActionHeadtracking::Update` (`0x007D0D00`): on `firstFrame`, after
  `Enable`/`SetTurnSpeedMultiplier`, `realignStart` sets
  `realignWanted = true`, `realignSkipsToleranceTest = true`,
  `realignForced = true`, then calls `RealignOrientation(start + tLocal)`.
  Target placement comes from the target actor's `GetModelPlacement`; substeps
  call `LookAt::Apply(step, false)` at the cut FPS and set `movedThisStep = 1`.
* Viewer implementation (phase 44.12): `dao-area-view.cpp` parses hook rotation
  (6048), stores `eye_hook_model_rotation` from each posed skeleton parent,
  keeps per-LookAt `eye_offset_rotation`/realign flags, resets the flags at the
  start of each simulated frame (matching `Actor::Advance`), runs the
  category-20 realign boundary for every actor with a type-28 track (including
  the initial t=0 update and active `realignCont` windows), applies
  `realignStart` at action start, and sets
  `eye_orientation = actorOrientation * eyeOffsetRotation` before
  `RecomputeTargetRotation`. `DAO_LOOKAT_DEBUG` prints the realign state/offset.
  Verified on `113410_hannah_bless.cut` (PLAYER offset after t=0 update
  `(-0.0209, 0.0147, 0.0045, 0.9997)` stays constant with no realign flags)
  and `400668_friend_leaves.cut` (PLAYER/OWNER/coa100cr_nidafriend with
  realignStart+realignCont=255 update each frame); frames render normally in
  software and Vulkan.
* CLI fix: `--party` without a value now reports the expected comma-separated
  active-party syntax instead of being treated as an unknown argument.

## Cutscene walkmesh trace collision mask (phase 44.13)

Read from DAODecomp `src/Conversation/Cutscene.cpp:4287`
(`Actor::TraceGroundHeight`, `0x007D8EB0`) and
`src/Physics/PhysicsScene.cpp:2513` (`PhysicsScene::RaycastAllRay`,
`0x0082E830`):
* `TraceGroundHeight` casts down from `(x, y, z + range)` with
  `RaycastAllRay(..., mask = 0x24, 0)`, keeps the highest hit, and discards
  hits where `GetFlagByte(hit->collisionMask) & 1` (i.e. `collisionMask`
  bit `0x01000000` is set). `SetQueryMask` puts the query mask into
  `NxGroupsMask.bits0` (other bits zero).
* Measured over 400 non-`_ll`/`_lc` `.phy` entries (504 shapes): masks are
  `0x82002020` ×278 (selected by `0x24`, high flag 0), `0x80010000` ×168
  (not selected by `0x24`), `0x81000002` ×47 (character bit `0x2`, high flag
  `0x01000000` set), `0x80000100` ×11 (not selected). The viewer's
  `append_phy_soup` now applies `(mask & 0x24) != 0 && (mask & 0x01000000) == 0`
  instead of the old `(mask & (0x20 | 0x10000)) != 0`, which wrongly included
  the 168 `0x80010000` shapes. `.opf` static-scene soup remains unfiltered
  because its XML `group` is not mapped to these collision-mask bits; record
  that as the remaining trace-filter gap.

## Interactive `da_colorfade` presentation (phase 44.14)

- Still/frames applied the sampled `da_colorfade` colour by blending the
  resolved RGBA surface (`apply_cut_color_fade`), but interactive cut playback
  never applied it, and the Vulkan presenting path never returns a surface at
  all (`resolve()` is empty; the swapchain image is blitted directly). Added
  `draw_cut_fade_overlay`: a fullscreen blended unlit quad drawn through the
  backend (`Blend::Alpha`, `depth_test=false`, solid texture tinted by the
  sampled RGBA), so interactive cut playback now honors the fade on both
  software and present/Vulkan paths. Still offscreen frames keep using the
  surface blend.
- Verified on `404587.cut` (`stb200ar_blackmarsh_fade`; `da_colorfade` track
  8.13 s → ∞, StartColour `(0,0,0,0)` to EndColour `(0,0,0,1)` over 1.89 s):
  interactive software at t=9.4 renders a black frame
  (`native/build/scratch/fade_inter.bmp`); sampler fade values unchanged.
- `ctest` 41/41, `pytest` 453 passed / 17 skipped, `compare_cutplay --limit 30`
  0 mismatches.

## OrientationFollowsCurve + Curve::SlopeAt (phase 44.16)

- Facts from DAODecomp `src/Conversation/Cutscene.cpp`:
  `EC::Cutscene::Curve::SlopeAt` (`0x007D2760`) clamps `t` to the first/last
  vertex time, segment index is the first vertex (from 1) whose time >= `t`
  minus one, returns 0 when the segment is `<= 1e-6` (`Math::EPSILON`) or
  `count <= 1`; transition kind 0 = `Bezier::DerivativeAt(points, t) / seg`
  (`0x007CCF90`: `(3-12s+9s²)p1y + p0y(6s-3s²-3) + p2y(6s-9s²) + p3y(3s²)` at
  `s = SolveParameter(points, t)`), kind 1 = `(v2-v1)/seg`, default 0.
  The Bezier branch ignores the `seg` time directly in the derivative, exactly
  as decompiled.
- `ActionMoveSpline::Update` (type 17) evaluates `SlopeAt` on curves 0..2 at
  `start + tLocal` and stores `travelSlope`; the value persists after the
  spline ends. `ActionOrientationFollowsCurve::Update` (type 39, category 13)
  calls `SetStageLocalOrientation(Quaternion::FromYawPitchRoll(
  Vector3::ToAngle(travelSlope), 0, 0), 1)`, where
  `ToAngle(x,y,z) = atan2(-x, y) * 180/3.14159` degrees.
- Implemented in `src/dao_port/curve.py` (`slope_at`) and
  `native/src/world/curve.cpp` (`curve_slope_at`), then wired into
  `_actor_placement`/`actor_placement` before GAD animation (category 13 < 20),
  in lockstep Python/native so the canonical digest matches.

## Cut weapon models (`ActionDrawWeapon` / `EquipWeaponModel`, phase 44.20)

- `.utc` `Equip_ItemList` entries: struct `type_id` is the GFF3
  `INVENTORY_SLOT_*` id (0 main, 1 offhand, 2 ranged ammo, 6 boots, etc.);
  `CAppearance::SlotOfInventorySlot` maps 0 → appearance slot 3 (main weapon),
  1/2 → slot 4 (offhand). Entries carrying `SetNumber` 1 are the alternate
  weapon set and skipped by `CAppearance::LoadFromCreatureTemplate`; primary
  entries have `SetNumber` absent or 0 (e.g. `hurlock_lsword` has longsword
  SetNumber 0 and longbow SetNumber 1).
- `EquipWeaponModel` 0x006A4E00 resolves a weapon slot through
  `Items::GetVariationModelName(baseItem, variation)` →
  `baseitems.gda`/variation table row: the model is
  `w_<slot>_<code><suffix>_0.mmh` (no race/gender prefix), e.g. item
  `gen_im_wep_mel_lsw_drk` variation 7 → `longsword_variation.gda` row 7
  `lsw`/`dss`/`a` → `w_lsw_dssa_0.mmh`; shield
  `gen_im_arm_shd_lrg_drk` → `lround_shield_variation.gda` row 3 →
  `w_shd_dsla_0.mmh`. Item tag families: `wep` token `lsw/gsw/lbw/sbw/cbw/
  mce|mac/mal/dgr/axe/bax|gax/stf/wnd` → corresponding `*_variation.gda`;
  `arm_shd` `lrg/kit/twr/sml` → shield variation tables.
- `ActionDrawWeapon` (41) updates every frame while active, calling
  `AttachSlot(3/4, columnHash)`; drawn column hashes are `0x48859b70` (main)
  and `0x9cc4a4af` (off), sheathed `0x7083f7d4` / `0xa4c2c80b`. The former
  values come from `baseitems.gda` (`g_rules->GetInt(6, baseItem, hash)`) and
  are not yet parsed generically; the viewer resolves node ids through
  `weaponparts.gda` (row 14 `Prop01` right hand, row 15 `Prop02` left hand) and
  draws main/off weapons when the latest type-41 track with `start <= t` has
  drawMain/drawOff non-zero. Sheathed placement/attachment is not implemented
  (weapons stay hidden when no drawn action applies).
- Implemented in `native/tools/dao-area-view.cpp`: `spawn_cut_weapons` parses
  the template `.utc` / item `.uti`, resolves the variation row/mesh, builds a
  static `ActorBody`, and `setup_cut_bodies_base` / `apply_cut_bodies_with_lookat`
  set visibility from the parent's type-41 tracks and world =
  `parent.world * parent.cut_node_world(Prop01|Prop02)`. Verified `418933.cut`
  at t=0.5: 11 hurlock weapon meshes spawn (longsword/mace/axe/longbow/shield
  `w_lsw_dssa_0`, `w_mce_dsmca_0`, `w_axe_ax01a_0`, `w_lbw_dslba_0`,
  `w_shd_dsla_0`) and attach with visible=1 at the expected hand heights;
  frame `native/build/scratch/weapons_cut.bmp`.

## LinkToActor (27) static-model attachment (phase 44.19)

- Facts from DAODecomp `ActionLinkToActor::Update` (0x007D1A40) and
  `ActionLinkToActor::Unlink` (0x007D??): `name` is resolved from
  `nodeId` through `g_rules` table `0x5b` (`weaponparts.gda` in the install:
  GDA row id 14 → column `0x90028895` = `Prop01` "right hand", row 15 →
  `Prop02` "left hand"; row 4 left hip `Prop05`, row 7 right hip `Prop12`,
  etc.). An empty `name` targets the root node. `useOffset == false` attaches
  the child object directly to the target actor's `ObjectNode`; when
  `useOffset` is set (cut state 5) it keeps the stage-local offset relative to
  `originPos`/`originOri` and copies the node's world transform into the
  actor every update. `tLocal >= stop - start` detaches.
- `418933.cut` `plc_arrow_01` has two type-27 tracks: 0.0–0.18 → actor id 20
  (`hurlock_lbow_axe`, node 14 `Prop01`) and 0.32→∞ → actor id 26
  (`hurlock_mace_dead2`, node 14 `Prop01`. The viewer now keeps model-space
  skeleton node matrices from `apply_cut_layers` and draws linked static
  models at `parent.world * node_world` (debug `DAO_CUT_DEBUG=1` prints
  `cut link ... -> actor ... node ...`). Verified logs at t=0.1 (actor 20)
  and t=0.4 (actor 26).

## Cub animation playback flags and looping pose clips (phase 44.18)

- `.cub` node fields (GFF4 `AnimationTreeNode*`, DAODecomp
  `AnimationTreeBuilder::FillGff` 0x00817EB0 / `include/Animation/AnimationTree.h`):
  `0xfb8` name, `0xfb9` clip, `0xfba` weight, `0xfbb` playback flags (bit 0 =
  NoLoop), `0xfbc` first child, `0xfbd` child count, `0xfbe` parent index. The
  legacy `links` tuple in `cub.py`/`cub.cpp` is the same four ints
  (`0xfbb..0xfbe`), so digests stay unchanged; `playback_flags` is now parsed
  explicitly (`ModelAnimationTree::IsLooping` 0x00813CA0: `(flags & 1) == 0`).
- `EC::Cutscene::Actor::UpdatePose` (0x007D6140) passes an unbounded
  `clipTime = (t - transitionLength - transitionDelay) * poseSpeed` to
  `SetAnimationTime`; the animation tree's `Entry::SetTime` (0x00813670)
  converts seconds to a 16-bit normalized playhead, so looping nodes wrap.
  `113410_hannah_bless.cut` OWNER has `pose = 27`, `pose_speed = 1.44747`,
  `pose_27 -> mh.dg_bless_lp.ani` (length 4.1 s, playback flags 0 => loop,
  loop period 2.83 s) and `transition_0_27 -> mh.dg_bless_en.ani`; the viewer
  previously clamped the pose sample at 4.1 s so the body froze at 2.83 s
  while LookAt/eyejitter kept the head moving. `apply_cut_body_layers` now
  wraps clip time modulo length for looping nodes (flags bit 0 clear) and
  clamps NoLoop nodes.

## Face tint-mask palette (phase 44.22)

`Face.mat.xml` (`ParameterSet CommonFace`) defines `mml_vTintMaskColours` as
10 `Vector4f` entries. Entries 0/1 are the diffuse/specular **opacities** for
the four mask channels (R,G,B,A); entries 2..9 are interleaved diffuse/spec
colour pairs per channel: R lips (2/3), G eye shadow (4/5), B blush (6/7),
A skin (8/9). `uh_hed_maka_0t.dds` (512×512) stores those weights: R = lips,
G = eyelid/eye shadow, B = cheeks/blush, A = exposed skin mask (RGB identity
verified on the texture; A covers the face/ear/neck islands).

The `.mor` `FaceM1` node carries `mml_vTintMaskColours`; e.g. Hannah has
opacities `[0,0,0,1]` (skin only, skin diffuse `(0.94,0.86,0.66)` which
matches `t1_skn_003` field 14006) while NPCs carry makeup values such as
`df_bdc100cr_amb_f_1`: diffuse opacities `[0.68,0.74,0.86,1]`, lip
diffuse `(0.93,0.23,0.61)`, eye shadow `(0.89,0.44,0.49)`, blush
`(0.80,0.42,0.45)`. The old viewer path treated the face mask's *red* channel
as the clothing-style skin weight and tinted it with the global skin colour,
which both missed lip/eye/blush tints and put skin colour on the lips.

## Room character lights (`_lc.mmh` / `_ll.mmh`) and actor lighting (phase 44.29)

Moving actors were still shaded with the viewer's old camera-relative headlight
`0.25 + 0.75*max(0, view_normal.z)`; interiors bake their lighting into the
room lightmap atlas, but characters are lit dynamically. Every environment
room layout (`.rml`) also places light hierarchies:

- `<env>_N_lc.mmh` — static point lights (`nplt`) with
  `MMHNodeLightAffectDomain = 1`: `Char_ambient1`, `Char_bounce1`,
  `Char_sun1`. Hrt201d room 8/10/11/12 examples: colour vectors
  `Char_ambient1 [0.0315,0.0385,0.0945]`, `Char_bounce1 [0.532,0.336,0.168]`,
  `Char_sun1 [0.52,0.572,0.793]` (room 8) / `[0.585,0.611,0.715]` (rooms 11/12),
  radius/reach `600`, `isStatic=1`, version 0. Child `trsl` offsets are
  distant around the room (e.g. room 8 ±90..140 units), which makes the
  three lights behave almost like directional warm/cool side lights.
- `<env>_N_ll.mmh` — level lights (`nplt` with `affectDomain=2`: lamp radius
  6 / bounce radius 6) and one `nalt` ambient light (room 10
  `[0.225,0.225,0.2475]`), which the engine's `LightManagerDefault::AddObject`
  inserts into the `ambient` group (used by figures as well when
  `ChooseForMoving` chooses ambient).

The engine registers (`LightState::Fill`): three static point lights at
`lightParams` position registers 0/5/7, colour registers 1/6/8 (xyz = colour *
intensity * slot weight, w=reach), dynamic at 9/10 and 11/12, sun
direction/colour at 2/3, ambient at 4. `ChooseForMoving` selects up to three
`figureStatic` lights per actor by `intensity * (reach - distance)` (version 0)
with room visibility filtering.

The viewer now parses `nplt` domain-1 static lights from each room `_lc`
hierarchy and the `nalt` ambient from `_ll` into per-room
`CharacterLightSet`s, picks the set whose anchor (the `_lc` model world
origin) is nearest the actor, and fills `DrawItem.world` / `world_lit` /
`WorldLighting`. Both backends evaluate the lights in world space: software
per-vertex in `render.cpp` (`N·L * clamp(1 - distance/reach)` + ambient +
sun), Vulkan in the vertex shader from a per-draw uniform block (3 point
lights, ambient, sun, world matrix). `PlayerBody` (walk mode) and every
`ActorBody` (cut/ambient actors) use this block; room geometry keeps its baked
lightmap. Software/Vulkan frames verified (`hannah_lit2.bmp`: warm candle key
vs cooler ambient sides on faces/clothing; `walk_light_sw.bmp` / `vk_lights.bmp`
for the origin player).

Limitations/unverified: the exact room membership and shader falloff are
resolved in phase 44.30 below; (1) the shader computes specular and face BSSRDF
terms we still do not evaluate; (2) `_ll` level lights (affectDomain 2) are not
yet applied to props/placeables; the decomp `ChooseForLevel` algorithm is
recorded in 44.30.

## Decomp/shader answers: room membership and exact light falloff (phase 44.30)

The previous phase had two guesses that DAODecomp and the shipped shaders
resolve:

### Room membership (`CCObject::UpdateRoom` -> `CCArea::RoomAt`)

`CCObject::UpdateRoom` (`src/Game/CCObject.cpp`) computes `p = position +
(0,0,GetHeight(0))` and calls `area->RoomAt(&p)`. `CCArea::RoomAt` forwards to
`EC::ChunkManager::RoomAt`, which inherits `IAreaLayout::RoomAt`
(`src/World/IAreaLayout.cpp:580`): raycast from `(x, y, z + 2.0)` in direction
`(0,0,-1)` with mask `0x20`; iterate the collision results and return the first
with `id != -1` and `!IsFlag()` mapped through `GetRoomById(id)`; if none hit,
return the layout chunk. Collision actor room ids come from the room model's
`roomId` (`CRoom::roomId`, set from ARL `EnvRoomID` field 3031; see
`IAreaLayout::Load` interior branch and `ChunkManager::LoadInteriorRooms`).
`CCObject::SetRoom` copies `room->roomId` to `CCObject::roomId`, which the
renderer uses in `LightManagerDefault::ChooseForMoving` (`mesh->GetRoomId()`).

The viewer now stores `ARL EnvRoomID` on every collision-soup triangle and
raycasts the same 2 m downward window (`CollisionSoup::room_at`). `.phy` room
collision is mostly convex boxes: `append_phy_soup` now tessellates
`ShapeKind::box` back into 12 triangles (half extents, matching
`world_builder.cpp`), otherwise the floor was missing from the soup and the
raycast returned no room. For the `bhn100ar_castle_cousland` walk start
`(-39.4262,-4.55476,0.05)` the result is room id 4 (`hrt201d_4.rml`), replacing
the earlier nearest-`_lc`-anchor guess room 8.

### Exact point-light attenuation (`ch1.psh` / `face0.psh`)

The shaders are D3D9 `ps_3_0` bytecode directly inside
`packages/core/data/shaders.erf` entries (`ch1.psh.fxo` sha256
`75aa3eb4c9d8bec78b868ee7b9796bef686e67fbf5fdbca334c99607f0067a02`;
`face0.psh.fxo` sha256
`86c62cb2cdc192a557512e44ed56e1c8adb8e06efbc8ea8c802c8a8cfc6dabb3`).
Disassembling them shows the per-light loop for static registers c0/c1,
c5/c6, c7/c8 and dynamic c9/c11:

```
d   = length(lightPos - worldPos)          // rsq, rcp
t   = saturate(d / reach)                  // rcp cX.w, mul_sat
q   = fract(0.25 * t + 0.5)                // mad 0.25,0.5; frc
a   = 2*pi*q - pi = (pi/2) * t             // mad 2pi,-pi
att = cos(a)^2                             // sincos; mul x,x
NdotL = max(dot(N, normalize(lightPos - worldPos)), 0)
diffuse += lightColour.rgb * (NdotL * att)
```

`LightState::Fill` writes position `(x,y,z,Reach)` and colour
`lightColour * light->intensity * flickerMultiplier * slotWeight`; `b0`/`b1`/
`b2` gate dynamic/static lights and `b3` gates the sun (`Ndot(-sunDir)`,
`c2`/`c3`). Both backends now use `cos^2(pi/2 * saturate(d/reach))` instead of
the linear `1 - d/reach` guess. The ch1 shader also evaluates a Blinn
specular term (`pow(NdotH, exponent)` times the same attenuation and light
colour); our diffuse-only path still omits that term.

### Ambient and level lights

`LightManagerDefault::ChooseForMoving` is called with `chooseAmbient=false`
(`ChooseLightsOf`, `src/Rendering/LightManagerDefault.cpp:1134`), so moving
actors do **not** receive `_ll`'s `nalt` ambient via `ambientGroup`.
`LightState::Fill` adds `renderContext->ambientColor`, which `Renderer.cpp:172`
sets to `0.0` (only `0.2` at lowest graphics detail), plus any selected
`ambientGroup` lights. The previous phase's use of the `_ll` `nalt` ambient on
actors was therefore wrong; actor ambient is now zero. `nalt` remains useful
for level objects: `AddObject` puts static point lights with `affectDomain !=
1` into `levelStatic`, dynamic ones into `levelDynamic`, light type 2 into
`ambient`, and `ChooseForLevel` (lines 784-860) chooses `levelStatic`,
`levelDynamic`, `ambient` only when the owner has flag `0x10000`, and probes,
using the room and other-room ids. Applying `levelStatic` to props/placeables
is still pending, but the exact selection path is now recorded.

`face.mat.xml`/`character.mat.xml` also expose skin parameters (not yet all
implemented): `g_vAmbientMult 0.5`, `g_vScatterData [1,0.2,0.2,0.2]`,
`SkinLighting_AttenuateLights 1`, `g_fBaseMultiplier`, `g_fRimPower`, and
`mml_vFalloffParams` (`character` `0.65 10 1.5 1.5`, `face` `0 0 2 1`, the
rim/specular falloff parameters; not the point-light attenuation above).

## Character-creator preset morphs (`.mop`) and the default origin player (phase 44.28)

`chargenmorphcfg.xml` lists the head presets: the first human/elf/dwarf males
are `HM_CPS_P01.mop`, `EM_CPS_P01.mop`, `DM_CPS_P01.mop` (all in
`packages/core/data/chargen.rim`). These `.mop` files use a compressed GFF4
layout: top-level `0x59d8`/`0x59d9` hold the same mesh/tint lists as `.mor`,
then `0x59e6` is a list of scalar overrides (23009 node, 23010 parameter,
23011 flattened index, 23012 float), `0x59e7` vector4 overrides (23009,
23010, 23011, 23013 vec4), `0x59ee` texture overrides (23019 node, 23020
parameter, 23021 value) and `0x59ea` face-shape modifiers (23016 target,
23017 weight). Defaults are `face.mat.xml`'s `mml_vTintMaskColours`
(entries 0/1 black zero, 2..9 white) and zeroed age/facial-hair arrays; scalar
`mml_vTintMaskColours` indices are flattened components, e.g. index 3 sets
entry 0 alpha, index 7 entry 1 alpha.

`HM_CPS_P01.mop` (matched against the original Human Noble screenshot):
meshes `HM_UHM_BASa_0`, `hm_uem_basa_0`, `hm_har_hb4a_0`, `hm_ulm_basa_0`;
tints `t1_skn_001`, `t3_eye_grn`, `t3_har_dbr`; FaceM1 diffuse
`uh_hed_dwfa_0d`, age `uh_hed_elfa_0d`, age weight 0.72, facial-hair colour
`(0.16,0.06,0.04)`, brow weights `(0,0,1,0)` (channel B eyebrow mask), beard
weights `(0,0.72,0,0.57)` (G soul patch + A cheek/sideburn stubble), no
moustache. This matches the original's fair skin, dark auburn swept hair,
dark eyebrows, clean upper lip, chin tuft and jaw/cheek stubble.

The `.mor` fallback `hm_gen_player.mor` is a generic placeholder (light-brown
parted `hm_har_hc2a` hair, goatee/moustache) and does **not** match the
original origin default. `dao-game` now passes the first race preset to
`dao-area-view --player-morph` (human noble/mage `HM_CPS_P01.mop`, elf
`EM_CPS_P01.mop`, dwarf `DM_CPS_P01.mop`), and `build_player_body` reads
`.mop` presets through the same morph-face pipeline. Face-shape morph targets
(`0x59ea`) are recorded but not yet applied; that remains for the character
creator.

## Walk-mode player face pipeline (phase 44.27)

`dao-game` launches `dao-area-view --player <utc> --interactive`, whose walking
player is built by the separate `PlayerBody`/`build_player_body` path rather
than the cut/ambient `ActorBody` path. That path only applied whole-material
tints, so the player in a `--player` walk scene had no `.mor` face palette,
age diffuse, eyebrow/stubble mask or face normal-map shading (`nobrow.jpg`
showed a smooth blank brow on the walk-mode player).

The `.mor` face layers were extracted into shared helpers (`FaceShadeInputs`,
`face_shade_from_morph`, `bake_morph_face_texture`, `apply_morph_face_normal_map`,
`is_face_material_name`) and `build_player_body` now uses them: age diffuse
blend, `mml_vTintMaskColours` skin/lip/eye/blush palette, `uh_hed_stb_0t`
eyebrow/beard mask with the row-120 split, and DXT5nm base/age normal-map
vertex-normal perturbation. Per-body baked textures are owned by
`PlayerBody::morph_textures` (`unique_ptr`, stable addresses), and the
clothing-style alpha skin-mask path is disabled for palette-baked faces to
avoid double tinting. Verified on `bhn100ar_castle_cousland` with
`--player player_placeholder_human_m`: `DAO_MORPH_DEBUG` logs
`player face uh_hed_masa palette=1 hair=1`, and `walk_player_brows2.bmp`
shows eyebrows on the walk-mode player.

## `.dds` suffix fix and brows loading (phase 44.26)

The `dds_name` helper used while loading morph textures compared the last
four characters against `"dds"`, but an existing suffix is `".dds"`, so
`uh_hed_stb_0t.dds` became `uh_hed_stb_0t.dds.dds`. The stubble load therefore
failed for every character without a `.mor` `mml_tBrowStubble` override, and
the brow/beard overlay silently never ran (despite `facial_hair_active=1`).
With the comparison fixed to `".dds"`, `load_dds_resource` loads
`uh_hed_stb_0t.dds` (512×512), the overlay runs (`DAO_MORPH_DEBUG` logs
`face hair ... loaded=1`), and material-bound face normal maps with an
explicit `.dds` also load instead of being skipped. The row split from phase
44.25 remains (`sy <= 120` brows, `> 120` beard/stubble).

## Skin tint mask channel and brow/beard region split (phase 44.25)

The `Character.mat` family's `mml_tTintMask` texture uses **RGB as clothing dye
masks** and **alpha as the exposed-skin tint weight** (the fourth tint pairing
in `Face.mat.xml`: "4th colour pairing is meant specifically for skin
tinting"). Examples: `pf_rob_mora_0t.dds` has RGB all zero and alpha painting
the hand, chest/neckline and small exposed-skin islands; `pf_cth_coma_0t.dds`
has coloured garment panels in RGB; `uh_hed_maka_0t.dds` has lips/eye
shadow/blush in RGB and the skin mask in alpha. The software and Vulkan
`tint_mask` branches previously sampled **R**, so clothing with R=0
(`pf_rob_mora_0t` = Morrigan) never received the body skin tint while the face
got its `.mor` palette, producing the pale-body / differently coloured
head-and-neck mismatch across NPCs. Both branches now sample **alpha**
(software `render.cpp` `mask[3]`; Vulkan `dao_simple.frag` `.a`).

`uh_hed_stb_0t` packs each of its four channels with an eyebrow stroke region
in rows 83–120 and a lower beard-region mask (R jaw/chin U rows 256–361, G
small central patch rows 277–305, B mustache rows 205–277, A sideburn/cheek
rows 121–414). Applying the brow weights to the whole channel also painted
Morrigan's G-channel lower patch as a ghost moustache/soul patch. The viewer
now uses `sy <= 120` for the eyebrow weight vector and `sy > 120` for the
beard/stubble weight vector.

Verified on `113410_hannah_bless.cut` at 5 s with Morrigan in the party:
face/neck vs exposed chest/arms/hands match again (`morrigan_fix2.bmp`;
`DAO_MORPH_DEBUG=1` prints parsed hair weights/colours). Remaining skin work:
per-pixel normal maps, specular/BSSRDF shading, brow normal map and full
clothing dye tint mapping.

## Face normal maps: DXT5nm decode and vertex-normal perturbation (phase 44.24)

DAO PC normal maps are DXT5 (`phase 9/21`): the tangent-space X component is
in the **alpha** channel, Y is the grayscale RGB channel (R/G/B decode nearly
equal, with R==B from RGB565 quantisation), and Z is reconstructed. Decoding
to ordinary RGB uses `x = A/127.5 - 1`, `y = G/127.5 - 1`,
`z = sqrt(1 - x² - y²)`. Decoding as RGB directly turned `uh_hed_olda_0n`
into a dark, mottled face (`hannah_normals.bmp`); DXT5nm decoding fixed it
(`hannah_normals2.bmp`).

`FaceM1` `mml_tNormalMap` (or the `.mor` `mml_tNormalMap` override, e.g.
Hannah `uh_hed_elfa_0n`) and `mml_tAgeNormalMap` (`uh_hed_olda_0n`) are loaded
per actor; the age map is blended in vector space by `face_age_weight` and
renormalized. The viewer computes per-vertex tangents from the face batch's
triangle positions/UVs, orthogonalizes T/B against the vertex normal, samples
the normal map at each vertex's UV, and writes the perturbed normal back into
`Vertex.nx/ny/nz`. Both backends evaluate lighting from the view-space vertex
normal, so this gives the face normal detail a real shading response without a
vertex-format or shader change (`apply_vertex_normal_map`,
`unpack_dxt5nm_normal`). Limitation: it is per-vertex, not per-pixel; tangent
attributes/per-pixel sampling, the brow/stubble normal map
(`mml_tBrowStubbleNormal`), specular/BSSRDF skin shading and the remaining
`Face.mat` parameters are still open.

## Facial hair: eyebrows and stubble (phase 44.23)

`Face.mat.xml` declares `g_vFacialHairWeights` (2 `Vector4f`: first = eyebrow
weights, second = beard/stubble weights), `g_vFacialHairColour`, and
`mml_tBrowStubble` (default face materials bind `uh_hed_stb_0t.dds`, 512×512
RGBA). `uh_hed_stb_0t` is a channel-packed hair mask: all channels carry
eyebrow strokes, R carries the jaw/chin beard U, G a central lip/chin patch,
B the mustache arch, and A the cheek/sideburn/jaw stubble. `.mor` weights
pick which channels form the brows and facial hair, e.g. Hannah brow
`[0,0,0.82,0]` beard `[0,0,0,0]`; Alistair brow `[0,0.69,0,0]` beard
`[0.59,0.64,0,0]`; Duncan brow `[0,0,1,0]` beard `[0,0,1,1]`.

Viewer implementation (phase 44.23): `read_head_morph` parses
`g_vFacialHairColour` and `g_vFacialHairWeights` plus any
`mml_tBrowStubble` override. `ActorBody::finalize` (after age diffuse and
tint-mask palette) samples the stubble mask at the face texture resolution,
computes `brow = Σ mask[c] * browWeight[c]` and
`beard = Σ mask[c] * beardWeight[c]`, clamps their sum, and linearly blends
the face diffuse toward `g_vFacialHairColour * 255` by that mask. Verified on
`113410` at 5 s: men and Hannah have natural matching eyebrows with no
inverted/white mask artifacts (`hannah_hair.bmp`, `DAO_MORPH_DEBUG=1` logs
`hair=1`). Brow/stubble normal maps (`uh_hed_stb_0n` etc.) and strand
shading are still ignored.

Viewer implementation (phase 44.22): `read_head_morph` reads
`mml_vTintMaskColours`; `ActorBody::finalize` bakes the palette into the
per-actor face diffuse texture for `_hed` materials:
`factor = 1 + (diffuseColour_c - 1) * (mask_c/255 * opacity_c)` per channel,
then clears `item.tint_mask`/sets white tint so the clothing-style path does
not double-apply. `hannah_palette.bmp` verified at 5 s with no artifacts
(`DAO_MORPH_DEBUG=1` logs `palette=1`). Specular colours/opacities are not
rendered yet (flat diffuse-only lighting); facial-hair/stubble and age normal
maps remain open.

## Area floor, creature heads and aged face maps (phase 44.21)

Three defects exposed by the 418933 Kal'Hirol smith cut and 113410 Hannah's
blessing were traced to data-resolution and material rules:

- **Missing environment floor (`ltl400d`).** The 17 `.rml` rooms name 3,596
  model placements. For `dfi_floor_02_0.mmh` (and the other `dfi_*` floor/
  wall/roof meshes) four containers tie: `Addins/dao_prc_gib/core/data/...`
  and `Addins/dao_prc_gib/module/...` and `Addins/dao_prc_str/module/...`
  (all opaque `V2.2`, payload starts `0x31 0x7f ...`, not `GFF`) and
  `packages/core_ep1/data/modelhierarchies.erf` (`V2.0`, payload starts
  `GFF V4.0PC`). The old ordering picked the opaque Addins copy, so
  `parse_mmh` failed with `missing GFF signature` (2,954 of 3,596 placements
  missing; only 540 drawn). `candidate_order` now ranks readable non-V2.2
  candidates before opaque V2.2 copies (port fallback, not an engine rule);
  `ltl400d` then loads 2,752 models (172 unique) and the floor is continuous
  in `native/build/scratch/floor_fixed.bmp`. Also `ResourceManager::
  read_resolution` in C++ now calls `read_entry_payload` (zlib inflate) like
  the Python oracle, instead of raw stored bytes.
- **Headless hurlocks (`apr_base.gda` Head).** `apr_base` row 16
  (`Hurlock - Normal`, body `CN_BDY_HLKa`) carries `0x2742` = `HED_DHLa`.
  `HED_*` is not always the decapitation stub: `HED_DCPa` (human rows) is the
  stump, while `HED_DHLa`/`HED_DGLa` name pre-baked creature heads
  `cn_hed_dhla_0.mmh` / `cn_hed_dgla_0.mmh`. The viewer and `assemble_body`
  now append `cn_hed_<code>_0.mmh` for non-`dcp` `HED_*` when the resource
  resolves. `418933` logs `cn_hed_dhla_0.mmh` on every hurlock and
  `heads_fixed.bmp` shows heads attached.
- **Smooth young face on Hannah.** `hf_arl110cr_hannah.mor` node `FaceM1`
  (morph field `23002`, material texture list `0x59dc`, vector list `0x59dd`)
  overrides the face material's textures: `mml_tDiffuse =
  uh_hed_elfa_0d`, `mml_tNormalMap = uh_hed_elfa_0n`,
  `mml_tAgeDiffuseMap = uh_hed_olda_0d`,
  `mml_tAgeNormalMap = uh_hed_olda_0n`; `mml_fAgeBlendWeight` (6 vectors) has
  nonzero components at vector 2 alpha `0.63` and vector 5 alpha `0.51`
  (sum 1.14). `uh_hed_olda_0d` is the aged face diffuse (forehead/eye/mouth
  wrinkles, jowls, age spots); blending it into the base texture by the
  clamped sum of the blend-weight components (Viewer) gives Hannah the
  aged look. `hannah_aged_hd.bmp` verified at 5 s; the user confirmed she
  reads older. Remaining face-shader effects (age normal map, skin scattering
  BSSRDF, facial hair/stubble, tattoo/makeup tint-mask channels) are not yet
  rendered.

## Recorded unknowns

- Exact layering/category precedence when several actions write the same
  property beyond the implemented JumpToPlace(10) < Animation/GAD(20) <
  Shake(50) ordering (category-50 conversation camera turn offset is sampled
  since phase 44.11); the sampler does not sort arbitrary categories in
  general.
- `da_dof`/`da_bloom` frame-buffer effects are parsed but not rendered;
  `da_colorfade` is implemented. Their `.ffx.xml`/`.fxo` assets exist in the
  install but DAODecomp has no frame-buffer/shader renderer implementation to
  port 1:1. Head tracking (28) is implemented (phase 44.6) with the real
  `humanoid_overlay.anb` head/neck and eye clips; its
  `realignStart`/`realignCont` actor eye-orientation realignment is implemented
  in phase 44.12 (hook rotation field 6048, eyeOffsetRotation, category-20
  boundary, 10° tolerance and forced sticky realign); without a crust hook the
  viewer falls back to skeleton `eyeLookAt`/`eyeLookAtBase` rather than the
  engine's false return (actor position).
* Voice playback, lip-sync/facial animation (`ActionSpeakLine` 23 / `AnimateFace`
  44 with FaceFX `.fxe`/`.fxa`) are implemented in the viewer (phase 44.4);
  `_f` suffix existence uses an FSB sample-presence proxy for the un-decoded
  FEV event table.
* Extraction of the `.fxe` assets: all index entries are readable V2.0 in the
  base installation; V2.2 addin `face.erf`/`toolsface.erf` entries stay
  opaque per the DLC rule.
- `ActionSnapToWalkmesh` (type 38) and `JumpToPlace` walkmesh snap use a
  caller-supplied triangle-soup down-trace; the `.phy` path now applies the
  engine query mask `0x24` and high-byte `0x01000000` hit filter (phase 44.13),
  while the `.opf` static-scene soup still contributes all its triangles
  because its XML group is not mapped to those mask bits.
- Camera-rig look-at amendments are implemented from `ApplyLookAtPitch` /
  `ApplyLookAtHeight` with an optional actor-height callback defaulting to the
  engine fallback 1.75; the viewer supplies appearance-row heights (the
  10038/10039 column assignment is inferred from the values).
- GAD `henchmanActor` first-rotation and blend-GAD edge cases are approximated
  (all sampled cut tracks use `blend_gad == 0`).
- Camera view axis is local `+Y`, confirmed by the rendered framings; FOV
  conversion (`viewFov / aspect` as vertical FOV) is confirmed from the engine
  pipeline.

## Phase 44.31 — dialogue line cut scenes (walk-mode integration)

### Observed facts from shipped data

- `.dlg` line field `12211` (`ConversationLineCut`) is a generic container whose
  field `0` is a struct labelled `CUT ` (embedded CutScene) or `CUTR` (a
  cutscene resref in field `12210` `ConversationLineCutResRef`). The embedded
  struct carries the same CutScene fields as a `.cut` file: `5000`
  `CutsceneRunTime`, `5007` `CutsceneBlendtree` (a `.dlb` or `.cub` `ANBT V1.0`
  blend tree, not always named `.cub`), `5017` `CutsceneStageResRef` (the `.stg`
  resource), `5200` actors/tracks.
- Line fields `12100` `ConversationStageName` (ARE `StageList` tag) and `12104`
  `ConversationStageAtCurrentLocation` (byte). The stage tag is not the `.stg`
  resref: `bhn100cr_father.dlg` line 0 has stage name `bhn200st_father` while
  its stage resource is `bhn200st_father_1.stg`; `bhn100cr_arlhowe.dlg` line 0
  has stage name/resource `bhn100cr_arlhowe`.
- Examples (extracted from the real install, payload SHA-256):
  `bhn100cr_father.dlg` `c97c2c13...4789f` line 0: embedded cut, stage
  `bhn200st_father_1.stg`, blend tree `bhn100cr_father.dlb`
  (`a81d841a...b5dc`), runtime 2.78333 s, actors `MASTER`, `Primary Camera`,
  `bhn100cr_mother`, `OWNER`, `PLAYER`, `HENCH:gen00fl_dog`;
  `bhn100cr_arlhowe.dlg` `cbeb8999...60b3` line 0: embedded cut, stage
  `bhn100cr_arlhowe.stg`, runtime 0.9333 s. `bhn200st_father_1.stg`
  `5b22bfa8...0dee4` has places `node3_mother`, `node2_father`, `node1_player`,
  `dog` and camera `cam3_1_1` (FOV 25).
- The `bhn100cr_father` line-0 cut targets `bhn200ar_castle_after_siege`'s
  stage list (`bhn200st_father` at `(-70.96, 45.42, 3.0)`); the same dialogue
  is also placed in `bhn100ar_castle_cousland`, whose `StageList` has no
  `bhn200st_father` entry. `SetStageByTag` would fail for that line in Castle
  Cousland; the viewer therefore skips a named line cut that is not placed in
  the current area.

### Engine rules (DAODecomp, GOG 1.05.13263.0)

- `CConversation::MakeLineCutscene` (`src/Conversation/CConversation.cpp:830`)
  creates a `CutscenePlayer`: if `GetLineCutResRef(line)` is non-empty it loads
  `<resref>.cut`; otherwise it reads the embedded cut struct from the line and
  names the player from the line's `strref`. It sets owner/conversation/line/
  `conversationTurnOffset`, `holdAtEnd=true`, `yieldWhileBinding=false`,
  blocking load, and stage settings:
  `SetStageAtCurrentLocation(GetLineStageAtCurrentLocation(line))`; if true,
  `SetStageSpeaker(LineSpeaker(line))` and releases non-speaker/non-player
  participants.
- `GameModeDialog.cpp:802` (`CutscenePlayer::SetStageByTag` caller) passes
  `GetLineStageName(line)` (field 12100), then starts the cut and sets the
  line timer to `runTime` (`CutsceneRunTime`), unless the no-VO path applies.
- `CutscenePlayer::SetStageByTag` (`src/Conversation/Cutscene.cpp:2860`) with
  `stageAtCurrentLocation`: stage position is the speaking participant's
  position; direction is `normalize(partyLeader.position - speaker.position)`
  and rotation is `Quaternion::FromAxisAngle(Z, ToAngle(direction))` where
  `Vector3::ToAngle(v) = atan2(-v.x, v.y)` in radians (angle passes through
  degrees and back to radians). Without it: `CCArea::FindNearestNamedEntry(tag,
  leaderPosition)` matches `StageList.Tag` and uses the entry position /
  `q.GetYAxis()` direction via the same `ToAngle`/`FromAxisAngle` conversion.
  The `.stg` resource itself is `CutsceneStageResRef` (5017).
- Cut line poses come from the line's blend tree `.dlb`/`.cub`
  (`CutsceneBlendtree` 5007); `pose_35` / `pose_36` etc. are required for
  kneeling/crouched staging (the `bhn200st_father_1` close-up camera is
  waist-height because the actors are posed down). `.dlb` and `.cub` are both
  `ANBT V1.0` GFF4 blend trees.
- Lighting: walking creatures use `ChooseForMoving` (figure lights, affectDomain
  1 from `_lc`), while cutscene actors are level objects whose `ChooseForLevel`
  path picks `levelStatic` lights (affectDomain != 1, normally from the room's
  `_ll`) plus optional room ambient (`_ll` `nalt`). This is an implementation
  inference from the light tables and visual verification, not yet confirmed
  against a render-flag capturable in DAODecomp: `hrt201n_12709` (the room of
  `bhn200st_father`) has no `_lc` model, only `_ll` with three domain-2 `nplt`
  lights (reach 5) and `nalt` ambient `(0,0,0.11)`; using only `_lc` evidence
  made those cut actors black. Figure lights are still preferred when a room
  has them so previous validated rooms are unchanged.

### Contract

- `DialogLine` in `src/dao_port/dialog.py`, native `dao::world::DialogFile`
  and `dao::content::DialogFile` now expose `cut_kind` (`embedded`/`resref`),
  `cut_resref`, `stage_name`, `stage_at_current_location`; canonical dialog
  tokens append those four fields (C++/Python lockstep). `dao::world::
  parse_cut_structure` decodes an embedded `CUT ` struct with the same parser
  as `.cut` files.
- **Verified:** `compare_dialog --limit 200`: 200 checked, 0 mismatches;
  `compare_cutplay --limit 30`: 30 checked, 0 mismatches; `ctest` 41/41,
  `pytest` 457 passed / 17 skipped.

## Recorded unknowns (phase 44.31)

- Conversation selection still walks the flat node graph without evaluating
  line condition scripts/plot flags; roots that belong to another area can be
  offered (the unplaced `bhn200st_father` line in Castle Cousland is detected
  and skipped, leaving text-only dialogue).
- Actual cut actor render flags (`0x4000`/`0x10000`) and light-probe
  contribution are not yet decoded; cut actor lighting uses the `_ll`
  levelStatic fallback described above.
- `.dlb` vs `.cub` naming is accepted for `CutsceneBlendtree`; standalone
  `--cut` cub loader still only appends `.cub` for extensionless values.
- `.mop` picker morphs / default male head beard difference remains open from
  phase 44.27.

## Phase 44.32 — dialogue camera/state machine until conversation end

### Engine rules (DAODecomp, GOG 1.05.13263.0)

- **Selected replies are not played lines.** `GameModeDialog::TakeReply` calls
  `Conversation::Advance(reply)` (`src/Conversation/CConversation.cpp:1320`).
  `Advance` runs the reply node's line action (`RunLineAction(reply)`), then
  takes the first available *child* of the reply and calls `PlayLine` on it
  (`ShowLine(LineSpeaker(child), child)`). If the reply has no children,
  `Advance` returns false and `MarkFinished()` ends the conversation. This is
  why a chosen dialogue option immediately plays the NPC's answer cut; the
  PLAYER reply node itself is never passed to `ShowLine` and normally carries
  no cut. A terminal silent line with no links ends the conversation.
- **Finished line cuts are held, not removed.** `GameModeDialog::Update`
  (`src/GameModes/GameModeDialog.cpp` around 300–380) updates `lineCutscene`
  while `lineHasCut`; when `IsFinished()` it calls `OfferReplies(npcLine)`,
  clears `lineTimer` and enables reply input, but does **not** destroy the
  cut. `CutscenePlayer` was created with `holdAtEnd=true` in
  `Conversation::MakeLineCutscene` (`CConversation.cpp:830`), so it stays in
  state 3 (finished) while its final camera/pose is returned by
  `CameraRig::GetCameraView`. The player chooses replies over the held cut
  camera; walking input does not run because `GameModeDialog` is the active
  game mode. Walking resumes only after `MarkFinished` → `EndConversation`.
- `GameModeDialog::ShowLine` destroys the previous `lineCutscene` when the next
  line starts (saving its final camera position/orientation), then creates the
  new line cut, or when the line has no cut calls `PlaceDialogueCamera()`
  (camera still controlled by the dialogue mode; never the walk camera).
- **`PlaceDialogueCamera` facts** (`GameModeDialog.cpp:404`):
  - `CCObject::orientation` is a facing direction vector, not a quaternion:
    `CCArea` stores it from `placementRotation.GetYAxis()` (see
    `src/World/CCArea.cpp:1859`). `Vector3::ToAngle` is `atan2(-x, y)` and
    `Quaternion::FromYawPitchRoll(yaw, pitch, 0)` turns that facing into a
    rotation; `CameraRig::StartLookAt(target=obj, offset=look)` adds `look` to
    `obj.position`.
  - `offset = orientation * 0.9`. With `partner = GetCameraPartner()` (the
    controlled player creature in walk mode): `eye` is
    `EyesLocal()` (the eye-hook model position, or
    `(0,0,g_defaultCreatureHeight=1.75)` when there is no eye attachment)
    rotated by the facing quaternion; `delta = (partner.position - obj.position
    - eye.xy, 0)` normalized then scaled by `0.9` (zero when speaker ==
    partner). The camera sits at `obj.position + eye +` the offset rotated
    `15°` (`cos 0.9659258`, `sin 0.25881904`). Look direction is
    `eye - (0,0,0.06)` offset from `obj.position`, with the decomp's small
    planar nudge (`DialogueNudgeScale 0.00060915947` and `0.034899496`), FOV
    `40 / aspect`, snap (0 s).
  - `EyesLocal()` averages eye bones; hook/model fallback order in this code is
    the LookAt eye attachments `eyelookat` → `eyelookatbase` → `headbase` →
    `head`.

### Viewer contract (phase 44.32)

- `dao::content::DialogSession::choose`: follows `Conversation::Advance(reply)`:
  selected reply node's first child becomes the current line; a reply with no
  children deactivates the session (exit). Silent nodes without cuts step
  through when they have one child, and a silent terminal node deactivates
  the session. `settle` keeps a silent node that has a cut (cue cut) instead
  of skipping it.
- While a conversation is active the viewer locks walk input (WASD, Q/E,
  arrows, mouse look/zoom, gait and fly toggles) and renders either:
  - the active/held line cut (`CutscenePlayer` hold-at-end semantics: clamp
    `cut_play_time` at `CutsceneRunTime`, stop audio, keep sampling the last
    frame and camera); choices are hidden until the cut reaches its runtime or
    Space/T skips it to the end, and digits are ignored while the cut runs;
    or
  - the no-cut `PlaceDialogueCamera` view computed from the current line's
    speaker position/facing, the ambient body's skeleton eye/head node (fallback
    height 1.75), the controlled player position, and the decomp formula above.
- Space/T on a line with multiple replies skips the cut to its held end and
  prints the reply choices instead of walking; a chosen reply immediately
  replaces the old cut with the child line's cut (or the no-cut dialogue camera).
  Only a reply with no children, a terminal line, or Esc closes the dialogue and
  restores the walk camera/input.
- **Verified:** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30`
  0 mismatches. Headless Castle Cousland Arl Howe (`--at -37.66 -4.17 0`):
  - T → line 0 cut `bhn100cr_arlhowe.stg` 0.93 s, holds last cut frame with
    six replies (`native/build/scratch/howe_held.bmp`), W held during/past the
    cut leaves position unchanged (`travelled 0.00 m`);
  - Space/T during the cut skips to choices without walking; digit 1 → child
    line 1 cut 4.92 s (`native/build/scratch/howe_flow.bmp`); digit 6 → child
    line 24 cut 2.93 s; after line 24 ends, T → silent terminal line 57 closes
    the conversation, and W moves the player (`travelled 0.22 m`,
    `native/build/scratch/howe_exit_walk.bmp`).
- **Open (speaker header resolved in phase 44.33):** the dialogue header now
  resolves template `LocName` display names; the no-cut fallback can show the wrong
  remote speaker when the chosen root is wrong for the area (e.g. Castle
  Cousland `bhn100cr_father` root 0 resolves to `bhn100cr_mother` at
  `(-86.41,-6.84)` while the player stands at the father); condition/plot-aware
  root selection remains the next conversation fidelity work. Guard root text
  (strref `152185`) is absent from the loaded talk table (`197911` strings), so
  `DialogSession::settle` skipped the empty owner node into a PLAYER reply node
  in the probe `bhn100cr_guard2`; talk-table layering for module strings needs
  the same loading check as cut subtitles.

## Phase 44.33 — speaker display names from template LocName

### Engine rules (DAODecomp, GOG 1.05.13263.0)

- Dialogue speaker labelling uses the CCObject's `nameAttribute`
  (`SmartData::Attribute<TlkString>`), not its tag or the conversation resref:
  `GameModeDialog::ShowLine` reads
  `object->nameAttribute.GetValueAddress()` for the journal name
  (`GameModeDialog.cpp:768`) and `speakerName` for the dialogue UI
  (`GameModeDialog.cpp:864`); a missing speaker object is labelled
  `Missing - <line speaker tag>` (`GameModeDialog.cpp:905`).
  `object->tagText` is used for suppressed logs, not as the visible header.
- `CCObject::ReadGff` fills `nameAttribute` with the GFF3 `LocName`
  `CExoLocString` (`CCObject.cpp:3020`). For placed area creatures the
  `CreatureList` row in `bhn100ar_castle_cousland.are` carries no `LocName`
  field; the template `.utc` supplies it.
- `nameAttribute` is a talk-table string reference when non-zero, otherwise an
  inline localized string. Probe from the install:
  - `bhn100cr_arl_howe.utc` LocName string_ref `34245` →
    `core_en-us`/`singleplayer_en-us` merged table `"Arl Howe\0"`;
  - `bhn100cr_father.utc` `34243` → `"Teyrn Bryce Cousland\0"`;
  - `bhn100cr_mother.utc` `34251` → `"Teyrna Eleanor\0"`;
  - `bhn100cr_guard.utc` `127653` → `"Guard\0"`;
  - `bhn100cr_cook.utc` `34249` → `"Cook\0"`;
  - merged core (`69,126` entries) + `modules/single player/data/talktables/
    singleplayer_en-us.tlk` (`194,753` entries) has `197,911` unique ids after
    core-first/module-second layering.
  Templates carry NUL-terminated strings; they must be cleaned at the UI
  boundary.
- The placeholder player template `player_placeholder_human_m.utc` has
  string_ref `187517` → `"Cutscene Player Placeholder\0"`; real hero names
  come from character creation/save (`CCParty` `GetFirstNameString` /
  `GetLastNameString`), not from this template. Reply PLAYER nodes are not
  shown as lines (`Conversation::Advance`), so they do not normally surface in
  the dialogue header.

### Contract (phase 44.33)

- Viewer helpers: `resolve_locstring_display` resolves a `dao::gff3::LocString`
  via `string_ref` first, then inline per-language text; `clean_display_text`
  strips NULs/whitespace. `resolve_template_display_name` parses a creature
  template `.utc` once and caches its resolved `LocName`.
- `Dialogue` keeps an owner display name and a speaker-name map keyed by
  lower-case tag (`OWNER` stores under the owner tag, `PLAYER` under `player`).
  `start_talk` resolves the owner template name, the `--player` template name,
  and every explicit speaker tag named by a line: an area creature's
  `TemplateResRef` supplies the template, otherwise the tag is tried as a
  template name; a genuinely missing speaker uses the decomp `Missing -
  <tag>` label. `dialogue_speaker_name` supplies both `report_line` stdout
  (`dao: Arl Howe: Yes?`) and the dialogue overlay header.
- The overlay header now draws the resolved speaker display name alone; the
  internal conversation resref and raw area tag are no longer shown.
- **Verified:** `native/build/scratch/howe_names.bmp` header reads
  `Arl Howe` (was `bhn100cr_arlhowe   bhn100cr_arl_howe`); stdout:
  `dao: Arl Howe: Yes?` for `bhn100cr_arlhowe.dlg` line 0 and
  `dao: Teyrna Eleanor: Maker's blood, what's happening? You're bleeding!` for
  `bhn100cr_father.dlg` line 0 (explicit speaker tag). `ctest` 41/41;
  `pytest` 457 passed / 17 skipped.
- **Remaining:** hero display name from character creation/save (placeholder
  template currently resolves to `Cutscene Player Placeholder`);
  condition/plot-aware root selection and the missing guard string
  `152185` remain open from phase 44.32.

## Phase 44.34 — walk hover FloatyStats, RMB conversation, conversation layout

### Engine rules (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`, GOG 1.05.13263.0; install files)

- **Conversation movie has no speaker-name element.** `conversation.gfx`
  (`gui.erf`, extracted with `native/tools/extract_gfx.py`; decompiled with
  FFDec to XML + AS):
  - root timeline children: `Background_mc` (char 46, depth 1),
    `LetterboxTop_mc` (char 44, depth 3), `LetterboxBottom_mc` (char 44,
    depth 5), `ButtonContainer_mc` (char 42, depth 7),
    `MainTextContainer_mc` (char 23, depth 11). There is no header/title text.
  - subtitle text is `MainTextContainer_mc/MainTextBox_mc/Text_mc` (char 18):
    Dragon Text 16 px, fill `RGB(206,184,116)` = `#ceb874`, plain text
    (16 px runtime). `TextBacking_mc`
    (char 21) is a `1024×70` rectangle black at alpha 127 (≈50 %); its
    `intro` label is alpha 20→256 with small vertical creep.
  - `Conversation.as::UpdateMainTextImpl` sets `TextBacking_mc._height =
    Text_mc._height + 10 + 40`, `TextBacking_mc._y = Text_mc._y - 10/2 - 40`,
    `TextBacking_mc._x = (OriginalStageWidth - Stage.width)/2`,
    `TextBacking_mc._width = Stage.width`, and `SetOutline(true)` (8-direction
    black outline in `TextField.as`); it hides `TextBacking_mc` when the
    letterbox reaches `MAX_LETTERBOX_HEIGHT`.
  - choices live in `ButtonContainer_mc/ResponseBackgroundContainer_mc`
    (char 42 `intro` slides y `2420 → 2234 → … → 0` over ~14 frames;
    `Buttons_mc` char 41 enters at y 1000 on frame 11). `UpdateResponses`
    clamps at 6 (`m_nNumResponses > 6`), sets `m_nResponseHeight = 21`, and
    fills every label from `ExternalCommands.GetValue("Conversation.Responses.<i>.Text")`;
    label text is `"<i+1>. <text> "`; `ResponseBackground_mc` (char 40)
    `full` frame is shape 19 (black alpha 127) scaled to `1380×175`; the
    `gradiant` frame (shape 38, linear black alpha 0→255 ratio 0→181) is used
    when responses exceed the letterbox height. `Conversation.as` makes the
    bottom response container bottom-left aligned (`AlignedLayout`).
  - UI fonts in `gui.erf`: `DefineFont3Tag fontID=1 "Nogard"` (`nogard.ttf`,
    172,132 B) and `fontID=2 "Dragon Text"` (`nogard_text.ttf`, 144,720 B,
    family TYPO/Ray Larabie 2006). The exported TrueType fonts are identical
    resources used by the viewer.
- **Subtitle options and delayed re-show (`Conversation.as`, `GameModeDialog.cpp`, `CClientOptions.cpp`).**
  - `CClientOptions` registers `subtitlesLevel` with default `0`
    (`RegisterOption(this, 0, subtitlesLevel, 0, "SubtitlesLevel")`,
    `src/App/CClientOptions.cpp`); `EclipseGame_Main.cpp` sets level `1` when
    the locale differs from the VO language. Level semantics confirmed by the
    movie/engine: `0` = no subtitles, `1` = conversations only (ambient
    manager skips its floaty when `subtitlesLevel <= 1` and the ambient line
    has voice), `2` = conversations + ambient (`CAmbientDialogManager.cpp:164`
    calls `FloatyLayer::AddMessageFloaty(speakerObject, text, 3, 0xffffff, 0)`
    when `!hasVoice || subtitlesLevel > 1`); option labels are the three shown
    in the supplied options screenshot.
  - `Conversation.as::UpdateMainText` reads `ClientOptions.GameOptions.SubtitlesLevel`.
    At `<= 0` with `Conversation.HasVO != 0` it hides `MainTextContainer_mc`
    and stores the text as callback; otherwise `UpdateMainTextImpl` shows it
    immediately. `OnNPCLineFinished` (called by `GameModeDialog` when the
    speaker voice finishes, including from `Cutscene.cpp` during a line cut)
    does `setInterval(Conversation.UpdateMainTextImpl, 5000, callbackText)`
    when replies are pending. So a voiced line hidden by subtitles-off comes
    back on top after **5 seconds** while the replies stay on the bottom.
  - `GameModeDialog::ShowLine` / `Update`: cut line timer is
    `lineCutscene->runTime` (or `s_noVoiceLineSeconds = 1.0f` for
    `playUntilVoCompletes` with `IsLineNoVOIngame`); no-cut voice length is
    `object->GetAnimation()->GetVoiceLength()`; `hasVoice` for a no-cut line is
    `object->GetAnimation()->HasVoice()` after `PlayVoice`; empty replies
    auto-continue on `IsSpeakerVoiceFinished`, non-empty replies trigger the
    Flash callback. `s_noVoiceLineSeconds = 1.0f` and
    `s_replyLeadSeconds = 0.3f` are the local constants in `ShowLine`.
- **Hover name is a walk-mode Floaty, not dialogue UI.**
  - `floatylayer.gfx` (`FloatyLayer.as`) declares symbol index `FLOATY_SYMBOL_STATS = 0`
    and exported symbol `FloatyStats` (sprite 30): `HealthBarBoss_mc`
    (char 26 @ `(-1200,96)`), `HealthBar_mc` (char 27 @ `(-600,0)`,
    scale 0.99980164) and `Name_mc` (char 29 @ `(-2281,-479)` twips = `(-114.05,-23.95)` px). `Name_mc`/`name_m` text defaults to
    `<p align='center'><font face='$BodyFont' size='14' color='#ffffff'>Creature Name</font></p>`,
    centre field, shadow style `s{0,1}{1,1}{1,0}`; `SetShadow(true)` and
    rank colour are applied in `StatsFloaty::Update`.
  - `Floaty::Update` (`src/GUI/Floaty.cpp`) adds
    `targetObject->GetHeight(false) + 0.10000000149011612` to
    `targetObject->position.z` before `WorldToStage`; kind 1 (`FloatyStats`)
    skips the room ray-visibility test (`IsKind(1) || IsKind(2)` →
    unobstructed). `StatsFloaty::Update` reads
    `targetObject->nameAttribute.GetValueAddress()->GetText()` and falls back
    to `tagAttribute.Get()` when empty; `s.rank = c->rank.Get()`, `flags = 1`
    for a plain friendly creature with name only (2 = health bar, 3 for
    hostile/party/in-combat; extra bits for mana/party/dead/hostile).
  - `CCCreature::UpdateInteractionMarker(bool force, bool highlightHeld)`:
    create = `(cursorTargeted || highlighted || force) && IsActive() &&
    deactivationPending == 0 && !IsDead() && IsPickable() && CanGlow() &&
    visible && IsWithinCameraRange() && IsObjectNearCameraFocus(this)`;
    `CreateStatsFloaty` calls `FloatyLayer::AddFloaty(this, 1)` (stats kind),
    otherwise `DestroyStatsFloaty`. `CCCreature::SetMouseOver` sets
    `mouseOver` and calls `UpdateGlow`; it does not set the name — the name is
    the stats floaty created by the marker update. `UpdateInteractionMarkers`
    is driven from `GameModeExplore::Update` (`GameModeExplore.cpp:1546`).
- **Right mouse button opens the hovered creature's conversation.**
  - `InputWord.cpp` mouse code table: `Mouse::LeftClick` = 12 (`0xc`),
    `Mouse::RightClick` = 13 (`0xd`), `MakeMouse(code, mods)` packs
    `code | mods | 0x20000000`.
  - `Input::SetPerformActionKeys` (`src/Input/Input.cpp:384–405`) binds
    `PerformPrimaryAction` to `MakeMouse(0xd, 0)` (right click) and
    `PerformSecondaryAction` to `MakeMouse(0xd, 0x100000)` (shift/alternate
    right click); `mappings->AddMapping("PerformPrimaryAction",
    InputWord().SetMouse(0x10000))` maps the press to
    `PerformPrimaryActionOnTargetUnderCursorMessage` (`Input.cpp:602`).
  - `GameModeExplore::HandleMessage(PerformPrimaryActionOnTargetUnderCursorMessage)`
    gets `GetObjectById(cursorObject)` and `GetPrimaryActionKind(target)`
    (`GameModeExplore.cpp:1230`); for a non-party, non-stealth living
    non-hostile creature with `dialogNotEmpty != 0` and game mode != combat
    that kind is `3`; `GetObjectCursorName` maps kind 3 to the `converse`
    cursor. `PerformActionOnTarget` case 3 (`GameModeExplore.cpp:3293–3343`)
    takes the controlled party member and calls `orders->Talk(id, target,
    empty)` and focuses the explore camera on the pair. This is why the
    original starts conversation from the **hovered** target with RMB, not
    with a separate talk key.
- **Viewer contract (phase 44.34).**
  - `--subtitles` accepts `none/0`, `conversations/1`, `ambient/all/2`; the
    former `--cut-subtitles` remains the explicit cut-playback switch.
  - `dialogue_line_has_vo` is true when the active cut has an `ActionSpeakLine`
    (type 23) track with `no_vo_in_game == 0` and a strref; at level 0 the
    overlay computes `line_visible = !(subtitles_level <= 0 &&
    dialogue_line_has_vo) || (dialogue_reveal_at >= 0 && dialogue_ui_time >=
    dialogue_reveal_at)`. `dialogue_reveal_at` is set when the cut finishes
    (`dialogue_ui_time + 5.0`) if replies are pending; `finish_dialogue_line`
    starts the timer once (matching `OnNPCLineFinished`'s 5 s interval). The
    line strip/backing and text hide together via `line_visible=false`.
  - Hover picking: per-frame walk-camera ray from eye through the mouse NDC
    (same `tan(0.45)` projection as the renderer), AABB per area creature,
    nearest ray hit, capped at 20 m from the player; hovered state is cleared
    in dialogue, cut, mouse-look, noclip or `--no-hud`. The name is drawn
    after the 3-D scene, using `Dragon Text` at `14 × height/768`, centred at
    screen position of `(pos.x, pos.z + 1.75 + 0.1, -pos.y)` (render-space
    world up), with a black shadow, and rank colour from
    `creatureranks.gda` (`HASH_COLOR` 3521861138) looked up from the `.utc`
    `Rank` field (both native and Python `AreaTemplate` readers expose
    `rank`).
  - Right mouse button: `start_talk_with` calls `begin_dialogue` on the
    hovered `AreaObject` (not `begin_nearest_dialogue`); the `T` key stays as
    a headless/debug shortcut. Synthetic input `rmb`/`lmb`/`mmb` verifies the
    real SDL event branch.
  - Conversation overlay: top strip/drawn line; bottom band/choices; no
    speaker header. The overlay uses `FontFace::load_bytes` on the install's
    `nogard_text.ttf` (body) / `nogard.ttf` (title) with bitmap fallback.
- **Installed-data probes.**
  - `FloatyLayer`/`conversation` GFX are read from `gui.erf`; font payloads
    resolve through the resource manager; `fc-scan` reports family `Nogard`
    and `Dragon Text` (TYPO/2006).
  - Probe arl howe `.utc` `bhn100cr_arl_howe.utc`: `Rank=4` (Boss) in
    `creatureranks.gda`; `HASH_COLOR` = 16737792 (`#FF7F00`); `LocName`
    strref 34245 → `Arl Howe`.
- **Validation (phase 44.34):** `ctest` 41/41; `pytest` 457 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Headless runs (software backend, 1280×720 unless noted):
  - `bhn100ar_castle_cousland --at -40.5 -8.0 0`, `--interactive --walk`,
    mouse (656,250), `DAO_HOVER_DEBUG=1`: logs `hover: bhn100cr_arl_howe`;
    `native/build/scratch/hover_name.bmp` shows the orange `Arl Howe` nameplate
    above the NPC with no dialogue header;
  - `DAO_SIM_INPUT=5:rmb:1,6:rmb:0` at (656,250): dialogue starts on
    `bhn100cr_arlhowe` (line 0 cut 0.93 s); `--subtitles 1` frame 100
    (`native/build/scratch/hover_talk.bmp`) shows `Yes?` on the top strip and
    six replies on the bottom band;
  - `--subtitles 0`, 960×540, `DAO_MOUSE=492,187`: frame 110
    (`sub0_hidden.bmp`) hides the top line while replies remain; frame 410
    (`sub0_revealed.bmp`) shows the line after the 5 s delay.
- **Open (44.34):** `dialogue_line_has_vo` for lines without a cut is not
  derived from the conversation VO bank sample (they are treated as no-VO;
  the 5 s hold then does not run on them); hover pick is an AABB ray, not the
  engine's cursor/physics pick; fixed 1.85 m name height instead of
  `GetHeight(false)`; reply radio buttons are digit-driven only; health bar /
  hostile flags and ambient dialogue playback are not drawn/played by this
  viewer yet.

## Phase 44.35 — plot conditions, auto-continued lines, held-cut idle clock

### Engine rules (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`, GOG 1.05.13263.0; install files)

- **Line conditions (`ConversationFile::LineCondPlotGuid` / `LineCondPlotFlag`
  / `LineCondPlotTest` / `GetLineConditionScript`, `Conversation::
  IsLineAvailable`, `PlotConditionHolds`).**
  - Every `.dlg` line has a `12208` `PLOT` struct (`12300` plot GUID, `12301`
    flag, `12302` expected byte with default `1`, `12303` condition script
    resref; field IDs from `include/Gff4/FieldIds.h`: `ConversationLineCond =
    12208`, `ConversationPlotGuid = 12300`, `ConversationPlotFlag = 12301`,
    `ConversationPlotTest = 12302`, `ConversationScript = 12303`,
    `ConversationLineSkip = 12214`, `ConversationLineNoVOIngame = 12216`).
  - `IsLineAvailable` = `passedLineCount < 1000 && RunLineConditionScript &&
    PlotConditionHolds && !WasLineSeenInGame && !WasLineUsedThisConversation`;
    `OfferReplies` only offers `RPLY` children for which `IsLineAvailable` is
    true, and roots use `FirstAvailableStart`/`FirstAvailable` the same way.
  - `PlotConditionHolds(guid, flag, expected)` calls
    `plotManager->GetPlotFlag(guid, flag, 1, ownerId)` and compares to
    `expected`; an empty GUID is true. A fresh save has unset flags false.
  - Scan of all 1,835 readable `.dlg` resources: 124,925 lines, 16,875 with
    non-empty condition data (548 plot GUIDs); the only non-empty condition
    script is `zz_return_false` (68 lines). `64F06DB1ED4B49F18DF326A0B1C2D06C`
    appears 1,665 times.
  - Plot `plt_gen00pt_class_race_gend.plo` (GUID
    `64F06DB1ED4B49F18DF326A0B1C2D06C`, name `gen00pt_class_race_gend`, script
    `gen00pt_class_race_gend`, entryType 1) carries flags:
    `256 GEN_CLASS_MAGE`, `257 GEN_CLASS_ROGUE`, `258 GEN_CLASS_WARRIOR`,
    `259 GEN_GENDER_FEMALE`, `260 GEN_GENDER_MALE`, `261 GEN_RACE_DWARF`,
    `262 GEN_RACE_ELF`, `263 GEN_RACE_HUMAN`, plus the advanced classes
    `264..270`.
  - Arl Howe examples: line 0 replies 37 (`25281` "Your son is interested in
    me?", flag 259 = female) and 38 (`25279` "Your daughter is interested in
    me?", flag 260 = male); line 11 replies 39 (`25280` "I got the impression
    Delilah didn't like me", flag 260 = male) and 40 (`25284` "I got the
    impression Thomas didn't like me", flag 259 = female). Both pairs link to
    line 11 / 12. The same `gen00pt_class_race_gend` flags gate race/class
    dialogue replies throughout the campaign.
- **Reply auto-continuation (`Conversation::OfferReplies`,
  `GameModeDialog::Update`, `ShowResponses`, `Advance`).**
  - `OfferReplies`: for each available `RPLY` child, an empty reply text is
    remembered as `firstEmpty` and not added to `replies`; if `replies` is
    empty and the line is not `SkipLine` with non-empty text or a cut, it puts
    `firstEmpty` in the list and sets `waits = LineNoVOIngame` (12216).
    `ShowResponses(&replies, waits)` sets `continueWaitsForClick = waits`,
    then clears it when `lineCutscene && !lineCutscene->playUntilVoCompletes`.
  - `GameModeDialog::Update` (cut-finished branch) auto-calls `TakeReply(0)`
    when `offeredReplies.size() == 1 && !continueWaitsForClick && (reply ==
    -1 || line text empty)`, with `inputLockout = 1.0f`; the no-cut branch
    auto-continues on `IsSpeakerVoiceFinished` for `empty`, otherwise invokes
    the `Conversation.OnNPCLineFinished` Flash callback. `Advance(reply)`
    takes `FirstAvailable` over the reply's children; with no child available
    it returns false and `MarkFinished()` ends the conversation. In the
    `Advance(-1)` no-reply case for a non-ambient line the reply becomes the
    current line and its first available *entry* child is taken (terminal
    line ends). This is why selecting a reply on line 11 of Arl Howe plays
    lines 12, 16 and 17 back-to-back without Space/T.
  - `GameModeDialog::HandleMessage(SkipDialogMessage)`: skipping a cut calls
    `OfferReplies`; if the first offered reply is empty (`reply[0] == -1` or
    empty text) it immediately `TakeReply(0)`.
- **Held cut continues its clock (`CutscenePlayer::Update` case 3,
  `CutscenePlayer::Step`, `EC::Cutscene::Actor::Advance`).**
  - In state 3 the frame/clock clamp is guarded by `if (!ended && frame >=
    lastFrame)`; after `ended` is true, `accumulator += dt`, `frame =
    int(accumulator*fps+0.5)` and `clock = frame/fps` keep growing beyond
    `runTime`, and `Step(dt, playAll=false)` calls `Actor::Advance(dt, t,
    playAll)`; only actions with `start <= t <= stop` update, and `playAll`
    false skips actions flagged `vf18`. Dialogue line-cut tracks all carry the
    `1e10` stop sentinel, and `bhn100cr_arlhowe.dlb` nodes `pose_0`/`pose_4`
    (and all `transition_*` nodes) have `playback_flags = 0` (loop). The
    actor base pose therefore continues playing/looping while the held camera
    curves clamp to their last keys, and ambient/non-cut actors keep advancing
    on their own loops.
  - `makeLineCutscene` sets `holdAtEnd = true`, so the finished line cut is
    not skipped/released; it stays through reply selection.

### Contract (phase 44.35)

- Both `.dlg` readers (`dao_port.dialog` and `dao::content` / `dao::world`)
  now expose `condition_plot_guid`, `condition_plot_flag`,
  `condition_plot_test`, `condition_script`, `no_vo_in_game`, `skip`; the
  canonical token appends `|guid|flag|test|script|novo|skip`. Python/native
  lockstep verified with `compare_dialog --limit 200` (0 mismatches).
- `dao::content::dialog_line_available` implements the plot/script subset;
  `DialogSession` stores a `PlotFlagQuery`, filters links on every `settle`,
  and `choose` takes the first available child (`Advance`). `begin_dialogue`
  picks the first available root and passes the query into the session.
- Viewer CLI: `--hero-gender male|female`, `--hero-race human|elf|dwarf`,
  `--hero-class warrior|rogue|mage`; defaults infer gender/race from the
  `--player` template (`_f`/`female`, `human|elf|dwarf`) and class warrior.
  `active_plot_flags["64f06db1ed4b49f18df326a0b1c2d06c"]` contains the
  matching three flags (one gender, one race, one class); unknown plot GUIDs
  return false (unset), matching a fresh save.
- Viewer auto-continuation: after a line finishes (`dialogue_cut_ended` or no
  cut, and no wait for `no_vo_in_game`) `current_line_auto_continues` is true
  for one empty reply or zero children; `drain_automatic_lines` advances until
  the next cut starts or a real choice appears, closing on terminal lines.
- Held cut: when `dialogue_cut_ended`, `cut_play_time += dt` continues past
  `dialogue_cut_duration` instead of pinning it; the sampled pose/base
  animation layers and ambient time continue advancing; camera is unchanged.
- **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
  `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
  mismatches. Headless Arl Howe (dummy SDL video, 640×360 software):
  - male: line 0 replies list `Your daughter is interested in me?` only;
    line 11 lists `Delilah` only;
  - female (`--hero-gender female`): line 0 lists `Your son is interested in
    me?` only;
  - `DAO_SIM_INPUT="2:rmb:1,3:rmb:0,80:2:1,81:2:0,500:1:1,501:1:0"` after line 0
    option 2 and line 11 option 1 logs `dao: ... line 12`, `line 16`, `line 17`
    and their cuts with no further key events (cuts 3.83 s / 8.43 s / 9.83 s);
  - `native/build/scratch/hold_a.bmp` (frame 100) vs `hold_b.bmp` (frame 180):
    28,356 pixels differ >12/255 inside the scene bbox (0,34)-(640,278) with
    the same framing and UI; the held cut is animating (pose loops/ambient).
- **Tests added:** `native/tests/dialog_session_tests.cpp` (gender plot
  filter, `condition_plot_test=false`, `zz_return_false`), `tests/test_dialog.py`
  (`_read_line` condition/flag parsing), canonical token expectations updated.
- **Open:** other plot GUIDs are not driven by the script VM's plot manager
  (all unset); only `zz_return_false` condition scripts are handled; seen/used
  line tracking, `ConversationLineFastPath` reply reorder and `SkipLine` are
  still not modelled; no-cut `HasVO` lookup remains open.

## Phase 44.36 — NTRY/RPLY graph roles and conversation pose continuity

### Engine rules (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`, GOG 1.05.13263.0; install files)

- **Dialogue node kinds are GFF4 template labels `NTRY` (0x4E545259) and
  `RPLY` (0x52504C59).** `ConversationFile::LineChildCount/LineChildren` read
  the `12400` child list; `Conversation::OfferReplies` scans children of the
  current `NTRY` line and only adds `RPLY` children for which
  `IsLineAvailable` is true, storing an empty reply as `firstEmpty`;
  `GameModeDialog::Update`/`TakeReply` then calls `Advance(reply)` whose
  `FirstAvailable(count, lines)` takes the first available non-`RPLY` child
  and calls `PlayLine` (so a `RPLY` node is never a spoken line).
  With no reply nodes, `Advance(-1)` uses `currentLine` as reply and selects
  the first available direct entry child; an empty child list ends the
  conversation (`MarkFinished`).
- **Duncan/Father example (`bhn100cr_duncan.dlg`, nodes 90–94, 223–225):**
  - 90 `NTRY` speaker `bhn100cr_father` strref 25797 → child 223;
  - 223 `RPLY` speaker `PLAYER` strref 25932 (empty) → children 91 and 93;
  - 91 `NTRY` speaker `OWNER` strref 25800 "If I might be so bold, I would
    suggest that your son is also an excellent candidate." — plot
    `gen00pt_class_race_gend` flag 260 `GEN_GENDER_MALE`;
  - 93 `NTRY` speaker `OWNER` strref 25798 "…your daughter is also an
    excellent candidate." — no condition (the female fallback);
  - 91 → 224 (`RPLY`, empty) → 92 (`NTRY` speaker `bhn100cr_father` strref
    25801 "Honor though that might be, this is one of my sons we're talking
    about.", children 226,227,228,231); 93 → 225 (`RPLY` empty) → 94 (`NTRY`
    father strref 25799 "this is my daughter we're talking about.").
  Because 223 is `RPLY`, the son/daughter lines are Duncan's spoken lines
  selected by the plot condition, not player choices. (Our earlier
  role-blind session showed 223's two children as choices.)
- **Conversation participant pose state across line cuts
  (`EC::Cutscene::Actor::UpdatePoseTransition` / `UpdatePose`,
  `Conversation::Participant::poseId/poseTime`, `makeLineCutscene`).**
  - Every line cut creates a new `CutscenePlayer` with `holdAtEnd = true`, so
    a new `EC::Cutscene::Actor` per line cut; `UpdatePoseTransition` queries
    `FindConversationParticipant()`: if `p->poseId != -1`, `previousPose` is
    taken from the participant's poseId; `p->poseId = pose`;
    `poseTimeIn = p->poseTime`; `p->ambientAnimPattern = ambientAnimPattern`.
  - If `pose == previousPoseId || previousPoseId == -1`, `transitionDelay = 0`
    and no previous/transition clip is used. Otherwise `previousPoseClip =
    pose_<previousPose>`, `transitionClip = transition_<previousPose>_<pose>`,
    and if the participant exists `p->poseTime = 0.0f` (the new pose clock
    restarts while the previous pose keeps its captured `poseTimeIn` during
    the blend).
  - `UpdatePose(t)`: while `t < transitionDelay` plays `previousPoseClip` at
    `t + poseTimeIn`; for `t < transitionDelay + transitionLength` plays
    `transitionClip` at `t - transitionDelay` (blending old pose weight
    `1 - clipTime*2` for the first 0.5 s); afterwards plays the current pose
    at `(t - transitionDelay - transitionLength) * poseSpeed + poseTimeIn`
    (with `poseTimeIn` zeroed only if a previous-pose clip existed), sets
    `participant->poseTime = clipTime`, and loops the cub node.
  - Consequence: consecutive lines with the same pose continue the looping
    pose clip from its prior time; a pose change blends from the continuing
    previous pose through `transition_<prev>_<cur>` instead of snapping back
    to `pose_0`/t=0. Observed in `.dlb`: `bhn100cr_duncan.dlb` nodes
    `pose_0`, `pose_5`, `pose_8`, `pose_9`, `pose_35`, `pose_36`, `pose_131`
    and every `transition_*` (including `transition_0_9`, `transition_9_0`)
    have `playback_flags = 0` (all 104 nodes loop); line cuts 90 (OWNER pose 0
    prev 0), 91 (OWNER pose 9 prev 0 delay 0.365 s), 92 (OWNER pose 9 prev 9),
    94 (OWNER pose 9 prev 0 delay 1.969 s), actor fields 0x145B/0x1462/0x1463
    as sampled via `dao_port.cutscene`.
- **Contract (phase 44.36).**
  - `dao_port.dialog` / `dao::content` / `dao::world` `DialogLine.kind` is
    parsed from the node template (`NTRY`/`RPLY`), included in the canonical
    dialog token (`|kind`), and tested (`_read_line` RPLY case; compare_dialog
    0 mismatches).
  - `DialogSession` filters/offers replies exactly by node kind:
    `settle()` never activates a `RPLY` node (it follows its first available
    non-`RPLY` child); on a `NTRY` line it offers only non-empty available
    `RPLY` replies, using the first empty available reply as the sole choice
    if there are no non-empty ones; `advance()` takes the sole reply or the
    first direct entry child; `choose()` takes the chosen `RPLY`'s first
    available entry child. `test_reply_node_routes_to_conditional_entry`
    covers the 223-style empty reply selecting 91 vs 93.
  - Viewer pose state: `cut_pose_states` (participant `poseId`, `poseTime`) and
    `cut_line_pose_states` (per-line previous pose, `poseTimeIn`, transition
    delay/flag) in `dao-area-view.cpp`; `apply_cut_body_layers` initializes
    once per line from participant state, continues old pose at
    `time + poseTimeIn`, blends `transition_<prev>_<cur>`, and updates the
    participant clock in the final pose branch. Maps are cleared at
    conversation start/close; `DAO_POSE_DEBUG=1` logs init values.
  - **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
    `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30`
    0 mismatches. Static `--talk --talk-advance 12` at `bhn100cr_duncan`
    (`--at -18.13 -2.98 0.38`, 320×180) prints:
    - male: father "Duncan is looking…" → `dao: bhn100cr_duncan: If I might be
      so bold, I would suggest that your son is also an excellent candidate.`
      → father "…this is one of my sons we're talking about." → the 3 player
      choices;
    - female (`--hero-gender female`): Duncan "…your daughter is also an
      excellent candidate." → father "…this is my daughter we're talking
      about." → same 3 player choices.
    Interactive Arl Howe pose probe (`DAO_POSE_DEBUG=1`, line 0→11): line 11
    logs `prev=0 cur=0 time_in=2.099/3.740/4.137` for PLAYER/father/Howe,
    confirming pose clocks carry across the cut boundary instead of 0.
  - **Tests added:** `test_reply_node_routes_to_conditional_entry` in
    `native/tests/dialog_session_tests.cpp`; `_read_line` RPLY kind check in
    `tests/test_dialog.py`; canonical dialog tokens updated for the `kind`
    field.
  - **Open:** participant `ambientAnimPattern` restore after conversation,
    facial/lipsync participant state, and action-clip continuation across
    lines (torch/eyejitter etc. start at each new line cut) are not yet
    modelled; other plot GUIDs and VM plot management remain open.

## Phase 44.37 — hover glow values, talk distance, persistent LookAt

### Engine rules (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`, GOG 1.05.13263.0; install files)

- **Creature glow colours (`CCCreature::SetGlow`, `CCCreature::SetMouseOver`,
  `CCObject::UpdateGlow`, `GameModeExplore::SetHoverObject`).**
  - `src/Game/CCCreature.cpp` static constants:
    `g_glowColorHostile[3] = {130.0f/255.0f, 40.0f/255.0f, 40.0f/255.0f}`
    (0x00C0220C) and `g_glowColorFriendly[3] = {120.0f/255.0f,
    100.0f/255.0f, 50.0f/255.0f}` (0x00C02218).
  - `CCCreature::SetGlow(mode)`: 0 → `anim->SetTintColor(&Vector3::Zero(),
    false)`; 1 → `isHostile.Get() ? g_glowColorHostile :
    g_glowColorFriendly`; `SetMouseOver(1)` calls `UpdateGlow()`.
  - `CCObject::UpdateGlow`: `CanGlow()` requires shownInRoom, active and
    interactive; placeable `trapDetected` → mode 2; `g_objectGlowEnabled != 0`
    (Tab highlight message) or `mouseOver != 0` or `dragSelectHighlight != 0`
    or `areaTargetHighlight != 0` → `SetGlow(1)`; else 0.
  - `CCCreature::CanGlow` additionally requires not dead, `IsPickable()`;
    `UpdateInteractionMarker` gates the name Floaty on `IsWithinCameraRange()`
    and `IsObjectNearCameraFocus(this)`.
  - `GameModeExplore::SetHoverObject` changes `mouseOver` only on the old/new
    cursor object (calls `SetMouseOver(0/1)`).
- **Shader implementation of `mml_vTintColor` (installed shader bytecode).**
  - Instrument `ch1.psh.fxo` (sha256 `75aa3eb4...`, phase 44 extract) and
    `face0.psh.fxo` (`86c62cb2...`) with `D3DDisassemble`; parse their D3D9
    CTAB comment: `mml_vTintColor` maps to pixel constant register `c29`
    (count 1) in `ch1.psh` and `c48` in `face0.psh`; `mml_fOpacityMultiplier`
    is c27/c47, `g_fGoreThreshold` c30/c49, `mml_vTintMaskColours` c12 count10.
  - `ch1.asm` lines 217–225 / `face0.asm` lines 409–416:
    `r0 = (1 - tint.a, 1 - tint.r, 1 - tint.g, 1 - tint.b)`;
    `r2 = rcp(1 - tint.rgb)`;
    `sat(colour * r2) * (1 - tint.a)`; then fog blend:
    `oC0 = (1-alpha)*saturate(colour / (1 - tint.rgb))` before fog blend to
    `mml_vFogParams` colour by the fog factor.
  - `Object` `tintColor` is initialized `(0,0,0,0)`
    (`GraphicsStructures::Object::Object`); `Object::SetTintColor(Vector3*)`
    writes RGB and preserves `tintColor.w`; `SetTintAlpha` is used separately
    for room darkness (`CRoom::Show`, `CCPlaceable::AIUpdate`) and
    `GameModePartyPicker::StageEntry::SetTint`. Glow calls only
    `SetTintColor`, so tint alpha remains 0: the glow performs a per-channel
    boost `saturate(colour / (1 - glow.rgb))`, preserving texture/lighting and
    warming it, not a flat recolour. `ObjectNodeMesh::SetTintColor` clamps
    each RGB component >=1 to 0.98.
  - The XML comment in `character.mat.xml` ("alpha acts as the lerp value")
    describes a different tint intent; the shipped pixel-shader formula above
    is the implemented one.
  - Viewer implementation: `DrawItem.glow[4]`; software applies
    `clamp(clamp(colour/(1-glow.rgb),0,1)*(1-glow.a))` after lighting/tint
    and before blending; Vulkan push constants extended by `vec4 glow`
    (112→128 bytes) and `dao_simple.frag` performs the same formula;
    `ActorBody::draw` sets `{120,100,50}/255` for the hovered body only.
- **Talk range (`GameModeExplore::PerformActionOnTarget` action 3,
  `Orders::Talk`, `CSCommandHandler::StartConversationStart`).**
  - `PerformActionOnTarget` case 3 calls `orders->Talk(selectedId,
    targetId, empty)`; `Orders::Talk` checks `groupHostility` and queues
    `COMMAND_TYPE_START_CONVERSATION` (the engine walks the selected creature
    to the target; it does not reject far targets).
  - `StartConversationStart`: `float radius = target->GetInteractionRadius()`
    (from `InteractRadius` template field, `CCObject::ReadFieldFLOAT`; 0 in
    all sampled shipped `.utc` creature templates); if 0,
    `distance = max(3.0, AppearanceRadius(creature) + kCreatureReachDistance)`
    with `kCreatureReachDistance = 1.0f` (`CCCreature.cpp:190`) and
    `CAppearance::SizeFromAprBase` default radius `0.6f` (overridden by
    `apr_base.gda` field hash `0xb04db298`, left default) → 3.0 m; adds move
    subaction 0xf with that stop distance then the conversation subaction 0xc.
    If radius != 0, it computes an approach point behind the target using
    `PersonalSpace + radius`.
  - Because the viewer has no talk-order movement, RMB enforces the same
    3.0 m stop distance from the target position; the door-style nearest
    bounds check (3.5 m around door/prop AABB) was the model for near use.
- **LookAt ownership across dialogue line cuts
  (`CConversation.cpp:941/1480/1631`, `Cutscene.cpp:2126/2223/3686/4147/4221`,
  `GameModeDialog.cpp:805–838`).**
  - `LookAt` lives on each creature (`CCreature::GetLookAt()`) and is reused
    across conversation lines; `Conversation::Participant` persists for the
    conversation duration. `EC::Cutscene::Actor::Reset`:
    `if (p == 0 && lk != 0) { lk->ResetToNeutralNoRestart();
    lk->StartPartClips(); }` — i.e. it does reset the head when there is no
    conversation participant, and leaves it alone for participants.
  - `ActionHeadtracking::Update` firstFrame: `lookAt->Enable()`,
    `SetTurnSpeedMultiplier(turnSpeed)`, target position; `Reset()` only resets
    per-action `lookAtTime`/firstFrame. `Actor::UpdateBetweenCategories`
    invalidates realign flags at t=0 if a headtracking action exists and runs
    `RealignOrientation`; `Actor::UpdatePose` calls `ResetToNeutral` only when
    no pose is playing and no transition clip and `previousPose != pose` (pose
    change), not for an ordinary line swap with the same pose.
  - Viewer: `continue_cut_lookat_to_next_line` resets
    `lookat_simulated_time=0`, `lookat_started=false`, `action_track_index=-1`,
    `action_start=0`, `look_at_time=0`, `action_first_frame=true` while
    preserving `look.parts[]` rotation/weights, `look.state`, `look.dirty`,
    `look.eye_offset_rotation` and `eye_hook_model_rotation`; full
    `reset_cut_lookat()` remains at conversation start/end and static replay.
- **Contract (phase 44.37).**
  - `DrawItem.glow[4]` + software/Vulkan shader formula + tests
    (`render_tests.cpp::test_glow_tint_formula`, `vulkan_render_tests.cpp`
    glow parity).
  - Interactive RMB handler checks distance ≤ 3.0 m; prints too-far message;
    only starts `start_talk_with` when near. Static `--talk` debug remains
    unrestricted.
  - Hover glow applied only to the hovered actor body in walk mode and only
    while no dialogue is active.
  - **Verified:** `ctest` 41/41; `pytest` 458 passed / 17 skipped;
    `compare_dialog --limit 200` 0 mismatches; `compare_cutplay --limit 30` 0
    mismatches; glow pixel diff 4,300 px at 1280×720 (bbox 603,0–926,339);
    far RMB at 4.77 m prints `talk: bhn100cr_arl_howe is too far (4.77 m >
    3.0 m)`, near RMB at 1.85 m opens line 0; `DAO_LOOKAT_DEBUG=1` line 0→11
    shows `lookat new action OWNER track=7 state=1` (state preserved instead
    of reset to 0).
  - **Open:** hostile glow colour is defined/testable but no hostility
    simulation selects it in viewer; placeables still use the earlier
    blue-violet highlight approximation (their exact decomp blue is
    `{70,70,170}/255`, mode 2 red `{130,40,40}/255`); hover name visibility
    still uses the 20 m ray cutoff rather than `IsObjectNearCameraFocus`; no
    auto-walk to distant talk targets; LookAt state is not carried across
    non-cut lines (no cut actor exists there).

## Phase 44.38 — pose == -1 cut actors retain the ambient blendtree

### Engine facts (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`; install data)

- `src/Conversation/Cutscene.cpp`:
  - `EC::Cutscene::Actor::Actor` (around 0x007DFC60 / line 5982):
    `usesPose = pose != -1; ECBase::ECString::Format(&poseClip, L"pose_%d",
    pose);` and reads `ambientAnimPattern` from `CutsceneActorAmbientAnim`
    field 5225.
  - `EC::Cutscene::Actor::UpdatePose` (0x007D6140 / line 3626): first
    statement `if (!usesPose) return;`. So a cut actor with `pose == -1`
    never calls `PlayOrUpdateAnimation` for `pose_<N>`, never removes a
    previous pose clip, and leaves the mapped creature's blendtree/ambient
    animation untouched through the cut.
  - `EC::Cutscene::Actor::UpdatePoseTransition` (0x007CE490 / line 1073):
    updates the persistent `Conversation::Participant::poseId/poseTime/
    ambientAnimPattern` when present; the transition clip
    `transition_<previousPose>_<pose>` and `pose_<previousPose>` are
    formatted only when `previousPoseId != -1` and `pose != previousPoseId`;
    a `previousPoseId == -1` forces `transitionDelay = 0`.
  - `EC::Cutscene::Actor::Reset` (0x007D8920 / line 4227) and `~Actor`
    (line 6216) remove `poseClip` / `transitionClip` / `previousPoseClip`
    only when `usesPose` is true.
  - `Actor::UpdatePose` when `usesPose` is true: previous pose while
    `t < transitionDelay` with weight `1 - animationWeightSum`; transition
    clip for `transitionLength` with the 0.5 s ramp `blend = clipTime*2`;
    then current pose at
    `(t - transitionLength - transitionDelay) * poseSpeed + poseTimeIn`.
    `Actor::CollectStepTimes` splits substeps at `transitionDelay +
    transitionLength`; `Actor::UpdateBetweenCategories` calls `UpdatePose`
    for categories <=20 and >20.
- **Evidence from `bhn100cr_duncan.dlg` line 78 (25781_m.cut)**:
  - CUTR field 12211 resref `25781_m` → `25781_m.cut` (CUT V4.0, duration
    5.25 s, cub `25781_m.cub`).
  - Actor slots: index 3 `bhn100cr_arl_howe` pose **0** prev -1;
    index 5 `PLAYER` pose 0 prev -1; index 6 `OWNER` pose **-1** prev -1;
    index 7 `bhn100cr_father` pose **-1** prev -1; index 8 `bhn100cr_guard`
    pose -1 no mapping; index 11 `bhn100cr_guard` pose 0 map
    `bhn100cr_guard1`.
  - `25781_m.cub` nodes contain `pose_0 -> mh.po_pose_a.ani` and the
    transition set; there is no `pose` node for `-1` by design.
  - Contrast: external cuts `25796.cut` (line 84) and `25791.cut` (line 89)
    give all four visible actors pose 0 or 9; embedded lines 90-100 give
    Arl Howe pose 9 (prev 0 delay 2.641 in line 90), Duncan/father pose 0/9.
    Hence the bind-pose appearance is specific to line 78's
    `usesPose == false` actors, not an Arl Howe pose transition.
- **Viewer fix / contract:**
  - `ActorBody::apply_cut_layers` is shared by every dialogue cut and static
    cut; when a cut actor has no `pose_clip` (`pose == -1`), push
    `body.clip` (viewer-selected ambient idle, e.g. `cs_crowd.cridl01.ani` /
    `cs_crowd.crbck01.ani`) at looped `ambient_base_time + cut_time` weight 1
    as the base layer, and set the participant `pose_id = -1`. If a named
    pose node resolves to no animation (missing from the cub), fall back to
    the same ambient base and log `cut pose clip missing`.
  - Valid-pose transitions remain unchanged (previous pose/delay →
    `transition_prev_cur` ramp → `pose_cur` at poseSpeed), preserving phase
    44.36/44.37 continuity.
  - QA hooks: `--talk-node` / env `DAO_TALK_NODE` selects the starting line
    node; `DAO_LAYER_DEBUG=<tag>` prints each cut layer with clip, time,
    weight and additive flag; `DAO_POSE_DEBUG` logs `usesPose=0 ambient=...`
    and pose transitions.
- **Verified:** `DAO_TALK_NODE=78 DAO_POSE_DEBUG=1` logs `usesPose=0 ambient`
  for `bhn100cr_father` and `bhn100cr_duncan`; rendered 640×360 frame
  `native/build/scratch/node78_fix.png` shows the wide hall composition of
  `animation.jpg` with all figures in arms-down ambient/pose-0 stances (no
  A/T-pose). Full validation: `ctest` 41/41, `pytest` 458 passed/17 skipped,
  `compare_dialog --limit 200` 0 mismatches, `compare_cutplay --limit 30` 0
  mismatches.
- **Open:** exact engine ambient pattern per mapped creature
  `ambientAnimPattern` / existing blendtree state) is approximated by the
  viewer's tag-seeded ambient clip; an all-dialogue/all-cut data audit for
  pose -1 and missing cub entries is not yet automated; guard actor slot 8
  has no mapping and stays unbound.

## Phase 44.39 — corpus audit results (read-only, install data)

- **Command (reproducible):**
  `PYTHONPATH=src .venv/bin/python native/tools/audit_cuts.py "<install root>"
  --workers 10 --json native/build/scratch/cut_audit.json --tsv
  native/build/scratch/cut_audit.tsv --examples 8`
  (tool: `src/dao_port/cut_audit.py`; pure scene audit `audit_scene`;
  parallel worker processes; SDK-less, read-only; V2.2 payloads skipped).
- **Corpus scope:** resource index has 3,698 `.cut` names and 1,835 `.dlg`
  names. Loadable sweep audited 3,156 `.cut` files (542 V2.2 protected
  skipped), 1,754 `.dlg` files (81 V2.2 protected skipped), 288,431 actor
  slots, 35,306 cub trees (384 cuts authored with an empty cub field, 0
  missing resources), 32,534 embedded dialogue cuts and 2,719 CUTR
  references (0 unresolvable); no unreadable cut/dlg/cub.
- **Findings (107,403 total):**
  - `pose_minus_one` 92,216: camera 45,499, master 35,668; engine
    `Actor::UpdatePose` ignores pose when `usesPose = pose != -1` and leaves
    the mapped creature's ambient blendtree; viewer's ambient base fallback
    handles the entire class (no per-cut edits).
  - `empty_cub` 384: embedded cuts with empty `cub` field
    (`str510_morrigan.dlg` 127, `str000_ariane.dlg` 60,
    `str200_sec_mys_art.dlg` 47, `str210_statue.dlg` 44,
    `str200_templarhadley.dlg` 31, `str000_finn.dlg` 26,
    `str200_sandal.dlg` 17, `str000_dog.dlg` 12, ...). They use a stage
    (e.g. `2p_200_bronze_r.stg`) and pose 0 actors but no `.cub`/`.dlb`;
    node checks are skipped; missing-pose ambient fallback covers them.
  - `missing_pose` 4: `cir100_carroll.dlg` line 24/25 (`pose_100`),
    `ntb100cr_gheyna.dlg` line 7 (`pose_100`), `zevran_main.dlg` line 13
    (`pose_134`).
  - `missing_transition` 382: 270 delay 0 / 112 delay >0; top
    `transition_130_17` 21, `transition_0_2` 15, `transition_2_0` 14;
    `Actor::UpdatePose` clears a missing transition clip, so these degrade to
    delay/previous-pose + current pose, not bind pose.
  - `unbound_actor` 14,417 candidates, split by role:
    `utc_template_actor` 9,808 (standalone `.utc` templates such as
    `gen00fl_alistair` 850, `gen00fl_shale` 778, `pre100cr_knight_1` 379;
    party/cut-spawnable), `helper_actor` 3,891 (VFX 1 219, med_move 173,
    final/behind/side/lookat/noble anchors, pose -1 helper tags),
    `non_creature_area_object` 167 (door/placeable actors, e.g.
    `urn200ip_entrance`), genuinely unmatched `unbound_actor` 551 (top tags
    `den100ip_card_1` 130, `ntb100cr_elf_male_06` 46,
    `ntb100cr_halla_wounded` 42). These split leads from real binding gaps;
    area resolution is inferred from actor tags when a cut carries no area
    field, so unmatched tags are triage candidates rather than proven bugs.
- **Interpretation:** the only class touching `pose == -1` is covered by one
  shared rule; `empty_cub` is authored absence; `missing_transition` is
  authored omission handled by engine fallback; the actionable follow-ups are
  the 4 missing pose ids, 551 unmatched area actors, and viewer support for
  `.utc` template/party actors and cut placeables. JSON/TSV keep every slot
  with `source`, `actor_index`, `tag`, `role`, `pose`, `previous_pose`,
  `transition_delay`, `cub`, `node`, `area`, `dialogue`, `line`, `detail`;
  `dialogue_cut_references` lists the dialogue line refs of affected external
  cuts (2,711 cuts referenced).
- **Tests:** `tests/test_cut_audit.py` (7 tests: pose/transition/clip checks,
  missing cub vs empty cub, role classification template/helper/roles,
  area-unknown non-flagging) plus existing parser tests; full suite 465
  passed / 17 skipped, `ctest` 41/41, compare_dialog 200/0, compare_cutplay
  30/0.

## Phase 44.40 — SetStageByTag requires a cut StageResRef and a line stage tag

- **Datum (install):** `dog00cr_main.dlg` line 200 (root 200, strref 168755)
  line cut `25693_m.cut` has `CutsceneStageResRef` (cut field 5017) empty,
  `area=bhn100ar_castle_cousland`, `duration=20.0 s`, and
  line field 12100 `ConversationStageName=zz2p_100_dog`. Its 23 cut actors
  have world-space positions near the castle kitchen (player ≈
  (-66.84,37.77,3.0), Gilmore ≈ (-66.04,36.97,3.0), Camera 7 ≈
  (-64.95,41.44,4.36)); raw input `25693_m.cut` actor final positions confirm
  world coordinates. Line 201 (`dog_intro.stg`, 2.03 s) carries a stage
  resref and uses the placed `zz2p_100_dog` StageEntry at
  (-66.397,42.043,3.0), orientation (0,0,-0.8434,0.5373).
- **Engine (DAODecomp `594ba3be...`):**
  - `GameModeDialog.cpp:802`:
    `lineCutscene->SetStageByTag(ECBase::ECString(conversation->GetLineStageName(line)))`,
    return value ignored; `lineCutscene->Start()` always follows.
  - `Cutscene.cpp:2860 CutscenePlayer::SetStageByTag`:
    `if (g_clientExoApp != 0 && !stageResRef.empty() && tag.size() != 0)`.
    A cut with empty `stageResRef` (CutsceneStageResRef 5017) returns false
    before any stage lookup or loading. Ctor sets `stagePosition(0,0,0)`,
    `stageOrientation(0,0,0,1)` (line 6593), and `stageResource`/`stage` are
    only populated inside SetStageByTag (lines 2897–2902). `SetStage` also
    requires `stageResRef.size() != 0` (line 717).
  - With no stage resref, actor/camera curves are already world coordinates;
    `Actor::GetStageLocalPosition`/`GetWorldPosition` transform through
    identity stage placement.
- **Viewer fix:** gate the emulated stage lookup/placement/load on
  `!cut.stage.empty() && !line.stage_name.empty()`. Otherwise
  `cut_stage_placement` is identity, `cut_has_stage=false`, no `.stg` parse,
  and `sample_playback` uses the cut coordinates directly. For cuts with both
  values, keep `SetStageByTag` semantics: `stage_at_current_location`
  places the stage at speaker pos/facing party leader; else ARE
  `StageList` entry by line stage tag; skip only when a named stage is not
  placed.
- **Evidence:** before the fix, `DAO_TALK_NODE=200` logged `placement=
  'zz2p_100_dog' (-66.397,42.043,3.000)` and cut camera
  `(-1.39,83.39,7.36)` (beige void); after the fix, debug logs `stage=''
  line_stage='zz2p_100_dog' placement='' (0.000,0.000,0.000)`, camera
  `(-64.95,41.44,4.36)`, and `dog_fixed.png`/`dog200_late.png` render the
  kitchen walls, props, player/Gilmore and dog. Line 201 still logs
  `placement='zz2p_100_dog'` and renders its dog/bark shot.
- **Contract:** native `dao-area-view.cpp` dialogue-cut stage setup; no
  change to standalone `.cut` playback; future stage placement work should
  reproduce `CCArea::FindNearestNamedEntry` when same-tag entries differ and
  handle stage-less embedded cuts with empty stage resrefs (already covered
  by the identity path). Validation: `ctest` 41/41, `pytest` 465/17,
  compare_dialog 200/0, compare_cutplay 30/0.

