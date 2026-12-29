# Reverse-engineering — draw/sheath movement lock and combat speed (phase 124)

Facts read from DAODecomp commit `594ba3be` (function behavior/addresses and
data column hashes only; no decomp code copied) and `apr_base.gda` extracted
from the retail install.

## Draw/sheath drops walk

- `CSSubActionHandler::DrawOrSheathe` (0x007A26E0): chooses Draw/Sheathe or
  CombatDraw/CombatSheathe (animation ids 100/101/177/178), queues the clip
  through subaction 0x25 (`PlayAnimation`) when the creature has it; otherwise
  flips `SetWeaponsDrawn` and runs Draw/SheatheFallback or
  `SetCombatTrees`.
- `CSSubActionHandler::PlayAnimation` (0x007A4390): on first execution calls
  `owner->Play(anim, speed, rate, true)`, applies placement, then calls
  `creature->DropWalk()`. Thus every full-body PlayAnimation (including
  weapon draw/sheath) clears locomotion.
- `CCCreature::DropWalk` (0x006A2A20): `Movement()->Clear()` and
  `movementController.SetState(0)`.
- Enter/exit `.evt` files have MovementSound (17), FootDown (14),
  Equip/Unequip (3/4/5/6) and BlendStart (11) events, but no MovementLock
  (23); the movement stop is the `DropWalk` call, not an animation event.

## Combat speed columns and functions

`apr_base.gda` row `Human` (row id 6):
- anim walk `0xcd9cc343` = 1.54, anim run `0xbd6d4446` = 3.62,
  anim combat strafe `0x7fb8c4e9` = 2.0, anim combat `0x10727878` = 3.62;
- game walk `0x958f23c8` = 1.54, game run `0xa0dcd78c` = 6.0,
  game combat strafe `0x03186054` = 3.5, game combat `0x0dc3ebb2` = 4.66.

- `CCCreature::SetCombatTrees` (0x006A7F30) calls
  `movementController.SetCombatSpeed(on != 0)`.
- `MovementController::SetCombatSpeed` (0x00A631D0) stores `combatSpeed` and
  calls `MovementAnimController::SetCombat(combat)` (0x00A6BE40), which swaps
  `movement.anb` (movement tree `movementTreeName`) with
  `combat_movement.anb` (`combatTreeName`), stops leaf clips and updates
  modes.
- `MovementController::GetSpeed` (0x00A63120):
  - `combatSpeed` true: column
    `(hasMoveTarget ? 0xf55474a2 : 0) + 0x0dc3ebb2`; with no move target =
    `0x0dc3ebb2` (4.66); with move target wraps to `0x03186054` (3.5).
  - `combatSpeed` false: state 1 -> `0x958f23c8` (1.54), otherwise
    `0xa0dcd78c` (6.0); states 0/3/4 return 0.
  - Combat ignores walk/run state: `state` 1 and 2 both read the combat
    column.
- `MovementController::PushAnimInput` sets
  `animationController->data.strafing = combat && hasMoveTarget`; near a
  combat target `SetMoveTarget(target, true)` is set (CSSubActionHandler
  around 0x007A3400 and steering code), otherwise `ClearMoveTarget`.
- `MovementAnimController::ComputePlayRate` (0x00A6AA70): combat + strafing
  uses `animSpeeds[2]` (2.0) else `animSpeeds[3]` (3.62); `highGameSpeed` is
  `gameSpeeds[2]` (4.66); low=high so the ratio is `speed / animSpeed`:
  non-strafe 4.66/3.62 = 1.287, strafe 3.5/2.0 = 1.75.
- `combat_movement.anb` nodes: `walkf` -> `mh_m.cmov_wf.ani` (0.967 s),
  `runf` -> `mh_m.cmov_rf.ani` (0.967 s), plus directional walkfl/walkfr/bl/b/br
  and run lean clips. Exploration `movement.anb`: `walkf` ->
  `mh_m.mov_wf.ani`, `runf` -> `mh_m.mov_rf.ani` (both 1.167 s).

Viewer implications recorded in `docs/native/phase-124-stationary-draw-and-combat-speed.md`:
movement is blocked while enter/exit plays (matching DropWalk), combat
movement uses 4.66 m/s forward / 3.5 m/s non-running or close pursuit, and
combat locomotion playback rates become 1.287 (runf) / 1.75 (walkf).
