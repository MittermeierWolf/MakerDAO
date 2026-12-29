# Phase 115 — Follower auto-attack and shared melee death handling

## What changed

- Non-controlled party companions (`ctx.active_party` members 1..N, or
  `PlotState.followers` when no explicit party is set) now auto-attack the
  nearest hostile creature within the 1.8 m melee reach:
  - each companion has its own `follower_attack_cooldowns` map entry with
    cooldown `max(1.2, attack clip length)`, matching the controlled attacker;
  - before a swing the companion turns toward its target (updates the area
    object orientation and live body world matrix), then calls
    `trigger_attack_animation(companion_tag)` so the follower plays its
    equipped weapon-set attack clip and swings its visible weapon;
  - the controlled character and hero are excluded, so switching to a
    companion via `F2`–`F4` does not double-attack from the AI loop.
- Extracted the player attack damage/death block into two shared lambdas
  inside the combat tick:
  - `apply_creature_damage(target, attacker_name, damage)` clamps max/health,
    logs `combat: <attacker> hits <tag> for <damage> damage (health a/b[ dead])`
    and invokes the death finalizer when health reaches zero;
  - `finalize_creature_death(target, dead_tag)` clears `active`, zeroes health,
    plays the combat/fallback death clip (or immediately hides the body when no
    death clip resolves), marks the script object dead/inactive, and dispatches
    `EVENT_TYPE_DEATH (4)` to the target's event script.
  - Hero ordered attacks, companion auto-attacks and larder kill counting now
    share the same death path; the camera/attack-target clears when its target
    dies from either source.

## Verification

- Scratch `Slot_2` save (which has `bhn100cr_gilmore` as follower) with
  Gilmore at `(-40.0, -2.5)`, active rat 07 at `(-40.0, -2.0)` and the player at
  `(-40.0, -5.0)`, `--interactive --walk --no-hud --frames 12`:
  - `equip weapon owner=bhn100cr_gilmore slot=0 item=gen_im_wep_mel_lsw_lsw mesh=w_lsw_ls01a_0.mmh`
  - `combat anim set tree=OW.anb fallback=humanoid.anb move=combat_movement.anb attacks=6 die=1 ready=1 walk=1 run=1`
  - `combat: bhn100cr_gilmore attack clip mh_c.sw_atk_v4.ani len=2.00`
  - `combat: bhn100cr_gilmore hits bhn100cr_rat_giant_07 for 1 damage (health 0/1 dead)`
  - the rat's death clip/EVENT_TYPE_DEATH script events still run after the
    follower kill.
- Existing hero order test (`--attack` path) uses the same helper; the
  previous phase 114 and 113 checks remain green.
- `cmake --build native/build` clean; ctest 51/51; pytest 514 passed,
  18 skipped.

## Still open

- Auto-attack is reach-based only; followers do not chase or pick ranged
  targets, and their target selection is nearest-within-reach rather than the
  controlled character's attack target.
- Damage is still the provisional 1-point contact value; engine weapon/defense
  formulas, attack rolls, saved player stats, hit reactions, combat-ready
  stances and HUD health bars remain open.
