# Phase 178 — Retail runtime shadow maps

Implemented the retail two-partition dynamic shadow-map system on the Vulkan
renderer, with the exact light-direction/selection rules, near/far slice
splits, shadow-map Gaussian coverage filter and `static1.psh` sampling math.
Reverse-engineering facts and DAODecomp addresses: see
`docs/reverse-engineering/phase-178-runtime-shadow-maps.md`.

## What changed

- **MMH mesh shadow flags** (`6176` cast runtime, `6177` cast baked, `6301`
  receive baked, `6304` receive runtime) are parsed by both the Python oracle
  (`ModelSubmesh`/`RenderSubmesh`, `src/dao_port/model.py`) and the C++ model
  reader (`native/src/world/model.cpp`), propagated into render submeshes and
  included in both model digests. `Accumulator::append` keeps the per-batch
  cast/receive bits and a `room_level` marker (room models + static
  placeables).
- **Room shadow records / ARL sunlight**: `RoomLayout` now parses fields
  `3054` `EnvRoomDynShadowDirection`, `3055` `EnvRoomDynShadowEnabled` and
  `3107` `DynamicShadowVectorGame` (C++ and Python, included in the
  `dao-rml-scan` / `compare_rml_scan.py` digest). `read_sky_settings` also
  reads `3122` `EnvAreaChunkIsChunk` (exterior `layoutType`), `3149`
  `EnvAreaSunlightColorChar` and `3148` `EnvAreaSunlightCanBeOccludedChar`.
- **Viewer lighting** (`native/src/viewer/lighting.cpp`):
  - exterior chunked areas get the ARL sunlight added to level and figure
    lighting (level `3152`, figures `3149`, direction `3150`);
  - interiors use the active room's shadow record (by collision room, fallback
    nearest `_lc` anchor), including the `w == 1` player-focus direction form;
  - the light direction gets the retail 0.6 rad angle clamp in area Z-up space
    and converts to render space `(x, y, z) -> (x, z, -y)`;
  - room shadow records and scene sun are reset on every area assembly.
- **Vulkan shadow passes** (`native/src/render/vulkan.cpp`,
  `native/shaders/dao_shadow.*`, `dao_shadow_blur.frag`):
  - two slices `[cameraNear, near_end]` and `[near_end, far_end]`, each
    orthographic light projection fitted to the slice's frustum corners in
    light space (with a 3x span depth extension toward the light for overhead
    occluders), like `ShadowMaps::SetUpLightCamera`;
  - two `R16G16_UNORM` targets per frame (`r` = linear light depth,
    `g` = coverage; cast pass clears `(1, 1)`, a caster fragment writes
    `(depth, 0)`) plus a shared `D32` depth attachment; casters reuse the main
    instance/palette arenas;
  - the retail `TwoPassBlurShadows` coverage filter: 7 taps at offsets
    `0, ±2, ±3, ±4 × (blurWidth / mapSize)` horizontally then vertically,
    coverage squared and normalized by `1/7`, depth copied from the center;
  - the shadow command buffer is recorded from the frame's collected caster
    list in `resolve()`, submitted before the main command and synchronized
    with a semaphore at `FRAGMENT_SHADER` and memory barriers;
  - main shader (`dao_simple.frag`): 5-tap near / 4-tap far PCF with the retail
    `g_vShadowData` UV offsets, near-end plane split with the last-25%
    far-slice blend, directional `N.L` floor, then shadow application to the
    static+sun accumulation and light-map RGB scaling `0.5 + 0.5 * shadow`
    (ambient and the dynamic slot stay unshadowed, matching `static1.psh`).
    A small constant depth bias (0.0008 normalized) removes self-shadowing of
    surfaces that both cast and receive.
- **Caster selection**: actors (`ActorBody` / baked actor batches), player
  body and weapons cast; interiors exclude static room/placeable/door geometry
  from casting (retail Umbra culls the room shell for the outside light
  camera), preventing the ceiling from shadowing the whole room;
  `DAO_SHADOW_STATIC_INTERIOR=1` re-enables static interior casters. Exterior
  areas keep static architecture casters so buildings/fences/props shadow the
  ground. `draw_item.cast_shadow` / `receive_shadow` carry the flags, and
  `ActorBody`/`PlayerBody` always fill `item.world` so casters can be
  transformed even without a character light set.

## Toggles / debug

- `DAO_SHADOW_DETAIL=0|1|2|3` — off / near 5 far 15 (512) / default near 7
  far 20 (512) / near 10 far 30 (1024).
- `DAO_NO_SHADOWS=1` — disable for an A/B frame.
- `DAO_SHADOW_DEBUG=1` — one-line shadow settings.
- `DAO_SHADOW_VIEW=1` — replace lit output with the computed shadow factor
  (1 lit, 0 shadowed).
- `DAO_SHADOW_STATIC_INTERIOR=1` — let static interior geometry cast.

Steady-state work: shadow maps are allocated once at their map size (only a
`DAO_SHADOW_DETAIL` map-size change recreates them); per frame the only work
is recording two caster passes from the pre-built draw list, two 512-target
blur passes per cascade, and copying the already-computed shadow matrices into
the per-draw uniform slot. No assets, pipelines or descriptors are rebuilt per
frame.

## Verification

- Data parity: `parity.py --only model --only rml_scan` →
  `model oracle=200 native=200 matched=200 mismatched=0`,
  `rml_scan oracle=9870 native=9870 matched=9870 mismatched=0`.
- `ctest --test-dir native/build`: 57/57 passed, including a new hermetic
  Vulkan test in `native/tests/vulkan_render_tests.cpp` that renders a ground
  plane with a downward sun and a caster quad: lit centre >100, shadowed
  centre darker by >30, and with shadows disabled the frame matches the
  unshadowed result within 3 levels.
- `.venv/bin/pytest -q`: 540 passed, 20 skipped.
- Exterior render (`arl100ar_redcliffe_village`, `--area ... --rooms --props
  --player player_placeholder_elf_m --distance 12`, Vulkan backend,
  `960x540`):
  - debug direction matches the ARL sun after the 0.6 rad clamp:
    `(-0.625, -0.723, 0.294)` (area source `(-0.714, -0.336, -0.615)`);
  - after the depth-bias fix, shadows-on vs shadows-off mean absolute
    difference 0.0102 normalized (mean 0.416 vs 0.426); the debug
    `DAO_SHADOW_VIEW=1` frame shows a clean white ground with dark character,
    fence-post and building shadow silhouettes and no acne or ripple;
  - the pre-bias frame had dense self-shadowing ripples over the ground
    (mean 0.352 vs 0.426), which the bias removed.
- Interior render (`bhn100ar_castle_cousland`, player at `(-34.2, -6.0)`,
  camera distance 6): room `hrt201d` supplies a straight-down shadow
  direction `(0, -1, 0)`; the shadow-factor debug frame is mostly white with
  small under-foot shadow fragments (a vertical light puts character shadows
  directly beneath their own silhouettes). Casters are the player body,
  placed actors and dynamic door leaves; the room shell/ceilings are not
  casters.

## Remaining gaps / approximations

- Software backend keeps the legacy unshadowed path (Vulkan-only feature, like
  the HDR post chain and MSAA); default legacy parity tests are unchanged.
- Retail's exact shadow-map depth/coverage packing (`shadowpixelshader.psh`)
  and the shadow material state's depth bias are not decoded; the port uses
  linear depth in R16G16 with a small constant bias.
- Interior static casters are excluded based on the retail Umbra culling
  behaviour (light camera outside the room shell), not on an explicit Umbra
  visibility solver; `DAO_SHADOW_STATIC_INTERIOR=1` can compare both.
- The port's four uniform lights are the room's static group and are shadowed
  as a group; the separate retail dynamic light slot (unshadowed in
  `static1.psh`) is still not modelled.
- Contact shadows / character feet AO and light-probe cubemap irradiance remain
  open items from `look-parity-gaps.md`.
