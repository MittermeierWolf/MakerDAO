# Phase 88 — Follower formation slots and actor-capsule avoidance

## What changed

- Added a pure world helper module (`native/include/dao/world/party_formation.hpp`,
  `native/src/world/party_formation.cpp`) with the engine's 11-row walk formation
  table, yaw rotation, `GetFollowerSlot` mapping, capsule-clearance checks and
  repulsion direction calculation. A `party-formation` native test covers the
  table, rotation, slot mapping, path/point clearance and separation cases.
- Followers now target a DAO walk-formation slot instead of a fixed 2 m gap
  behind the hero:
  - slot rows 0..10 come from `PartyFollow::s_walkFormation` (x lateral, y
    forward; negative y is behind the leader);
  - the row offset is rotated by `player_yaw` and placed at the leader's
    `(player_x, player_y)`; if that point is not on a walkable nav cell the
    nearest walkable cell inside 4 cells (2 m) is used;
  - movement starts when the follower is more than 0.55 m from its slot target
    and stops once within 0.25 m (previous 2.35/2.10 m hero-distance hysteresis
    is replaced); the final step is capped at 0.10 m from the target;
  - A* routing, replanning and the debug trace now use the slot target as the
    goal, with a direct final approach allowed within 0.75 m after waypoints
    are exhausted.
- Slot assignment is stable per follower body:
  - `--party-slot <tag>=<slot>` (0..10) pins a follower explicitly; the option
    is parsed and validated in `options.cpp`, exposed through
    `InteractiveContext` and documented in `options.hpp`;
  - with `--party`, companions follow active-party order (`slot = index - 1`),
    matching `CCParty::GetFollowerSlot`;
  - otherwise the sorted `PlotState.followers` rank is used and occupied rows
    are skipped; more than 11 followers share row 0 and rely on avoidance.
- Follower steering now treats the hero and all other active followers as
  horizontal capsules (radius 0.3 m, margin 0.05 m, total clearance 0.65 m):
  - heading probe candidates and physical `try_step` checks reject segments or
    endpoints inside another capsule; the existing probe fan steers around
    actors as well as static collision;
  - when a follower is stopped or blocked and overlaps an actor capsule, a
    gentle separation move (`max(0.25, 0.4 * walk_speed)` m/s) pushes it away;
  - no-progress nav-cell snapping skips cell centres inside actor capsules.
- `DAO_FOLLOWER_DEBUG=1` now prints `follower <tag> formation slot=N` and the
  trace line appends `slot=N target=(x,y)`; existing trace prefixes remain.

## Verification

- Build: `cmake --build native/build -j 8` clean.
- Native tests: `ctest --test-dir native/build --output-on-failure` 49/49
  (new `party-formation` test plus existing suites).
- Python: `.venv/bin/pytest -q` 510 passed, 17 skipped (~6.1 s).
- `ruff check .` and `git diff --check` clean. New/touched world module,
  options and test files formatted with clang-format; the interactive-loop
  template was edited by hand (not mass-reformatted).
- Viewer checks on `bhn100ar_castle_cousland` (`native/build/scratch/` saves
  are gitignored):
  - single follower (`follower_save.das`, hero at `-59, 8` with saved
    orientation): `formation slot=0`, slot target `(-57.32, 7.35)`, follower
    moved from `(-52.79, 10.66)` to `(-57.20, 7.54)` and stopped 1.86 m from
    the hero;
  - three followers (`formation3_save.das`, hero at `-51.30, 10.0`, saved
    orientation identity): slots `0` cook, `1` Gilmore, `2` dog; cook stopped
    at `(-53.03, 9.06)` against target `(-52.80, 9.00)`, dog stopped at
    `(-51.50, 7.53)` against target `(-51.30, 7.50)`, hero distances 1.97 /
    2.48 m and companion separation 2.16 m;
  - `--party player_placeholder_human_m,bhn100cr_gilmore,bhn100cr_cook`
    changed the slots to Gilmore `0`, cook `1`, dog fallback `2`;
  - `--party-slot bhn100cr_gilmore=5` produced `formation slot=5` and target
    `(-47.94, 8.69)`;
  - a crossing setup (`crossing_save.das`, follower placed on the opposite side
    of the hero from slot 0) routed the follower around the hero capsule and
    stopped at `(-57.63, 8.82)` (1.59 m from the hero) instead of passing
    through the hero point;
  - invalid `--party-slot ...=11` reports the 0..10 error before loading.

## Limits

- `formationSide` remains at its default `1`; `FlipFormationSide` swapping of
  slots 0/1 and pairs is not modelled. Only the walk table is used; the
  arrival and tight formation tables are not selected by the viewer yet.
- Follower capsules are steered/separated geometrically; they are not Jolt
  colliders against the hero or each other. The hero capsule is not blocked by
  companions (companions yield via separation), and other NPCs are not actor
  obstacles yet.
- The formation target fallback snaps to the nearest walkable nav cell instead
  of the decomp's direction-aware `NearestFree` search; tight rooms can move a
  follower to a different nearby cell or leave it blocked when a waypoint hugs
  static collision (pre-existing pathing limitation).
- Active-companion selection/switching (portraits or number-key control swaps)
  is not implemented; `--party` order and `--party-slot` expose party/formation
  selection for the viewer.
