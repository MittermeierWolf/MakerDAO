# Phase 120 — Fix larder rat standstill regression (revert LOS gating)

## Problem

Menu testing after phase 119 reported that the larder rats stayed still in
their places instead of aggroing and moving. The phase 119 physics-ray
line-of-sight gates blocked aggro on any collider between the rat eye ray and
the player eye ray (props, shelves, walls/doors): in the kitchen storage
positions the rats never acquired aggro and the party never entered stance.

Reproduction before the fix (all rats active):
- player at `(-63.5, 38.8, 3.02)` or `(-63.5, 37.5, 3.02)`: no `aggros` lines,
  rats stayed at their spawn positions, `party stance=0`;
- player at `(-63.5, 42.5, 3.02)` inside the storage: rats aggroed only when
  the single eye ray was clear, so some rats still stood still.

## Fix

- Reverted every phase 119 line-of-sight gate in combat: aggro acquisition
  (hostile chase), party combat-ready stance, hostile melee attack,
  controlled melee swing and follower auto-attack target selection are back
  to the phase 114/115 distance-based behavior.
- Removed the `line_of_sight_clear` / `actor_eye_position` helpers. The
  `ActorBody::height` field parsed from `apr_base` is kept for future posture
  / line-of-sight work but is not used by combat AI.
- This restores the pre-phase-119 behavior that menu testing expected:
  active larder rats within 22 m aggro by distance and nav-path toward the
  controlled character.

## Verification

- `Slot_2` copy with all rats active, `--interactive --walk --no-hud` with
  `DAO_COMBAT_DEBUG=1`:
  - player at `(-63.5, 38.8, 3.02)` (previous standstill case): all nearby
    rats now log `aggros` and move, e.g. rat 01 goes
    `pos=(-75.61, 41.97) dist=12.52 path=0` → `pos=(-72.35, 41.10) dist=9.14
    path=22` → `pos=(-69.13, 40.32) dist=5.83 path=22` over 60 frames;
  - player at `(-63.5, 42.5, 3.02)`: rats chase and land their 0.40 s impact
    hits (health 99/100, 98/100, ...), party stance=1;
  - open-hall hero-vs-rat attack test still runs the phase 118 impact timing
    and death chain.
- `cmake --build native/build` clean; ctest 51/51; pytest 515 passed,
  18 skipped.

## Still open

- Line-of-sight/room/stealth perception is back open; a future implementation
  must tolerate props/furniture (multi-ray or nav/room based) so rats do not
  freeze behind tables, and should distinguish closed doors/walls from small
  placeables.
