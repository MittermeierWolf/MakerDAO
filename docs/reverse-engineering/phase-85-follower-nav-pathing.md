# Reverse engineering — phase 85 follower nav pathing

## Facts observed

- `bhn100ar_castle_cousland` navigation export lives in
  `packages/core/env/hrt201d.arl` (SHA-256
  `1050d61fb7cb1234be2044d20ecdeeaf85b135a8ffdfed8e56a7ddc88feee03e`);
  `dao-nav-dump` / area viewer report a 299×276 grid with 39,337 walkable cells.
- Nav route query from Ser Gilmore's placement to `(-59, 8)`:
  `path cells 13 cost 14484 digest a1668a83673248dc`; the Jolt capsule walks
  the route 7.39 m with 0 refusals (`--path`).
- The grid is the walkability graph; the Jolt collision world is the concrete
  shape source. Where they disagree (for example a closed door or a prop edge
  crossing a nav cell), the capsule stops at the collision and the follower
  must wait/retry rather than push through.
- Starting exactly on a cell edge can put the capsule next to a collider while
  both start/goal cells are walkable; snapping the A* endpoint to the nearest
  walkable cell centre plus raycast heading probes resolves the common corner
  case.

## Implementation decisions

- Followers use the same `CharacterVirtual` capsule description as the player
  (`walk_character_desc`, 0.3 m radius, 1.8 m height), created lazily in the
  already-built area physics world.
- A* stays purely nav-grid based; collision handling is local steering
  (raycast probes + capsule sweep), not a second cost field or modified graph.
- Progress is measured over a 0.5 s window with a 0.08 m threshold to detect
  capsule ping-pong against flat walls; failure enters a 0.7 s retry cooldown.
