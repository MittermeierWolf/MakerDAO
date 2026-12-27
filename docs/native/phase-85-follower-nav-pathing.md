# Phase 85 — Follower nav-grid pathing and collision steering

## What changed

- Followers no longer move straight-line to the hero. Each follower body owns a
  Jolt `CharacterVirtual` capsule in the player's physics world, and every
  moving frame it follows an A* route computed on the area's `.arl` navigation
  grid (`dao::world::find_path`) from the follower's cell to the hero's cell.
- Route planning runs when a follower starts moving, when the hero has moved
  more than 0.75 m from the planned goal, when waypoints are exhausted, or every
  0.35 s. Cells become world waypoints (`nav_grid.cell_center`) and the capsule
  steers to the current waypoint, advancing when within 0.30 m.
- Endpoint cells are snapped with `nearest_walkable_nav_point` (Chebyshev
  cell-radius search) so a follower slightly off the walk graph, or a hero
  standing on a non-walkable cell, still yields a route when one exists.
- Local collision steering uses three horizontal chest/waist/ankle-height
  raycasts against the area/placeable collision world
  (`follower_heading_clear`, heights 0.35/0.9/1.5 m, probe up to 2 m). If the
  direct waypoint heading is blocked, candidate headings fan out by
  ±0.35/0.7/1.05/1.4 rad; the capsule then advances along the first clear
  heading, with a small physical fan as a second fallback.
- No-progress guard: if net displacement stays below 0.08 m over 0.5 s, the
  follower snaps to the nearest walkable cell centre if it is more than 0.12 m
  away, clears the path and waits for a 0.7 s blocked cooldown before retrying.
  This prevents the old wall-contact oscillation (left/right ping-pong) and
  makes a follower wait naturally at a closed door until a route opens.
- The final step is capped to `distance - 2.0 m` via `move_dt`, so the capsule
  does not overshoot the follow gap when the hero is stopped.
- If no navigation grid exists (`den510c`), or no physics world is available,
  the old kinematic/nav-only straight-line fallback remains.

## Verified against the real install

- Area `bhn100ar_castle_cousland` (`packages/core/env/hrt201d.arl`, SHA-256
  `1050d61fb7cb1234be2044d20ecdeeaf85b135a8ffdfed8e56a7ddc88feee03e`);
  nav grid 299×276, 39,337 walkable cells.
- `--path -53.0216 11.1756 -59.0 8.0`: 13 cells, cost 14,484, digest
  `a1668a83673248dc`; capsule walk along that route travelled 7.39 m, refused 0.
- Runtime viewer run with the follower save:
  `--at -59.0 8.0 2.9 --interactive --walk --debug-noclip --frames 200 --tag
  bhn100cr_gilmore` produced `moving distance=7.01 clip=run`, path 14 cells,
  then `stopped distance=2.05 clip=idle` at `(-56.95, 8.10)`. That end point is
  off the straight start→hero line, confirming the companion followed the nav
  route around the obstacle instead of cutting through it.
- Dynamic follow check while the player walked: `--at -57.5 8.0 2.9` with
  simulated `w` held; follower moved and stopped at `distance=2.04 clip=idle`
  after the hero advanced.
- Closed-door test (hero teleported to `-65, 40` through a blocked wall/door):
  follower reaches the wall and logs `no progress ...; waiting` with
  `actual=0`, then retries after cooldown instead of oscillating forever.
- `cmake --build native/build -j 8`, ctest 48/48, pytest 506 passed / 17
  skipped, ruff clean.

## QA output

`DAO_FOLLOWER_DEBUG=1` now logs:
- `follower <tag> moving|stopped distance=... clip=...` on state changes;
- `follower <tag> trace pos=(...) distance=... path=N actual=0|1` every 60 frames;
- `follower <tag> blocked at (...) target=(...) next=i/N` when a waypoint is
  collision-blocked;
- `follower <tag> no progress at (...); waiting` on the progress guard.

## Limits

- Route finding is single-grid A* with no dynamic obstacle updates beyond local
  collision probes; doors open/close only affect the capsule, not the nav grid
  (the follower retries after cooldown and proceeds when the collider opens).
- Followers do not avoid each other's capsules or the hero capsule.
