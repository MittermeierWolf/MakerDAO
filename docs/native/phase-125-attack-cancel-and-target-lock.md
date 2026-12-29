# Phase 125 — Movement cancels attacks and retains target strafe lock

## Problem

The controlled character kept swinging while WASD translated him, so the
attack clip played while the body slid across the floor; there was also no
target retention after a swing was interrupted.

## Original behavior (DAODecomp 594ba3be)

- Player movement is a Drive command: `PlayerSteering::ApplySteering` calls
  `CCCreature::SteerDrive` (0x006ADCF0) -> `QueueDriveCommand` (0x006A21C0)
  with `COMMAND_TYPE_DRIVE` (33). Adding a command consults the command
  behavior table and clears the current command; `CSCommandHandler::EndShared`
  (0x00746900) releases its subactions (including the Attack `Swing`
  subaction, 0x007A87C0) and `AttackEnd` (0x00746B30) clears root-motion
  flags, attack records, melee-ring claims and look-at/projectile state. The
  current swing does not keep running while walking.
- The attack clip blends into the movement animation; the viewer cancels the
  action with a short pose crossfade from the last swing frame to locomotion
  (0.28 s, `kAttackCancelBlendSeconds`) rather than snapping in one frame.
  Any attack impact not yet reached is dropped because the swing animation
  was interrupted before its `.evt` event id 1.
- `CCCombatData::attackTargetId` is set by attack orders
  (`GameModeExplore::Update`/target handling) and is not cleared when the
  attack command is canceled. It is cleared by `ClearTargetIfGone`
  (0x007C3490) and `CCCreature::LeaveCombat` (0x006ABBF0, which also queues
  the sheathe after `g_weaponSheatheDelayMinMs`/`MaxMs` 1000-3000 ms).
  `CCCreature::IsWithinCombatApproachRange` (0x006A8380) uses
  `attackTargetId` while `IsInCombat()`: non-ranged target within
  `target PersonalSpace + own PersonalSpace + g_combatApproachSlack (1.5 m)
  + g_combatApproachRangeExtra (0.25 m when hasMoveTarget is already set)`,
  and with a facing check.
- Inside that range the steering command calls `SetMoveTarget(id, true)`:
  `MovementController` has `hasMoveTarget`, `GetSpeed`
  (0x00A63120) returns `Game_CombatStrafeSpeed` (3.5 m/s for humans),
  `MovementAnimController::data.strafing=true`, and `ComputePlayRate`
  (0x00A6AA70) uses `anim_combat_strafe_speed` 2.0 (rate 1.75). `StepPosition`
  translates along the input `movementDirection` while `TurnTowardMovement`
  keeps `frame->direction` on the target, so the character strafes/circles
  around the target while facing it.
- `MovementAnimController::UpdateStrafeWeights` (0x00A6B9B0) blends the six
  directional combat clips from `combat_movement.anb` (`walkf`/`walkfl`/
  `walkfr` or `walkb`/`walkbl`/`walkbr`) using `straightShare =
  (90-angle)/90` forward or `(angle-90)/90` backward, and the left/right sign
  from `cross(movementDirection, facing).z`. `walkf` maps to
  `mh_m.cmov_wf.ani`, etc.

## Viewer changes

- `apr_base` field 10066 (hash `0xb04db298`) is parsed as `Appearance.radius`
  (personal space; 0.35 m for `Human`) in Python and C++ and seeded into
  `PlayerBody.personal_space` / `ActorBody.personal_space`.
- On any controlled movement input while an attack order exists, the viewer:
  - cancels the active controlled attack action (player body or controlled
    companion) with a 0.28 s crossfade from the last swing pose;
  - removes pending controlled-impact entries from the canceled swing;
  - clears the attack order (`combat_target_tag`) and records
    `target_lock_tag` with a 3.0 s lock (`kTargetLockSeconds`, matching the
    observed few-second retention; the engine keeps `attackTargetId` until
    target loss or `LeaveCombat`).
- While the lock is active and the target is within
  `1.5 + player.personal_space + target.personal_space` (+0.25 once strafing),
  movement keeps the character facing the target (player yaw toward target)
  while translating along the camera-relative input direction: the character
  strafes/circles. Speed switches to `Game_CombatStrafeSpeed` (3.5 m/s), and
  directional combat clips (`walkf`, `walkfl`, `walkfr`, `walkb`, `walkbl`,
  `walkbr`) are sampled and blended by the same `straightShare`/side weights
  as `UpdateStrafeWeights`, at rate 1.75.
- Moving out of approach range returns to normal facing/movement; target
  death or lock expiry clears the lock. Starting a new attack order clears
  the lock.
- `CombatAnimSet` now loads the five directional strafe clips from the
  combat movement tree; `PlayerBody` stores them and keeps the gait phase
  across directional clip changes.

## Verification

- `combat_open_save.das --attack rat_giant_07` with a movement key injected
  from frame 8:
  - `attack clip mh_c.sw_atk_v4.ani len=2.00 impact=0.93`;
  - then `movement cancels attack on bhn100cr_rat_giant_07 (swing blended
    out) target lock 3.0s`; no `player_placeholder_human_m hits ...` line
    appears, so the not-yet-landed impact was dropped;
  - `move:` debug lines show `strafe=1 angle=53 right=1`, then angle
    133→167→175 while target lock counts down 3.0→0.4 s and clears at 0.0;
    the hero moves and ends near the rat, still facing it, with the rat
    continuing its own attacks.
- Screenshot montage (frames 7/9/12/25): frame 7 is the mid-swing pose;
  frame 9 still carries the extended sword/shield silhouette rather than
  snapping to idle; frame 12 is an interpolated walk pose; frame 25 the hero
  walks/circles facing the rat.
- A normal no-movement attack run still swings, lands at the impact event,
  kills the rat and sheathes weapons afterwards.
- `tests/test_appearance.py` additionally asserts human radius 0.35; ctest
  51/51; pytest 515 passed, 20 skipped; targeted install tests pass.

## Still open

- Cancellation blend length is a viewer crossfade (0.28 s), not a measured
  engine blend constant.
- Target-lock retention is a viewer 3.0 s timer to match observed behavior;
  the engine keeps `attackTargetId` until target loss/`LeaveCombat`, and the
  post-combat weapon sheathe delay (1-3 s) is still not modeled.
- Only the controlled character's attack command is canceled by movement;
  movement-cancel semantics for hostile/follower attack records are not
  separately implemented.
