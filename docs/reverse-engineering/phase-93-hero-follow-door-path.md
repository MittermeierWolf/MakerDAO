# Reverse-engineering — hero follow through the kitchen door (phase 93)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23` (no new decomp fact required for
this fix; engine-side facts are recorded below for context).

## Observed data

- `bhn100ar_castle_cousland.are` placeable `bhn100ip_dr_sm_wd_pt` at
  `(-58.50, 25.19, 3.04)`, `initial_state = 0`; this is the kitchen/hall
  doorway. In the viewer, `initial_state = 0` maps to a closed, useable door
  (`DoorBody::open = false`, `locked = false`) with a collision body attached.
- `DAODecomp` `CCParty::SetSelection` / `SetControlled` facts from phase 92
  remain the model: the controlled creature is the first selected creature;
  the previous active-party leader becomes follower index 0 and gets
  formation slot `leaderIndex - 1`.
- `CCParty` click-move and `PartyFollow` use nav-grid paths plus physics
  movement in the original; a follower does not move in a straight line across
  non-walkable/door-frame cells. The phase-92 straight-line hero step was a
  viewer simplification, not an engine behavior.

## Verifiable checks

- Kitchen closed-door run: hero capsule stops at the closed door.
- Kitchen open-door run: after `E` opens `bhn100ip_dr_sm_wd_pt` and `F2`
  selects `bhn100cr_gilmore`, the hero path trace reaches the formation target
  outside at `(-53.85, 12.05)`.
- Reverse open-door run: after opening the door and `F3` selecting
  `bhn100cr_cook`, the hero reaches `(-63.42, 35.11)` inside the kitchen.
- `ctest`: 50/50; viewer build clean.
