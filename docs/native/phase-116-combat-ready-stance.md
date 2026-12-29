# Phase 116 — Combat-ready stance (drawn weapons in hand)

## What changed

- While the party is in combat the hero and companions now swap out of the
  exploration idle/walk/run clips into the combat-ready set:
  - hero `PlayerBody` loads `pause` (ready), `walkf` and `runf` clips from the
    equipped weapon set and its appearance combat movement tree
    (`mh_c.sw_rdy.ani` / `mh_m.cmov_wf.ani` / `mh_m.cmov_rf.ani` for the
    longsword), with rates `game_*_speed / anim_combat_speed`.
  - `PlayerBody::advance_animation` selects `ready_clip` when standing and
    `combat_walk_clip`/`combat_run_clip` when moving; the existing crossfade
    handles the stance and exit transitions.
  - area actors (`ActorBody`) gained a `set_combat_stance` swap: it saves the
    exploration idle/walk/run clips, applies the weapon set's `ready`/
    combat-movement clips while active, and restores the exploration clips
    (including an immediate idle-clip switch) when combat ends.
  - hostile creatures enter their stance when they aggro (within 22 m) and
    leave it when the controlled character is out of aggro range; the party
    enters its stance when an attack order is active or any active hostile is
    within 16 m.
  - companion movement/attack rates now use the owning body's rates (combat
    rates while in stance) instead of borrowing the hero's exploration rates.
- Because the combat-ready and combat-movement clips key the `Prop01`/
  `Prop02` sockets, the equipped weapon is visibly held in the hand during
  the stance/attack and returns to its sheathed/hip position on leaving combat.
- `DAO_COMBAT_DEBUG=1` logs `combat: party stance=1|0 (ready=... combat_walk=... combat_run=...)`.

## Verification

- Scratch `Slot_2` save with active rat 07 at 3 m (`combat_chase_save.das`),
  `--interactive --walk --no-hud --frames 10 --offscreen`:
  - `combat: party stance=1 (ready=1 combat_walk=1 combat_run=1)`
  - `combat anim set tree=OW.anb ... move=combat_movement.anb ... ready=1 walk=1 run=1`
  - frame 10 capture: hero stands in the ready stance (legs apart, torso
    forward) holding the longsword upright in a hand in front, with the rat
    attacking in reach.
- Scratch `Slot_2` save with `--attack bhn100cr_rat_giant_07` at 1.6 m
  (`combat_open_save.das`), 25 frames:
  - `party stance=1`, swing `mh_c.sw_atk_v4.ani`, rat death clip
    `c_rat.die.ani`, death script events, then
    `combat: party stance=0 (ready=1 combat_walk=1 combat_run=1)`.
- Follower phase-115 smoke still logs Gilmore attacking with the longsword in
  hand; `cmake --build native/build` clean; ctest 51/51; pytest 514 passed,
  18 skipped.

## Still open

- Stance detection is a provisional 16 m party radius around the controlled
  character (plus an active attack order); no per-actor combat state or
  line-of-sight/room perception yet.
- No drawn/sheathed enter/exit animation clips are played (the `enter`/`exit`
  nodes exist in the weapon trees); stance changes use the normal 0.22 s
  crossfade.
- Hit reactions, attack-impact timing tied to animation events, and engine
  weapon/defense damage formulas remain open.
