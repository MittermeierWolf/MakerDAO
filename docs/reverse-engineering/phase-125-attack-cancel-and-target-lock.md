# Reverse-engineering — attack cancel, target lock and combat strafe (phase 125)

Facts read from DAODecomp commit `594ba3be` and the retail `apr_base.gda` /
`combat_movement.anb` data. No decomp code copied.

## Movement cancels the attack command

- `PlayerSteering::Update` (0x00764150) -> `UpdateDirection` (0x00763CD0) ->
  `ApplySteering`/`CCCreature::SteerDrive` (0x006ADCF0) ->
  `CCCreature::QueueDriveCommand` (0x006A21C0): inserts a command of type
  `COMMAND_TYPE_DRIVE` (33) via `AddCommand` with default mode (-1), which
  reads the command behavior table (`g_rules` table 0x5e, columns
  `0xed36668a`/`0x7569547a`). Clearing the current command calls
  `CCObject::ClearCurrentCommand` -> `CurrentActionQueue::ReleaseSubActions`;
  this removes the Attack command's subactions (AttackPrepare 0x007A6150 ->
  TurnToObject + Swing 0x007A87C0).
- `CSCommandHandler::EndShared` (0x00746900) resets attack records
  (`GetMainHandAttackRecord`/`GetOffHandAttackRecord` result/targetId/
  effectId=-1), clears attackDuration/aimLoopDuration, releases melee ring
  claims/look-at/projectiles, and resets root-motion flags.
  `CSCommandHandler::AttackEnd` (0x00746B30) calls `ClearRootMotionFlags` and
  `EndShared`; on failed/ranged clear it plays `Play(1, 1.0f, -2.0f, 1)`.
  Player attack and DrawOrSheathe subactions use `PlayAnimation` (0x007A4390).
- `CCCombatData` (`include/CCCombatData.h`): +0x4 `attackTargetId`, +0x0
  `combatState`; `attackTargetId` is set in `GameModeExplore` on attack
  orders and in `CSCommandHandler::UseAbilityStart`, and cleared in
  `CCCombatData::ClearTargetIfGone` (0x007C3490) and
  `CCCreature::LeaveCombat` (0x006ABBF0).

## Target approach strafe lock

- `CCCreature::IsInCombat` = `combatData->combatState == 1` (0x006A2434-ish
  return). `CCCreature::IsWithinCombatApproachRange` (0x006A8380):
  requires `IsInCombat()`, target object valid/active, no ranged weapon;
  radius = `target PersonalSpace() + PersonalSpace() + g_combatApproachSlack
  (1.5) + (movementController.hasMoveTarget ? g_combatApproachRangeExtra
  (0.25) : 0)`; checks distance to target (and to 0.1 m ahead) and when
  `checkFacing` requires dot(moveAhead, targetDir) >= 0.
- `CSSubActionHandler::Drive` (0x007A8C20) calls
  `IsWithinCombatApproachRange(&id, &direction, true)` and then
  `MovementController::SetMoveTarget(id, true)` or `ClearMoveTarget`.
- `MovementController::GetSpeed` (0x00A63120) with `combatSpeed` and
  `hasMoveTarget` returns `0x0dc3ebb2 + 0xf55474a2` = `0x03186054` =
  `Game_CombatStrafeSpeed` (3.5 m/s for Human), instead of the forward combat
  speed 4.66.
- `MovementController::PushAnimInput` sets
  `MovementAnimController::data.strafing = combat && hasMoveTarget`.
  `ComputePlayRate` (0x00A6AA70) uses `animSpeeds[2]` =
  `anim_combat_strafe_speed` (2.0), giving rate 3.5/2.0 = 1.75.
- `StepPosition` (0x00A63D50) translates by `movementDirection * step`; when
  `hasMoveTarget`, `DirectionToTarget`/`SetDesiredFacing` aim the facing at
  the target and `TurnTowardMovement` (0x00A63B20) rotates `frame->direction`
  (the facing) toward the target while position moves along the input
  direction — i.e. strafing/circling around the target.
- `MovementAnimController::UpdateStrafeWeights` (0x00A6B9B0) and
  `ComputeMoveFlags` (0x00A6A0B0): angle between movementDirection and
  facing; `<89°` forward sector `walkf` weight `(90-angle)/90` plus
  `walkf[lr]` weight `1-straightShare`, `>91°` backward `walkb`/`walkb[lr]`;
  left/right from `Vector3::Cross(motion, heading).z` (`<0` left flags 0x10,
  else right 0x20). `combat_movement.anb` nodes: walkf/`mh_m.cmov_wf.ani`,
  walkfl/`mh_m.cmov_wfl.ani`, walkfr/`mh_m.cmov_wfr.ani`, walkb/
  `mh_m.cmov_wb.ani`, walkbl/`mh_m.cmov_wbl.ani`, walkbr/`mh_m.cmov_wbr.ani`,
  runf/`mh_m.cmov_rf.ani` (all 0.967 s).

## Personal space column

- `CAppearance::SetRadius` reads `apr_base.gda` column hash `0xb04db298`
  (row field 10066); Human value 0.35 m, Elf 0.35, Dragon 0.92 (see earlier
  row dump). `CCreature::PersonalSpace` returns `appearance->radius`.
  Viewer now parses field 10066 into `Appearance.radius` and seeds player and
  actor bodies.

Viewer approximates the post-cancel retention with a 3.0 s target-lock
timer (observed "few seconds"; engine keeps `attackTargetId` until target
loss/LeaveCombat, whose sheathe delay is `g_weaponSheatheDelayMinMs=1000`,
`g_weaponSheatheDelayMaxMs=3000`), and uses a 0.28 s crossfade for the
canceled attack clip. Directional strafe blending and speed/rate are
data/engine-derived as above.
