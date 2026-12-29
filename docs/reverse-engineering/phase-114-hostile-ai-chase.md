# Reverse-engineering — combat movement trees and hostile chase (phase 114)

## Source tables

| Resource | Container/entry | Size | SHA-256 |
|---|---|---|---|
| `combat_movement.anb` | `packages/core/data/anims.erf` / `combat_movement.anb` | 1360 | `1f075a8b32e7e3ed0ee2729b2653ab4b95a98873852db604d8932240ab7a9ed7` |
| `c_RODENTa_cbtmvt.anb` | `packages/core/data/abilities/mouseform.rim` / `c_rodenta_cbtmvt.anb` | 1070 | `a2f3db6e9f4a2bcf7b003b24d7df852db7d91e433bf1ec3294436590929c8270` |

Observed tree nodes (`.cub` `0xfb8` name / `0xfb9` clip):

- `combat_movement.anb`: `walkf` -> `mh_m.cmov_wf.ani`, `runf` ->
  `mh_m.cmov_rf.ani` (both looping flags 0); composite nodes `WalkForward`,
  `Walk`, `Run`, `Motion` have no clip.
- `c_RODENTa_cbtmvt.anb`: `walkf` and `runf` both -> `c_rat.run.ani`.

Previously parsed `apr_base.gda` `10021`/`10022` columns name the exploration
and combat movement trees (humanoid `movement.anb` / `combat_movement.anb`,
rat `c_RODENTa_expmvt.anb` / `c_RODENTa_cbtmvt.anb`); the viewer previously
used hard-coded `mov.walkf.ani` / `mov.runf.ani` for followers and now reads
the movement columns for hostile chase clips.

`apr_base.gda` movement columns are the game speed (m/s) and the animation
authored speed; playback rate is game/anim (same rule already used for the
player body in `player.cpp`).

## Behavioral choices (not engine-proven)

- 22 m aggro radius and 4.5 m run threshold are provisional viewer values;
  the shipped engine uses perception events/room and distance checks we have
  not decoded, and no line-of-sight/stealth/room gate is applied yet.
- Hostile chase reuses the ARL nav-grid A* (`find_path`) and stops at 1.65 m
  from the controlled character (contact reach in the viewer is 1.8 m).
- The 1.65 m stop and the facing update are viewer choices; the engine's
  `CCCreature` AI/tactics command queue is not modelled yet.
