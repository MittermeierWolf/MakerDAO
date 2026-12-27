# Reverse-engineering — party follow formation and capsule spacing (phase 88)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `PartyFollow` (`include/PartyFollow.h`, `src/AI/PartyFollow.cpp`,
  `src/AI/PartyFollowSlotOffset.cpp`) owns static 11-row `FormationRow` tables
  `s_walkFormation`, `s_arrivalFormation`, `s_formationTight1`,
  `s_formationTight2`, `s_formationTight3`. Each row is `{x, y, z, w}` in
  leader-local axes (positive x right/lateral, negative y behind the leader).
  The default walk table rows are:
  - 0: `(-1.5, -1.0)`, 1: `(1.5, -1.0)`, 2: `(0.0, -2.5)`,
    3: `(-1.5, -4.0)`, 4: `(1.5, -4.0)`, 5: `(-3.0, -2.0)`,
    6: `(3.0, -2.0)`, 7: `(-1.0, -3.0)`, 8: `(1.0, -3.0)`,
    9: `(-3.5, -1.0)`, 10: `(3.5, -1.0)`.
  - `PartyFollow::GetSlotLength(slot)` (0x00760520) is the horizontal offset
    length; slots >= 11 return `5.0`.
  - `FormationRow::SlotOffsetLocation(leaderPos, leaderDir)` (0x00A38A40)
    normalises the row xyz, rotates by `Quaternion::FromYawPitchRoll(ToAngle(leaderDir), 0, 0)`
    and scales by the original offset length, then adds to `leaderPos`.
  - `PartyFollow::SlotLocation` (0x007605B0) uses `formationSide` to swap
    slots 0/1 and swap odd/even slots above 2 when `formationSide == 0`;
    default `formationSide` is 1 (`CCParty` constructor). It selects
    `s_walkFormation` normally (or a tight/arrival table under
    `g_debugPartyFollowFormation`), and when an area is supplied checks
    `MovementPath::IsFree` and falls back to `area->NearestFree(&position,
    direction = leaderPos - out, 2.0f, ...)`.
  - `PartyFollow::WouldBeLocation` (0x00760810) uses the leader's
    `movementDirection` when its length >= 0.99, otherwise orientation, and
    maps slot > 10 to `area->GetSafeLocation(... 4.0f ...)`.
- `CCParty::GetFollowerSlot(followerId, leaderId)` (`src/Game/CCParty.cpp:1305`):
  - `followerIndex = IndexOfActiveMember(followerId)`, `leaderIndex =
    IndexOfActiveMember(leaderId)`;
  - `followerIndex == 0` returns `leaderIndex - 1`;
  - `followerIndex > 0` returns `followerIndex - 1`;
  - otherwise `nonPartyFollowerIds.IndexOf(id) >= 0` returns
    `activeCount + nonPartyFollowerIndex - 1`, else `-1`.
- `PartyFollow::Update` (0x00760DC0) reads leader controlled creature, skips
  dead/missing followers, computes `slot = GetFollowerSlot(followerId,
  leaderId)`, skips `slot >= 0xb`, and calls `WouldBeLocation(..., false)`.
  `PartyFollow::ShouldMove` (0x00760980) compares follower distance to a
  target (leader goal when moving) against `follower->PersonalSpace() +
  slotLength[slot] + g_followSlack (2.0)` and adds `2.0` when the leader is
  stopped (movement state 0 or 4).
- `CCCreature::PlaceInPartyFormation` (0x006AA440):
  `slot = GetParty()->GetFollowerSlot(followerId, leaderId)`, then
  `PartyFollow::SlotLocation(leaderId, controlled->position,
  controlled->orientation, slot, this, GetArea(), position, arrival=true)`.
- `CCParty::GetFollowerWouldBeLocation` (0x00632640) and
  `GetFollowerFormationPositionForControlled` (0x00632BB0) wrap
  `partyFollow->WouldBeLocation(follower, leader, slot, 0)`.

## Modelling choices (not engine facts)

- The viewer uses the walk table only and keeps `formationSide = 1`; the
  arrival/tight tables and `FlipFormationSide` are not wired.
- Leader yaw is the viewer's current `player_yaw` in the same Z-up convention
  used by actor placement; the local `(x, y)` offset is rotated with a standard
  2D rotation and translated by `(player_x, player_y)`.
- Slot assignment in the viewer:
  - an explicit `--party-slot <tag>=<slot>` (last/first matching override;
    slots 0..10) wins;
  - `--party` order maps active-party companion index `i >= 1` to walk slot
    `i - 1` (active leader is index 0);
  - without `--party`, followers are ordered by `PlotState.followers` (a
    sorted set of tags) and pick the first free row; extra followers share row
    0.
- A slot target that is not on a walkable nav cell falls back to the nearest
  walkable cell inside a 4-cell (2 m) Chebyshev radius (`nearest_walkable_nav_point`),
  approximating `MovementPath::IsFree`/`NearestFree`.
- Follower start/stop hysteresis is target-distance based (0.55 m start / 0.25 m
  stop) rather than `ShouldMove`'s `PersonalSpace + slotLength + 2.0` formula,
  because the viewer has no PersonalSpace stat/AI command queue. Run/walk
  animation selection still uses follower-to-hero distance 4.5/3.3 m with
  hysteresis from phase 84.
- Actor-capsule avoidance is geometric, not a Jolt collider: follower and hero
  capsules are horizontal circles of radius 0.3 m with 0.05 m margin (0.65 m
  centre clearance). Heading probes and physical steps reject segments/points
  inside another capsule; stopped/blocked followers apply a separation move
  away from overlapping capsules. Hero/fellow positions are taken from the live
  area creature rows and `player_x/player_y`.
- The viewer exposes party/formation selection through `--party` active-party
  order and `--party-slot <tag>=<slot>`; active-companion control switching is
  not implemented.

## Reproducible checks

- Unit test: `./native/build/dao-party-formation-tests` (ctest
  `party-formation`) checks all 11 rows, lengths, yaw rotation, slot mapping,
  point/segment clearance and separation directions.
- Viewer runs (scratch saves under `native/build/scratch/`, gitignored) on
  `bhn100ar_castle_cousland` with `DAO_FOLLOWER_DEBUG=1`:
  - single follower at hero `(-59, 8)`: `formation slot=0 target=(-57.32,7.35)`,
    stops near `(-57.20,7.54)`;
  - three followers at hero `(-51.30, 10.0)`: slots 0/1/2 and stopped target
    matches (cook `(-53.03,9.06)`, dog `(-51.50,7.53)`) with companion pair
    distance 2.16 m and hero distances 1.97/2.48 m;
  - `--party` / `--party-slot` runs print the expected slot and shifted target.
