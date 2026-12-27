# Phase 93 — Former hero follows through doors on the companion path

## Bug

When a companion was selected (`F1..F4` / `--controlled`), the former hero's
follow motion used a straight-line step checked only against nav-grid
walkability. At the kitchen door (`bhn100ip_dr_sm_wd_pt` at `(-58.50, 25.19)`)
the straight line crossed a wall/door-frame cell or wedged on the doorway
corner, so the hero stopped at the door even after it was opened; controlling
the hero instead let followers path through the same doorway.

## Fix

- The former hero now has a real Jolt `Character` capsule in the same physics
  world as followers and follows the controlled member with the same
  `find_path` nav-grid route, waypoint advancement, repath timer, direct
  final-approach rule, and wall/corner fan steering as the follower loop.
- When blocked against the doorway corner, the capsule fans out at
  `±0.55/±1.05/±1.45` radians; after 0.35 s without progress it snaps to the
  nearest walkable nav cell and replans.
- Releasing the hero when switching back removes the extra capsule and
  relocates the walking capsule to the hero's current position; `DAO_FOLLOWER_DEBUG`
  now traces `follower hero ...` positions/paths.

## Verification

- Headless kitchen test with the door closed: hero stops at the closed door as
  expected (collision).
- Headless kitchen test with the door opened by `E` at the door, then switching
  to Gilmore: hero moved from `(-59.50, 25.80)` to the formation slot near
  Gilmore outside (`(-53.85, 12.05)`), crossing the doorway.
- Reverse test entering the kitchen: hero at `(-57.50, 23.50)` outside, door
  opened, switching to the cook inside moved the hero to `(-63.42, 35.11)` at
  the cook's formation slot.
- Build clean; `ctest --test-dir native/build --output-on-failure`: 50/50;
  Python suite/ruff unchanged.

## Limits

- The hero capsule does not yet include actor-capsule avoidance against the
  other followers (it uses static collision + nav path + fan steering); the
  closed/open door state still follows the viewer's existing explicit door
  interaction, not an auto-open rule.
