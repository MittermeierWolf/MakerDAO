# Phase 121 — Creature hover/click precision, active filtering and visibility

## Problems fixed

- Hover/click target boxes for every creature used a fixed human-sized AABB
  (`0.45 m` half-width, `1.85 m` tall) even for small creatures like rats, and
  did not skip inactive or dead creatures. With several rats stacked in the
  kitchen storage the pick area was large and could select the wrong rat (or
  a hidden/dead one), making hostile glow/name feedback disagree with the rat
  actually attacking.
- Dead or inactive rats could still pick under the mouse and show a floating
  nameplate.
- Creatures placed with `Active=0` in the ARE/save (the larder rats before
  their scripted fight starts) were bound with `actor_active` defaulting to
  true, so their bodies were visible before activation.

## Changes

- `ActorBody::height` (parsed from `apr_base` male/female height, already
  stored) is now used together with the body's actual local mesh AABB
  (`geometry.actor_bounds.back()` transformed by the body's world matrix) to
  produce an area-space (Z-up) picking AABB; the hover ray is already in area
  space. Fallback for unbound creatures uses the appearance height instead of
  a fixed 1.85 m box.
- Hover picking now skips:
  - creatures with `active == false` or `health <= 0`;
  - bodies that are `dead`, `!actor_active` or hidden cut actors;
  - creatures farther than 20 m from the player;
  - candidates occluded by static collision before the hit distance (raycast
    against the Jolt area world).
- The floating nameplate anchor and projection use the actual AABB top/center
  for the hovered creature, so rat names sit at rat height instead of 1.85 m
  above the floor.
- `actor_binding.cpp` initializes `live_body->actor_active` from
  `AreaObject::active` (`value_or(true)`) for non-cut actors, so hidden ARE
  creatures stay invisible until a script `SetObjectActive` request activates
  them. Cut actors remain visible regardless.
- `DAO_HOVER_DEBUG=1` now logs frame number, mouse pixel and hovered tag for
  reproducible picks.

## Verification

- `DAO_MOUSE` hover probes on `kitchen_mid.das` (rats active, 640x360):
  - `235,225` -> `bhn100cr_rat_giant_13` (center of rat 13 bounds);
  - `200,225` -> `(none)` (previously inside the old oversized box);
  - `235,195` -> `bhn100cr_rat_giant_05` (rat 05 is above 13 on screen).
- Hidden vs active render check with player at `(-63.5, 42.5, 3.02)`:
  `rats_hidden.das` (all rats `Active=0`) renders no rats;
  `kitchen_mid.das` (`Active=1`) renders the rat cluster.
- Open-hall combat chain still passes: `attack order ... distance=1.60`,
  `party stance=1`, `mh_c.sw_atk_v4.ani impact=0.93`,
  `c_rat.attk_v1.ani impact=0.40`, rat hit 99/100, rat killed at 0.93 s,
  death clip, `party stance=0`.
- cmake build clean; ctest 51/51; pytest 515 passed, 18 skipped.

## Still open

- Pick boxes are per-model AABBs, not per-triangle silhouette tests, so
  empty space inside a rat's bounding box (e.g. beside a long tail) is still
  clickable.
- Script `SetObjectActive` visibility needs the real larder-fight flow
  rechecked once the activation trigger is reworked; active/inactive state
  behavior itself is covered by the hidden/active save render check.
