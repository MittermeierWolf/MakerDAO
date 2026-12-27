# Reverse-engineering — formation side and arrival/tight tables (phase 91)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `src/AI/PartyFollow.cpp:390-449` defines the five 11-row tables:
  - `s_walkFormation` (already recorded in phase 88);
  - `s_arrivalFormation`: row0 (-1,-0.5), row1 (1,-0.5), row2 (0,-1),
    row3 (-2,-1), row4 (2,-1), row5 (-3,-1), row6 (3,-1), row7 (-1,-2),
    row8 (1,-2), row9 (-3,-2), row10 (3,-2);
  - `s_formationTight1`: (-1.38,-0.88), (1.38,-0.88), (0,-2.13),
    (-1.63,-3.25), (1.63,-3.25), (-3,-1.75), (3,-1.75), (-1,-2.75),
    (1,-2.75), (-3.38,-1.25), (3.38,-1.25);
  - `s_formationTight2`: (-1.25,-0.75), (1.25,-0.75), (0,-1.75),
    (-1.75,-2.5), (1.75,-2.5), (-3,-1.5), (3,-1.5), (-1,-2.5), (1,-2.5),
    (-3.25,-1.5), (3.25,-1.5);
  - `s_formationTight3`: (-1.13,-0.63), (1.13,-0.63), (0,-1.38),
    (-1.88,-1.75), (1.88,-1.75), (-3,-1.25), (3,-1.25), (-1,-2.25),
    (1,-2.25), (-3.13,-1.75), (3.13,-1.75).
- `PartyFollow::SlotLocation` (0x007605B0): if `party->formationSide == 0`,
  slot 0↔1; for slot > 2, odd slots increment and even slots decrement; the
  remapped index indexes the selected table. `arrival == true` always uses
  `s_arrivalFormation`; otherwise `g_debugPartyFollowFormation` 1/2/3/4 selects
  tight1/tight2/tight3/arrival, default walk.
- `CCParty::FlipFormationSide` (0x0062EB50): requires `sideFlipTimer > 0.26 s`,
  resets `followAccumulator = -0.5`, `sideFlipTimer = 0`, toggles
  `formationSide`. `CCParty` constructor sets `formationSide = 1`.
- `CCParty` click-move (``CCParty.cpp:3180-3220``) normalises the direction
  from leader to click and calls `FlipFormationSide()` when
  `dot(leader.orientation, direction) < 0` before computing follower
  destinations.

## Modelling choices

- The five tables and the side remap live in the pure `party_formation` module;
  viewer CLI exposes side and table directly for verification. Automatic
  `FlipFormationSide` on click-move and `WouldBeLocation`'s direct-path /
  `GetSafeLocation` fallback are not wired yet.
- Formation side remap is applied to the slot index before table lookup,
  matching the decomp order.

## Reproducible checks

- `dao-party-formation-tests` asserts representative rows of arrival, tight1,
  tight2, tight3, all side-0 remap pairs and rotated targets with side/table
  overrides.
- Viewer follower smoke on `follower_save.das` with
  `--party-slot bhn100cr_gilmore=0 --formation-side 0 --formation-style tight2`
  reports `formation slot=0` and target `(-51.40,11.45)`.
