# Phase 119 — Line-of-sight gating for perception and melee

> Superseded by phase 120: the strict single-ray LOS gates described below
> were reverted because they left larder rats standing still. The appearance
> height field remains in `ActorBody` for future work.

## What changed

- `ActorBody` now stores the appearance model height (`apr_base` male/female
  height fields), and the viewer has a shared `line_of_sight_clear(from, to)`
  helper that casts a 3D ray through the Jolt physics world (walls, rooms and
  placeables) with a 0.25 m target tolerance. Eye/target points use
  `clamp(height * 0.75, 0.25, 1.5)` above the object's feet; the controlled
  character uses `player_z + 0.9`.
- Line-of-sight now gates:
  - hostile aggro acquisition: a hostile within the 22 m perception radius no
    longer starts chasing through a wall; once aggroed it keeps chasing under
    the existing 22 m leash;
  - hostile melee attacks: a hostile at melee reach cannot hit the controlled
    character through a wall;
  - the party combat-ready stance: a hostile behind a wall within 16 m no
    longer draws the party's weapons;
  - the controlled attacker's melee swing (no hits through walls);
  - follower auto-attack target selection (no follower swings through walls).
- Appearance heights are initialized in `actor_binding.cpp` from the parsed
  appearance row (`height_male` falling back to `height_female`, default 1.8).

## Verification

- Existing hero-vs-rat open-hall saves still produce the full sequence:
  stance=1, attack clips with `impact=0.93` / `impact=0.40`, the rat's hit at
  impact, the player's kill at impact, death clip and `EVENT_TYPE_DEATH`
  scripts, then stance=0.
- Wall occlusion probe: `Slot_2` copy with the hero at `(-63.49, 38.9)` and
  active rat 07 at `(-63.53, 40.49)` (1.6 m apart across the kitchen wall),
  `--interactive --walk --no-hud --frames 25`, `DAO_COMBAT_DEBUG=1`:
  no `aggros`, no party stance, no melee hit through the wall (previously the
  rat would aggro/attack by distance alone).
- `cmake --build native/build` clean; ctest 51/51; pytest 515 passed,
  18 skipped.

## Still open

- Perception is still geometric range + physics raycast only: no room/portal
  visibility graph, stealth/perception checks, or hearing.
- Hostiles that have already aggroed keep chasing when line of sight is lost;
  last-known-position pathing and losing aggro when the target escapes remain
  open.
- The player's auto-approach still walks directly toward an ordered target
  rather than nav-pathing around walls; per-hostile collision capsules remain
  open.
