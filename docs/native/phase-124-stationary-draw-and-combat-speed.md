# Phase 124 — Stationary draw/sheath and combat movement speed

## Stationary draw/sheath animation

Problem: while `enter`/`exit` played, the full-body equip clips override the
legs, but the player could still translate with WASD, sliding across the floor
with non-walking legs.

Original behavior (`CSSubActionHandler::DrawOrSheathe` 0x007A26E0): the draw
or sheathe clip is queued as a full-body `PlayAnimation` subaction (0x25).
`CSSubActionHandler::PlayAnimation` (0x007A4390) calls
`CCCreature::DropWalk()` (0x006A2A20) when the clip starts, which clears the
movement path and sets `MovementController` state to idle. The character
therefore stands still for the whole draw/sheath animation and resumes moving
after it finishes.

Changes:
- `PlayerBody` and `ActorBody` gained `action_locks_movement`, cleared by
  `play_action_clip`, set when the weapon draw (`enter`) or sheathe (`exit`)
  action starts, and cleared when that action finishes or is overridden.
- Player keyboard movement, player attack auto-approach, follower slot
  movement and separation steering, and hostile chase translation are
  suppressed while the body's `action_locks_movement` is set. Movement
  commands held during the animation resume on the first frame after the
  clip ends.
- Noclip (debug-only) is unchanged.

Verified with held-W synthetic input (`DAO_SIM_INPUT`, `DAO_MOVE_DEBUG=1`):
- `stance_far.das`: `move: frame=10 ... stance=1 lock=1 moving=0` and
  `frame=20 ... lock=1 moving=0` (position identical), then after
  `equip: ... draw action ended/overridden (playing=0)` the frame 30 log has
  `lock=0 moving=1` and the player advances.
- `combat_open_save.das --attack rat_giant_07` held-W: after the rat dies,
  `equip: ... sheathes weapon clip=mh_c.ow_ext.ani`, frames 50 and 60 log
  `lock=1 moving=0` at the same position; after the sheathe action ends frame
  70 logs `lock=0`.

## Combat movement speed — confirmed in the original

Yes, combat movement is slower than the default exploration gait. From
`apr_base.gda` row `Human` and `MovementController::GetSpeed` (0x00A63120):

| State | engine source | Human m/s |
|---|---|---|
| Exploration walk (state 1) | `Game_WalkSpeed` 0x958f23c8 | 1.54 |
| Exploration run (state != 1) | `Game_RunSpeed` 0xa0dcd78c | 6.0 |
| Combat, no move target | `Game_CombatSpeed` 0x0dc3ebb2 | 4.66 |
| Combat, move target/strafe | 0x0dc3ebb2 + 0xf55474a2 = 0x03186054 (`Game_CombatStrafeSpeed`) | 3.5 |

`CCCreature::SetCombatTrees` (0x006A7F30) calls
`MovementController::SetCombatSpeed` (0x00A631D0), which sets `combatSpeed`
and calls `MovementAnimController::SetCombat` (0x00A6BE40). `SetCombat` swaps
the movement tree (`movement.anb` -> `combat_movement.anb`) and updates the
leaf names; `GetSpeed` then always uses the combat column regardless of
walk/run state (combat has one forward speed, with 3.5 only for move-target
strafing). `MovementAnimController::ComputePlayRate` (0x00A6AA70) uses
`anim_combat_speed` 3.62 (forward) or `anim_combat_strafe_speed` 2.0
(strafing) and `speed / anim_speed`, giving rates
`4.66 / 3.62 = 1.287` forward and `3.5 / 2.0 = 1.750` strafing. The combat
movement tree clips are `walkf` -> `mh_m.cmov_wf.ani` and `runf` ->
`mh_m.cmov_rf.ani`.

So the default viewer exploration jog (6.0 m/s) was 29% faster than the
engine's 4.66 m/s combat speed, confirming the impression; the old viewer
also played the combat clips at rates derived from the exploration speeds
(0.425 / 1.657) instead of 1.75 / 1.287.

Viewer changes:
- `PlayerBody` and `ActorBody` carry `combat_speed` and
  `combat_strafe_speed` seeded from `apr_base` `game_combat_speed` /
  `game_combat_strafe_speed`; combat animation rates are seeded from
  `game_combat_speed / anim_combat_speed` (1.287) and
  `game_combat_strafe_speed / anim_combat_strafe_speed` (1.75).
- Player movement (normal input, attack auto-approach), follower movement
  and hostile chase use `combat_speed` for the running gait and
  `combat_strafe_speed` for the non-running/slow fight while in combat
  stance; the existing `combat_run_clip`/`combat_walk_clip` choices match the
  rates above.
- `DAO_COMBAT_DEBUG=1` now logs
  `combat: speeds walk=... jog=... combat=... strafe=... combat_rates ...`.

Verification:
- Log: `combat: speeds walk=1.54 jog=6.00 combat=4.66 strafe=3.50
  combat_rates walk=1.750 jog=1.287`.
- `speed_explore.das` held-W: 2.997 m and 3.000 m per 10 frames
  (dt = 0.05 s -> 6.0 m/s).
- `speed_combat.das` held-W: frames 10 and 20 parked at the same position
  (`lock=1`, draw playing), then 2.33 m per 10 frames after unlock
  (10 * 0.05 s * 4.66 m/s = 2.33 m, i.e. 4.66 m/s).
- `stance_far.das`: rat_01 still aggros/attacks/hits, Gilmore and player
  draw with the new rates; no movement regression.

Python test `tests/test_appearance.py` asserts the human appearance's
exploration/combat game and animation speed columns; passes with the retail
install.

## Still open

- The viewer does not yet implement lateral strafing/move-target facing
  (combat `walkf` strafe clips and `data.strafing`), so the 3.5 m/s column is
  used for the walk toggle/close pursuit rather than true strafing around a
  target.
- Combat draw/sheath still uses normal `enter`/`exit`; quick clips and the
  1-3 s post-combat sheathe delay from `CCCreature` remain unimplemented.
