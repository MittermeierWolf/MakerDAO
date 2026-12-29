# Phase 117 — Hit reaction overlay (`bdmg`)

## What changed

- `Appearance` now parses the `apr_base.gda` overlay tree columns `10023`
  (`overlay_tree`, e.g. `humanoid_overlay.anb`) and `10024`
  (`overlay_override`), mirrored in the Python oracle's `Appearance` model.
- `CombatAnimSet` loads the overlay tree's `bdmg` node (humanoid
  `mh_o.rct_odmg_v1.ani`, 1.3 s) as `hit`; actor binding and player setup pass
  the appearance overlay tree with the other combat trees.
- Non-lethal damage now plays a hit reaction on the target:
  - `apply_creature_damage` (player or follower hitting a hostile) calls
    `trigger_hit_reaction(target_tag)` when the target survives; the clip is
    played as the body's one-shot action layer over locomotion, so the upper
    body (brows, head, chest, arms channels in the overlay clip) recoils while
    the legs and equipped weapon keep following the stance/locomotion clip.
  - Hostile melee hits on the controlled character call
    `trigger_hit_reaction(controlled_name())`; the hero uses the cached
    `hit_clip` in `PlayerBody`, a controlled companion uses the actor-body
    path.
  - A hit reaction is skipped while the target is already playing an action
    clip (attack swing) or is dead, so swings and death falls are not cut off.
  - `DAO_COMBAT_DEBUG=1` logs
    `combat: <tag> hit reaction clip mh_o.rct_odmg_v1.ani len=1.30` and the
    combat animation-set line now reports `overlay=... hit=1`.
- Rats have no resolvable overlay tree (`C_RODENTa_ovr.anb` is not in the
  install index), so they naturally have no `bdmg` reaction.

## Verification

- `Slot_2` scratch save with active rat 07 at 3 m, `--interactive --walk
  --no-hud --frames 20` with `DAO_COMBAT_DEBUG=1`:
  - `combat anim set tree=OW.anb fallback=humanoid.anb move=combat_movement.anb
    overlay=humanoid_overlay.anb attacks=6 die=1 ready=1 walk=1 run=1 hit=1`
  - `combat: bhn100cr_rat_giant_07 hits player_placeholder_human_m for 1 damage
    (health 99/100)`
  - `combat: player_placeholder_human_m hit reaction clip mh_o.rct_odmg_v1.ani
    len=1.30`
- `cmake --build native/build` clean; ctest 51/51; pytest 514 passed,
  18 skipped; `compare_actors.py --limit 8` 8/8 matched.

## Still open

- The `bdmg` clip currently uses the single action-clip layer rather than a
  true parallel upper-body overlay layer, so it replaces any other active
  action on those channels and starts only when no attack is already playing.
- Hit reactions are only triggered by the generic 1-point melee exchange;
  attack impact timing, miss/block/critical reactions and the engine
  weapon/defense formulas remain open.
