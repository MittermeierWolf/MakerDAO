# Temporal upscaling (DLSS / FSR / XeSS) readiness analysis

Scope: decide whether the current 3D renderer is ready for a temporal upscaler.
Evidence from `native/src/render/vulkan.cpp`, `native/include/dao/render/render.hpp`,
`native/src/viewer/camera_projection.cpp`, `native/shaders/dao_simple.vert`,
`docs/native/phase-107-hdr-post-chain-gamma-aa.md`,
`docs/native/phase-100-host-frame-time.md` and `docs/native/look-parity-gaps.md`.

## What the renderer has today (Vulkan path)

- HDR scene pass: `R16G16B16A16_SFLOAT` colour with optional MSAA 2x/4x/8x
  resolve (`create_hdr_scene_render_pass`, `vulkan.cpp:1191`), `D32_SFLOAT`
  depth whose `storeOp` is `DONT_CARE` (`vulkan.cpp:1228`).
- Post chain: half-res bloom mask + separable Gaussian, then
  `post_composite.frag` (exposure, gamma exponent, contrast, gains,
  saturation) into an LDR `R8G8B8A8_UNORM` image (`resolve()`,
  `vulkan.cpp:2618-2811`).
- Display-space overlay pass (HUD, dialogue, menus) is replayed **after** the
  composite (`vulkan.cpp:2787-2811`), so UI already stays at output resolution.
- Present: one command buffer per frame, `vkQueueSubmit` + `vkWaitForFences`
  with `UINT64_MAX` (`vulkan.cpp:2898-2906`), a `VK_FILTER_NEAREST` blit of the
  render-size colour image into the swapchain (`vulkan.cpp:2843-2851`,
  `VK_PRESENT_MODE_FIFO_KHR` at `vulkan.cpp:1755`).
- Settings: `RenderSettings {gamma, framebuffer_effects, antialiasing (MSAA),
  post_process}` (`render.hpp:63-72`); there is no render scale, no jitter, no
  temporal accumulation, no FXAA, no motion-vector output.
- Camera projection is fixed: 0.9 rad vertical FOV, `aspect =
  render_width/render_height` (`camera_projection.cpp:125-129`); no sub-pixel
  offset.
- Vertex shader computes only the current `push.transform * model * skinned
  position` (`dao_simple.vert`); no previous-frame transform or palette.
- Internal size == output size: `render_width = width * supersample`
  (`dao-area-view.cpp:713`); `supersample` only scales up (SSAA for stills),
  and `Backend::begin_frame(w,h)` conflates scene and output extent.

## Performance situation

- 1920x1080 Vulkan present: ~7.5-8.5 ms/frame, vsync-limited at ~120-133 fps
  (`phase-100`), with GPU `submit+wait` ~0.87 ms after geometry moved to
  device-local memory. Host work ~1-2 ms.
- The frame is therefore not GPU fill-rate bound at 1080p; cutting scene
  resolution via an upscaler would save a fraction of <1 ms and be invisible.
  Upscaling only pays off at 4K (not measured here; roughly 4x fill) or once
  expensive default effects (shadow maps, light probes, SSAA) exist - none of
  those are implemented yet.

## Inputs an upscaler needs vs what exists

| Required input | Status |
|---|---|
| HDR linear colour | present (`scene_resolve_`, RGBA16F) |
| Depth | attachment exists, but MSAA and `DONT_CARE` store; must be stored / resolved / linearised |
| Per-pixel motion vectors | absent; needs current and previous view-projection, per-draw previous model matrix and previous skinning palette |
| Projection jitter (Halton) | absent |
| Previous-frame history target | absent (single-frame-in-flight makes it easy) |
| Exposure value | present as fixed scalar (`display_params_[0] = 0.95`), usable as manual exposure mode |
| Internal vs output resolution split | absent (backend has one size; camera aspect and picking use render size) |
| Reactive masks for additive cards | absent; fire/particle cards are additive and have no geometric velocity, so they are the main ghosting risk |
| MSAA compatibility | DLSS and FSR 2/3 expect 1 spp input; an upscaler mode must disable MSAA (or pre-resolve) |

## Vendor/runtime constraints

- DLSS: proprietary NVIDIA NGX SDK, RTX-only, signed vendor libraries;
  must be optional (`dlopen`/runtime probe), cannot become a hard build or CI
  dependency. CI runners have no GPU and tests skip cleanly without a device.
- FSR 2/3: MIT-licensed, cross-vendor, Vulkan reference available - the natural
  first integration.
- XeSS: Intel SDK, cross-vendor via DP4a; same input contract as FSR/DLSS.
- FSR 1 / spatial EASU+RCAS needs no history, but output is softer/shimmering
  and conflicts with the default look-parity requirement; opt-in at most.
- Frame generation (DLSS FG / FSR FG) does not fit the current single-buffer
  serialized present and CPU simulation tick without a larger scheduling change.

## Verdict

Not yet time to ship an upscaler.

1. No GPU pressure to solve at the resolutions currently played (vsync-bound,
   ~0.9 ms GPU work at 1080p).
2. Default look still has open 1:1 gaps: baked shadow partitions / contact
   shadows, light-probe cubemaps, cutscene `da_dof`/`da_bloom`, FXAA
   (`look-parity-gaps.md` items 3/4). AGENTS.md requires default output to match
   the original; temporal upscaling must stay an opt-in enhancement.
3. The real missing piece is temporal infrastructure, not an SDK: motion
   vectors, projection jitter, stored depth, history + camera-cut invalidation,
   previous per-object transforms/palettes, and an internal/output resolution
   split in the backend interface.

## Recommended sequence when the time comes

1. Split internal scene size from output size (`RenderSettings` render scale;
   keep overlays and picking in output pixels), store/resolve single-sample
   depth, add Halton jitter to the scene projection only, add a velocity pass
   using previous view-projection/model/palette, add HDR history ping-pong and
   reset on camera cuts. Gate: upscaler/jitter off stays byte-identical to
   today's software/Vulkan parity output.
2. Validate the temporal path with a vendor-neutral TAA first (motion-vector
   debug view, skinned-actor ghosting, additive-card conservation, cut-camera
   disocclusion).
3. Add FSR 2/3 as the first upscaler behind a Video option default off, then
   DLSS (optional runtime) / XeSS if desired; record the enhancement and its
   default-off toggle in `docs/native/rendering.md` per AGENTS.md.

Re-open this decision when default shadow/probe work raises per-frame GPU cost
into the budget at the target resolution/refresh, or when 4K output at
1080p-class cost is a goal. Until then, look-parity gaps and gameplay (see
`PROJECT_STATE.md` Next Move) come first.
