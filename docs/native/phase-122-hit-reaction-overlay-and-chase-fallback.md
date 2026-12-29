# Phase 122 — Partial-channel hit reaction overlay and hostile chase fallback

## Bug fixes

### Player hit reaction T-pose

The appearance overlay tree's `bdmg` clip (`mh_o.rct_odmg_v1.ani`, 45 channels)
only contains face, head/neck and `chest1`/`chest2` rotation tracks. Playing it
as a normal full-body action replaced every unanimated limb with the bind pose
(the A/T-pose in `animation_stag.jpg`) while the head/chest channels played.

- Added `dao::world::sample_overlay_poses_into` (declared in
  `animation.hpp`, implemented in `animation.cpp`): it starts from an already
  sampled base pose and only overwrites skeleton nodes that have channels in
  the overlay clip. Rotation channels replace the base rotation while keeping
  the base translation; translation channels add offsets to the base
  translation.
- `ActorBody::play_action_clip` and `PlayerBody::play_action_clip` gained an
  `overlay` flag. `trigger_hit_reaction` now plays `hit_clip`/`set->hit` as an
  overlay.
- While an overlay action plays, both actor/player samplers continue advancing
  the underlying locomotion/ready clip (with its normal playback rate and loop
  seam blend), sample the base pose, then apply only the overlay's channels.
  Full-body attack and death action clips keep the previous replace-all path.
- Because the hit clip only drives head/chest/face, the resulting pose is
  normal idle/walk legs and arms with a head/chest recoil.

### Hostile stuck/no-nav-route standstill

Hostile chase previously stayed put forever when no nav-grid route existed
(`distance > 2.5` + empty path) or when the planned route stopped making
progress. A hostile could then appear active (e.g. a freshly script-activated
team-25 rat after its predecessor died) but never walk over on its own.

- When a hostile has no nav route, it now attempts direct steering toward the
  controlled character; the existing 2D physics-ray wall/prop check still
  blocks walking through obstacles, and direct mode relaxes the nav-cell
  rejection so an off-grid player pocket remains reachable.
- Added `HostileChaseState::stuck_timer`/`direct_fallback`: if movement is
  blocked (zero step, off-nav in route mode, or ray-blocked) for 0.75 s the
  hostile toggles to/from direct steering and clears its path, so a bad route
  can never freeze it permanently.
- Debug hook: `hostile chase <tag> direct fallback` / `retry nav path`.

## Verification

- `combat_open_save.das` (`--interactive --walk --no-hud --frames 14
  --width 640 --height 360 --offscreen`), rat 07 hits the hero at 0.40 s and
  `mh_o.rct_odmg_v1.ani` starts: the render shows the hero in a normal
  asymmetric combat-ready/idle pose holding the sword, with a head/upper
  torso recoil — no A/T-pose limbs (previously all limbs snapped to bind pose
  as in `animation_stag.jpg`).
- Open-hall rat fight still logs stance, attack impact times, player/rat hits,
  death clip and stance exit.
- New native unit test `test_overlay_pose_preserves_untouched_nodes` in
  `animation_tests.cpp`: a body node without channels keeps its base pose
  bit-for-bit, while the head node keeps its base translation and takes the
  overlay's 90-degree rotation.
- Dynamic script activation chain: save with only rat 08 active; killing it
  emits `SetObjectActive bhn100cr_rat_giant_14=1` + type 1058 events, and rat
  14 aggros/chases/attacks on its own from both 2 m and ~7–11 m away
  (`rat08_kill_far.das`, `rat08_kill_left.das`). Fallback ensures it also
  moves if the nav route is missing/blocked from the player's standing cell.
- cmake build clean; ctest 51/51; pytest 515 passed, 18 skipped.

## Still open

- Hit reaction overlay is still a whole-clip channel merge rather than the
  engine's weighted upper-body layer stacking; simultaneous hit reactions and
  blending multiple overlay clips are not implemented.
- Scenarios where a hostile's nav route is blocked by a closed door still only
  steer directly until the physics ray blocks; door state/path replanning is
  not integrated into hostile pathfinding.
