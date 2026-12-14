# Phase 31 — Rendering architecture (modern hardware)

## Current state (honest)

- The runtime is headless C++20; drawing exists **only** as a validation tool
  (`native/tools/dao-view.cpp`), with a software rasterizer
  (CPU z-buffer, simple culling).
- There is no render layer in the runtime, nor a GPU backend. SDL is used only for
  window/input in interactive mode.
- Consequence: today nothing uses the GPU, draw threads, instancing, or streaming.
  That is acceptable for deterministic validation, **not** for the game.

## Principle

The software rasterizer stays as a **deterministic reference** (golden
images, GPU-free image tests). The execution path is a Vulkan backend.
Nothing in the format read should dictate the drawing: geometry, skinning, materials, and
culling are data; the backend decides how to submit them.

## Layer to create: `dao::render`

```
NativeFrame            // swapchain/frame context, fences, image index
RenderDevice           // backend (vulkan | software)
PipelineKey            // material + vertex layout + blend/depth state
MeshHandle             // resident vertex/index buffers (decoded mmh/msh)
SkinningBuffer         // per-instance palette (bone matrices) per frame
DrawList               // ready items: mesh, material, matrix, palette
RenderTarget           // offscreen RGBA16F/8 or swapchain
```

Rules:
- `DrawList` is built by the scene (area/cutscene) without knowing the graphics API.
- `SkinningBuffer` uploads per-instance palettes; skinning happens on the GPU
  (compute or vertex shader), never on the CPU per frame.
- `MeshHandle` is immutable and shared: a mesh is uploaded once per area.
- `PipelineKey` groups by material/state; the backend sorts and instances.

## Modern outline

- **Frames in flight**: 2–3 frames in parallel, `vkWaitForFences` instead of
  `vkDeviceWaitIdle` (today the viewer serializes everything).
- **Instancing**: one `vkCmdDrawIndexed` per (mesh, material) with
  `instanceCount` = number of actors; the cutscene with 7 actors should not generate
  7 binds.
- **GPU skinning**: palette in a storage buffer; 4 weights/vertex already come from the `.msh`.
- **Culling**: frustum per submesh (AABB from the `.mmh`), not per actor.
- **LOD**: ~~`_ll`/`_lowlod`~~ — corrected in phase 28: there are no
  `X`/`X_ll` pairs, so those names are not LOD levels. LOD switching needs
  another source (probably area/streaming data), not yet found.
- **Asynchrony**: load/parse `.mmh`/`.msh`/`.dds`/`.mao` in a thread pool
  and upload buffers with staging; no decoding in the frame.
- **Per-area streaming**: `RoomLayout`/`AreaLayout` already give the room graph;
  load per visible room, release when idle.
- **Textures**: transcode DDS → native BCn (BC1/BC3 is already the
  GPU format); no CPU decode to RGBA in production.
- **Target format**: HDR (RGBA16F) + tonemap; the original is LDR, but the
  modern pipeline should not be locked to it.

## Implementation order

1. `dao::render` with an interface + **software** backend (done): `render.hpp` +
   `SoftwareBackend` with z-buffer, perspective-correct interpolation, per-vertex
   light, UV `ML` repeat, and a determinism test. `dao-view` **already draws
   through this backend** (offscreen and window) and the standalone rasterizer was
   removed; parity measured against the old rasterizer: mean difference of
   0.01 and 0.00 per channel on `plc_dwarfcrown` and on the assembled Leliana body.
2. **Vulkan** backend (done, headless offscreen): instance/device,
   render pass with RGBA8 color + depth32, pipeline with push constants
   (transform/color/flags 96 B) and UBO (normals), textures via staging →
   `SHADER_READ_ONLY_OPTIMAL`, readback through a host-visible buffer. Viewport with
   negative height to match the software backend's orientation.
   Depth encoded as `z/w = 1 - near/w`: without that, clip z
   stayed constant and the depth test discarded almost every
   fragment ("unrendered" pieces). Parity: synthetic scene **0**;
   assembled Leliana body **0.065/255** mean, with identical coverage
   (67,240 vs 67,237 pixels).
   `dao-view --backend vulkan` uses the new path. Meshes stay resident by
   `MeshData*` and normals use a dynamic UBO with one slot per draw; the scene is
   converted once (`PreparedScene`) instead of per frame.
   GPU skinning delivered in both backends: `Vertex` gained 4 indices +
   4 weights, software does the blend on the CPU (mirror) and Vulkan receives the palette
   through a dynamic storage buffer (`set=2`); `flags.z` enables the path. Parity
   software×Vulkan in a 1-bone case: **0** difference.
   `dao-view --gpu-skin` uses the real palette (`skin_matrices`) with the blend
   indices mapped through the per-submesh palette: the animated rooster comes out **identical** to
   the CPU deformation path (0 pixels of difference, mean 0.000) and, on
   Vulkan, 0 pixels missing / 1 extra and mean 0.077. Two details that were
   mandatory: the blend does **not** renormalize (the reference `deform` accumulates
   the weights) and the camera must frame the AABB of the deformed pose, not the bind.
   Cost on this small model (806 vertices): CPU 1.44 ms/frame versus 4.9 ms
   on Vulkan — the offscreen readback dominates; the advantage shows up with many
   actors and large meshes.
   Measured cost (640×800, 2 draws, 7,322 triangles): recording **0.42 ms**,
   `begin_frame` ~1 ms, and **10.6 ms** of `resolve` — dominated by the 2 MB
   readback + fence of the offscreen mode, which the on-screen path does not pay. The
   software backend takes 6.8 ms for the whole frame; that is, GPU drawing is already
   ~16× cheaper than the rasterizer, and the visible cost is the capture.
3. **Instancing** (done): `Backend::draw_instanced` receives `Instance`
   (model matrix + its own palette) and Vulkan does **one** `vkCmdDrawIndexed`
   with `instanceCount`; transform and palette base go as per-instance
   attributes and each instance indexes its range in the bone storage buffer.
   Instanced software×Vulkan parity: **0** difference (2 instances with
   distinct palettes, 12,288 pixels covered). 64 animated roosters: 4.6 ms/frame
   (dominated by the readback).
   **Group framing**: the camera now considers the row of
   instances (`distance >= focal * (spread + model) * 1.6 / width`) — with 64
   roosters, **64 drawn and 0 culled**.
   **Culling** in the draw list: AABB per submesh (bind space) tested against the
   clip volume, and the same test per instance after applying the model
   matrix. With 64 roosters requested, **19 drawn and 45 culled**
   (`DAO_VIEW_STATS=1`), with no image change within the frame.
4. ~~Distance LOD using the `_ll`~~ (invalid premise; see phase 28).
5. Per-room streaming + job system for decode.

## Non-goals

- Reproduce the 2009 pipeline (neither its cost nor its limitations).
- Trade away decode precision/order: validating against the oracle remains
  mandatory; only the drawing path changes.
