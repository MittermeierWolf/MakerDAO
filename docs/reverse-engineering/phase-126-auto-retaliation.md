# Reverse-engineering — controlled-character retaliation hooks (phase 126)

Facts from DAODecomp commit `594ba3be`, retail script metadata and user
observation. No decomp code copied.

## Script and order hooks

- `ScriptConst::EVENT_TYPE_DAMAGED = 2` (script constants / `script.ldf`).
- `object GetAttackTarget(object oCreature)` = script command 522; returns
  the creature's current `combatData->attackTargetId` (`GameModeExplore::
  AttackTarget` 0x0070B980 returns it, or -1 when dead).
- `command CommandAttack(object oTarget, int nForcedResult = COMBAT_RESULT_INVALID)`
  = script command 566; orders a creature to attack a target.
- `Orders::Attack` (0x007F6410): queues `COMMAND_TYPE_ATTACK` (1) with the
  target object in `CDataArrays[0]` and fires `EVENT_TYPE_ON_ORDER_RECEIVED`.
- `CCCreature::SetCombatState` (0x006AE0A0): state 1 calls `EnterCombat`
  (0x006ABA40; humanoids draw weapons if not drawn, queues `0x27` with
  argument 1 if idle, or plays overlay draw when moving; `SetCombatTrees(1)`),
  other values call `LeaveCombat` (0x006ABBF0; clears `attackTargetId`, queues
  sheathe `0x27` with argument 0 after 1-3 s when idle, or plays overlay
  sheathe while moving; `SetCombatTrees(0)`).
- `CSCommandHandler::AttackEnd` / `EndShared` clear attack records (see
  phase 125 doc). Attack damage is resolved from animation impact events
  (`.evt` event id 1) and `SetAttackResult`/impact effect records.

## Viewer rule

The controlled character in the viewer gets no attack order automatically
unless a hostile hit lands on him; that hit records the attacker for 5 s and
sets the auto target when the player is not moving. The auto order is a
normal `combat_target_tag` attack order (`auto-retaliates against <tag>`),
so approach, facing, swing timing, cooldown, pending impacts, death and
sheath all use the existing engine-derived paths. Movement suppresses auto
retaliation until the next hit, matching the phase 125 Drive-command
cancellation of attack orders. If the auto target dies, the nearest hostile
in the recent-attacker window is selected.

The 5 s attacker window and movement suppression are viewer policy choices;
the original behavior was confirmed in play, and the script/engine hooks
above are the integration points the original scripts/orders use.
