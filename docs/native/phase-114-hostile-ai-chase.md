# Phase 114 — Hostile AI aggro, chase and attack facing

## What changed

- Active hostile creatures (group-hostile, alive, in a loaded area) now
  perceive the controlled character within 22 m and aggro:
  - they nav-path toward the controlled character with the same ARL nav-grid
    A* (`find_path`) followers use, re-planning when the target moves more
    than 0.65 m or the path is consumed, and falling back to direct movement
    only when close or when no nav grid exists;
  - they stop at melee reach (1.65 m), turn to face the controlled character,
    restore their idle clip and use the existing 1.5 s hostile attack tick;
  - while moving they use the appearance combat movement tree's `walkf`/`runf`
    clips (`combat_movement.anb` for humanoids, `c_RODENTa_cbtmvt.anb` for
    rats) with the creature's `apr_base` movement speeds and animation rates;
  - facing updates the area object orientation and the live actor's world
    matrix so the body and its attached weapon point at the target;
  - `DAO_COMBAT_DEBUG=1` logs `combat: <tag> aggros <controlled> distance=...`,
    periodic `hostile chase ...` state, and blocked-step reasons.
- The controlled attacker now faces its ordered target on the swing (hero yaw
  for the player body; area-object orientation and body world for a controlled
  companion).
- `CombatAnimSet` carries the combat movement tree's `walk`/`run` clips; live
  area actors remember their idle clip (so leaving chase restores the correct
  ambient/idle loop) and their appearance walk/run speeds and animation rates.

## Behavior notes

- All 18 larder rats are activated by the quest script; only those within the
  22 m perception radius aggro. Hostiles remain out of combat while a dialogue,
  cutscene or script cut is active (the combat tick is skipped then).
- `follower_heading_clear` wall probes are used only for direct/non-nav
  movement; nav-waypoint steps rely on the nav grid's walkability instead (the
  first rat chase attempt was blocked by a prop ray before the waypoint turn).

## Verification

- Scratch `Slot_2` save with rat 07 active at `(-40.0, -2.0)` and the player at
  `(-40.0, -5.0)` (3.0 m), `--interactive --walk --no-hud --frames 100`:
  - `combat: bhn100cr_rat_giant_07 aggros player_placeholder_human_m distance=3.00`
  - `combat anim set tree=c_RODENTa_cbt.anb fallback=c_RODENTa_exp.anb move=c_RODENTa_cbtmvt.anb attacks=2 die=1 ready=1 walk=1 run=1`
  - the rat closes from 3.0 m to melee reach without a click, then
    `combat: bhn100cr_rat_giant_07 attack clip c_rat.attk_v1.ani len=0.63` and
    `combat: bhn100cr_rat_giant_07 hits player_placeholder_human_m for 1 damage`
    repeat on the hostile cooldown (health 99/100, 98/100, ...).
- `cmake --build native/build` clean; ctest 51/51; pytest 514 passed,
  18 skipped.

## Still open

- Followers still only auto-follow and carry equipped weapons; they do not yet
  auto-attack hostiles in reach.
- Aggro is geometric range only (22 m, no line-of-sight/room/stealth check).
- Chase movement is nav-path driven without per-hostile Jolt capsules or actor
  obstacle avoidance; it ignores doors that are closed (no dynamic nav update).
- Engine weapon/defense damage formulas, saved player stats, attack impact
  timing/hit reactions and combat HUD bars remain open.
