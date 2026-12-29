# Phase 126 — Damage-triggered auto-retaliation

## Problem

When the controlled character stood still without a click order, hostile rats
could attack him indefinitely and he never swung back; only clicking a rat
(attack order) or controlling a companion caused attacks.

## Original behavior and engine hooks

The controlled character auto-defends when attacked without a click order
(user-confirmed original gameplay). The script/rules side exposes the pieces
used by that behavior:

- `EVENT_TYPE_DAMAGED` = 2 in `ScriptConst`; `GetAttackTarget(object)` and
  `CommandAttack(object, int)` are script commands (script.ldf ids 522 and
  566); `Orders::Attack` (0x007F6410) queues `COMMAND_TYPE_ATTACK` targeting
  the chosen attacker, and `GameModeExplore::AttackTarget` (0x0070B980)
  exposes `combatData->attackTargetId` as the controlled attack target.
- A hostile hit resolves through the attack `.evt` impact event and its
  target damage record; the viewer applies provisional 1-point damage at the
  same impact point (phases 118/122).

## Viewer changes

- On a hostile hit that lands on the controlled character, the attacker tag
  is recorded in `recent_hostile_attackers` (5 s window) and, when the player
  is not holding a movement command, becomes `auto_retaliate_target` if no
  auto target is already selected. `auto_retaliate_suppressed` is cleared by
  the hit.
- When there is no explicit `combat_target_tag` order, the auto target is an
  active hostile, the character is in combat range and not moving or locked
  in a draw/sheath action, the viewer issues a normal auto attack order with
  a `combat: <controlled> auto-retaliates against <attacker>
  distance=...` log. From there the existing controlled attack loop
  auto-approaches to melee reach, faces the target and swings on the normal
  cooldown.
- If the auto target dies, the next nearest hostile in the recent-attacker
  window is selected (so a swarm of rats that all hit the player is fought
  through in turn); when no recent attacker remains, the character stops
  auto-attacking.
- A movement command sets `auto_retaliate_suppressed` and clears the auto
  target until a hit lands while not moving, so movement still cancels the
  attack and triggers the phase 125 target-lock circle behavior instead of
  auto-chasing. Clicking a rat gives an explicit order which always takes
  precedence; if an explicit target dies, a recent attacker can become the
  auto target again.
- Target death clears the auto target; the auto order uses the same
  `combat_target_tag`, target lock clearing, pending-impact timing and
  death/sheath handling as the click/`--attack` order.

## Verification

- `stance_far.das` (rat_01 active at 12.12 m), 180 frames, no input, no
  `--attack`:
  - `combat: bhn100cr_rat_giant_01 aggros ... distance=12.12`;
  - rat attack/hit: `bhn100cr_rat_giant_01 hits player_placeholder_human_m
    for 1 damage (health 99/100)`;
  - `combat: player_placeholder_human_m auto-retaliates against
    bhn100cr_rat_giant_01 distance=1.71`;
  - player swing `mh_c.sw_atk_v4.ani ... impact=0.93`, then the player hit
    kills the rat and the death clip plays;
  - follow-up rats (07, 13) attack and the player automatically retaliates
    against each in turn.
- `speed_combat.das` (single rat at 12 m): hit -> auto-retaliates ->
  attack clip -> rat killed -> `party stance=0` -> sheathes.
- Movement suppression run (`combat_open_save.das --attack rat_07` with held
  W from frame 8): the explicit swing cancels (`movement cancels attack ...
  target lock 3.0s`), rat hits the player while moving, and no
  `auto-retaliates` line appears; the target-lock strafe/debug sequence is
  unchanged.
- Normal click/`--attack` runs still hit at impact, kill, and sheathe.
  ctest 51/51; pytest 515 passed, 20 skipped.

## Still open

- Auto-retaliation is damage-triggered, not a full tactics/behavior system:
  non-damaging hostile presence, ranged attacks, abilities, party tactics
  conditional rules and scripts calling `CommandAttack` from arbitrary
  scripts are not modelled.
- Engine combat-state/`EnterCombat`/`LeaveCombat` state transitions and the
  1-3 s post-combat sheathe delay remain viewer approximations.
