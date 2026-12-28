# Phase 107 — HDR post chain, Video Gamma, bloom and MSAA

## Symptom

Phase 101 ended the world-lit shader with an inline stopgap grade
(`pow(shaded, 1/1.35)`, `*= vec3(0.95, 1.0, 1.12)`, contrast 1.06). Colours
rendered to a single LDR RGBA8 attachment with 1x sampling, there was no bloom
pass, and the Video options **Gamma**, **Anti-aliasing** and **Framebuffer
effects** were stored by the Options menu but never reached the renderer.
Measured against the retail still (see `look-parity-gaps.md`): shadows lifted
(p5 19-30 vs 6), highlights capped (p99 173-183 vs 208), luma std-dev 29.5 vs
43.5 and R:G 1.07 vs 1.31.

## What changed

- **`RenderSettings` in `dao/render/render.hpp`** (`gamma`, `framebuffer_effects`,
  `antialiasing`, `post_process`) with `Backend::set_render_settings`. The
  default keeps `post_process=false` so the legacy parity tests stay byte-exact;
  `dao-area-view` enables it and loads Gamma / Framebuffer effects / AA from
  `Settings/DragonAge.ini`, re-applying them from the Options OK callback.
  Env switches for bisecting: `DAO_POST=0|1`, `DAO_BLOOM=0|1`, `DAO_AA=0..3`,
  `DAO_GAMMA`, `DAO_POST_{EXPOSURE,EXP,SLOPE,PIVOT,GAINR,GAING,GAINB,SAT,
  THRESH,BLOOM,BLOOMSLOPE,BLURWIDTH}`, `DAO_POST_COPY_ONLY`, `DAO_POST_DEBUG`,
  `DAO_FIRE_SCALE`.
- **Vulkan HDR path** (`vulkan.cpp`): the scene renders to an
  `R16G16B16A16_SFLOAT` attachment (MSAA 2x/4x/8x with an automatic resolve to
  a single-sample sampled image), then:
  1. `post_mask.frag` — 2x downsample of the resolved scene through the
     `illuminationmask.psh` luminance weights `(0.2125, 0.7154, 0.0721)` and a
     brightness/contrast bloom mask.
  2. `post_blur.frag` — separable 5-tap Gaussian H and V at half resolution
     (blur width 2, `da_bloom.ffx` `GaussianBlur`).
  3. `post_composite.frag` — scene × exposure + bloom × GlowIntensity, then the
     display transform: exponent (Video Gamma), contrast curve, warm channel
     balance, saturation.
  4. Overlay pass — screen-space alpha overlays (HUD/dialogue/menu quads) are
     deferred out of the scene pass and replayed after the composite so they
     stay display-space (own `overlay_render_pass_` pipelines with the existing
     `dao_simple` shaders).
  The legacy `post_process=false` path keeps the original LDR render pass and
  inline grade. The world-lit fragment shader skips its inline grade when
  `lighting_flags.w > 0.5` (post active) and unlit/legacy draws (fire cards,
  flat props) are encoded with the exact inverse of the composite curve so the
  composite reproduces their authored colour and still feeds the bloom mask.
  The composite runs in the existing LDR target (offscreen readback and
  swapchain presentation unchanged).
- **New shaders**: `post.vert`, `post_mask.frag`, `post_blur.frag`,
  `post_composite.frag`; `embed_spirv.py` and CMake now compile/embed six
  SPIR-V streams.
- **MSAA** (`VideoOptions.AntialiasIndex`: 0 off, 1=2x, 2=4x, 3=8x): supported
  counts are intersected with `framebufferColorSampleCounts &
  framebufferDepthSampleCounts`; a change recreates the HDR render pass,
  pipelines and targets on the next `begin_frame`.
- **Bloom defaults**: calibrated `bloom_strength=0.06`,
  `bloom_threshold=0.70` (the extracted `da_bloom.ffx` GlowIntensity is 0.25,
  but its mask is built from the engine's LDR back buffer while this chain
  feeds linear-lit values; tuning against the retail still needed the lower
  strength to stop the hearth clipping to white). Point additive fire cards are
  scaled 0.5 → 0.35 (`DAO_FIRE_SCALE`) for the same reason. Additive card
  blending later matched `vfx0_addv.psh` (`SRC_ALPHA/ONE`, alpha clamped to
  max(rgb)); see `docs/native/phase-108-additive-card-blending.md`.
- **Calibrated display defaults** (neutral gamma 0.5): exposure 0.95, exponent
  0.82, contrast slope 1.30 pivot 0.24, gains R 1.08 / G 1.0 / B 1.0,
  saturation 1.0. Gamma slider maps exponent as `base * (0.8 + 0.4*(1-g))`,
  so 0.5 is neutral and the ends are a gentle brightness trim.
- **Tests**: `vulkan_render` now covers the HDR post path end to end (uniform
  world-lit draw lands at the predicted curve output 139/98/65, a deferred
  alpha overlay stays display-space 220/40/40, toggling 4x MSAA mid-run leaves
  the surface colour identical within 2, and bloom-on produces no black/NaN).

## Verified

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`:
  51/51 passed; `.venv/bin/pytest -q`: 513 passed, 17 skipped.
- Still `bhn100ar_castle_cousland` (`--rooms --props --player
  player_placeholder_human_m --at -37.2 -5.7 1.2 --distance 3.2 --yaw -1.5708
  --pitch 0.15 --width 1280 --height 720 --no-hud`, neutral gamma, 4x MSAA):
  bloom off / copy-only MSAA 0/2/4/8x mean diff ≤ 0.94 (edges only).
  With the calibrated chain: RGB 69.8 / 56.2 / 39.8, luma 58.4, std 35.1,
  p5/p50/p95/p99 = 7 / 55 / 115 / 198, R:G 1.24 vs baseline 68.0 / 63.7 / 51.9,
  luma 63.6, std 29.5, p5/p99 19/173, R:G 1.07. Retail still for orientation:
  69.3 / 52.9 / 48.3, luma 57.3, std 43.5, p5/p99 6/208, R:G 1.31. (The test
  camera frames more fire/rug than the retail shot, so B:G is lower than the
  retail frame; forcing the retail B:G (gains B≈1.28) turned stone magenta and
  was rejected — see the measured dead end in `look-parity-gaps.md`.)
- Debug HUD still renders after the composite (white/gold text in the top-left
  crop) and the interactive dummy-SDL walk smoke (`--interactive --walk
  --frames 3`, 320x180, Vulkan offscreen) exits 0 with the post chain active.

## Known limits / next steps

- Remaining look-parity gaps are tracked in `docs/native/look-parity-gaps.md`:
  shadow partitions / contact shadows (item 3), light-probe cubemaps and
  character light-set selection (item 4), in-area HUD/minimap GFX (item 6).
- The HDR post chain is Vulkan-only; the software backend keeps the legacy
  inline grade (still the deterministic reference for attributes/fog).
- Bloom mask/gaussian are an independent implementation of the shipped
  `da_bloom.ffx` pass; the exact `illuminationmask.psh` clamp chain was not
  reproduced bit-for-bit (threshold/strength calibrated by measurement).
- Fire core still clips slightly more than the retail still (p99 198 vs 208 was
  matched in midtones, but the hearth centre is whiter); revisit with the
  shadow/probe work or the exact bloom mask.
