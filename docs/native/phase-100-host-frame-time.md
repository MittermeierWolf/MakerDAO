# Phase 100 — Host frame time with 40–60 animated actors

## Symptom

The port ran at ~45–50 fps at 1920x1080 while the RTX 4060 sat near 15% GPU
and the process used one full core (~10% of a 12-thread CPU): not a GPU or
fill-rate limit, a single-threaded host frame cost of ~18–20 ms that crossed a
vsync interval.

## Measured breakdown (Vulkan, 1280x720 offscreen, `DAO_FRAME_STATS=1`)

Added a temporary `DAO_DRAW_PROFILE=1` stage timer around the viewer's draw and
cut-simulation sections (kept as a diagnostic switch).

| Scene (view) | Section | Before | After |
|---|---|---:|---:|
| `den360ar_slaver_compound` line cut (41 actors, 9 cut) | `refresh_cut_bodies_final` | 6.07 ms | 1.05 ms |
| same | actor draw loop (lighting + record) | 1.68 ms | 0.50 ms |
| same | whole draw section | 10.0 ms | 2.6 ms |
| `den360ar` walking after Esc (41 actors) | `advance_animation` for all actors | ~6 ms (scaled from tavern) | 1.07 ms |
| `arl150ar_tavern` walking (16 actors) | `advance_animation` for all actors | 2.44 ms | 0.45 ms |
| same | `draw_hud_overlay` | 2.08 ms | 0.01–0.07 ms |
| same | whole draw section | 2.5–2.9 ms | 0.36–0.90 ms |
| `bhn100ar_castle_cousland` opening line cut (58 actors) | `refresh_cut_bodies_final` | >6 ms | ~0.9 ms |
| present, 1920x1080 | frame | ~18–20 ms (~45–50 fps) | 7.5–8.5 ms vsync-limited (~120–133 fps) |

The tavern walking frame went from ~5.5 ms of host work to ~1 ms; the
den walking frame runs ~2 ms of host work at 1080p present.

## Root causes and fixes

1. `dao::world::sample_poses` resolved channel→node names on every call: for
   every channel it lowercased the channel name (allocation) and then compared
   against `lower(node.name)` for every skeleton node (another allocation per
   pair), O(channels × nodes). With ~40–60 skinned NPCs per frame this alone
   was ~8 ms. `bind_channel_nodes()` now resolves the map once per
   (animation, skeleton) pair with allocation-free ASCII case-insensitive
   matching, `sample_poses_into()` writes into caller storage, and
   `ActorBody`/`PlayerBody` cache the map per clip (plus scratch pose/world
   buffers so nothing allocates per frame). Parity is bit-exact; pinned by
   `test_bound_sampling_matches_plain`.
2. `skin_matrices` rebuilt `node_world_poses(bind)` + `bone_world_poses` +
   `inverse_pose` for every bone on every call, i.e. per actor per frame.
   Inverse bind poses and the bone→node map are now a lazily cached
   `SkeletonBindCache` on the `Skeleton` (`source_node` + `inverse_bind`,
   validated by node/bone counts and skeleton digest); `skin_matrices_into`
   reuses caller storage. Pinned by `test_bind_cache_reused_across_poses`.
3. `ActorBody::apply_cut_layers` rebuilt a `map<string, size_t>` of all
   lowercased node names and looked channels up through lowercased strings on
   every call, and re-allocated three per-node vectors. It now uses the cached
   channel map and reused scratch vectors. Cut update also called
   `setup_cut_bodies_base` (placement, face pose, weapons, doors, link targets)
   twice per frame in `refresh_cut_bodies_final`; the second pass now only
   rebuilds the cut pose layers before re-applying the refreshed LookAt
   weights.
4. `apply_character_lighting` ran the room search and `CharacterLighting`
   fill once per draw item (sub-mesh) of every actor. `sample_character_lighting`
   resolves it once per actor and copies the result onto each item
   (`ActorBody::draw`, `PlayerBody::draw`).
5. `VulkanBackend::mesh_slot` destroyed and re-created both host-visible buffers
   for every dynamic overlay mesh every frame. Dynamic meshes (HUD, dialogue,
   subtitles) now rewrite the mapped buffers when capacity suffices (rounded to
   4 KiB); `draw_instanced` reuses a thread-local instance scratch vector.
   `draw_hud_overlay` fell from 2.08 ms to 0.01–0.07 ms per frame.

## Verification

- `ctest --test-dir native/build -j 8`: 50/50 passed (including
  `vulkan_render`, `animation`, `skinning`).
- `DAO_DRAW_PROFILE=1 DAO_FRAME_STATS=1` on the three views above, before and
  after; present runs measured on the Wayland desktop at 1920x1080.
- No change to the CPU rasteriser path; software/Vulkan parity gates
  (`vulkan_render`) still pass.
