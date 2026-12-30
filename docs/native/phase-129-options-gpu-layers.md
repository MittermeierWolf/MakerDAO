# Phase 129 — Options tab-switch frame-time spikes removed

## Problem

After Phase 128, opening Options and clicking any tab still produced a visible
frametime spike in the performance overlay. `OptionsMenuRenderer::render`
rebuilt the whole screen on the CPU for every selected tab at the output size:

* stretched the 1920×1080 title backdrop to 3840×2160 (8.3 M bilinear pixels),
* added the 20% black scrim,
* alpha-blended the 2048×1536 chrome base into the frame,
* copied the resulting 33 MB canvas and uploaded it to the Vulkan overlay.

In addition `dao-game` presented the Options screen every frame even when
nothing changed.

## Change

* **GPU layer composition for Options**: an Options frame is now three
  textured quads drawn through the existing menu quad presenter:
  1. cached settled title backdrop (1920×1080) with tint `0.8` (equivalent to
     the 20% black scrim),
  2. the selected tab's 2048×1536 straight-alpha chrome base (centred
     1024×768 stage scaled to the output),
  3. a dynamic widget layer (`render_overlay`) of stage size
     (2048×1536 at 4K, 1024×768 at 1080p) holding labels, ticks, sliders,
     picker rows, key-binding rows and scrollbar in transparent straight alpha.
* **Pre-rendered per-tab overlay cache**: `dao-game` renders all five tabs'
  dynamic layers once during startup/prewarm with the current Options state and
  caches them keyed by the visual state relevant to that tab (tab-specific
  settings, key bindings on Controls, picker/remap/scroll state, keyboard
  navigation hover state; mouse hover is ignored while `keyboard_nav` is false,
  matching what the renderer actually draws). Tab clicks copy the cached layer
  (12.5 MB at 4K) into the reusable overlay texture and bump its revision.
* **Base artwork preload**: all five base textures and the settled backdrop are
  pre-uploaded via `render::Backend::preload_texture` (`VulkanBackend::ensure_image`)
  before interaction, so tab switches never allocate/upload immutable textures.
* **Present only on change**: the Vulkan Options screen calls `present_quads`
  only when `options_present_dirty` is set (open, tab switch, control/hover
  change, resize/expose), not at 120 Hz while idle.
* **Shared quad API**: `TitleQuad` is now an alias of `dao::ui::DisplayQuad`
  (adds per-quad RGB tint for the darkened backdrop), and
  `compose_display_quads` provides the CPU mirror used for BMP shots/parity.

## Measurements (3840×2160 output, xvfb Vulkan)

* Per tab click after prewarm: overlay cache build/copy **0.9–1.2 ms**
  (Controls included), dynamic texture upload **~2.4 ms**, present record/draw
  **~2.4 ms** CPU. The remaining ~39 ms in that run was Xvfb's present/pace
  wait, not application work.
* On cache miss, Controls dynamic-layer raster (≈1000 glyphs) was ~16 ms; the
  prewarmed cache removes it from ordinary tab clicks and it only runs when a
  Controls-visible state (scroll/remap/key binding) actually changes.
* Visual parity: CPU-mirrored GPU quad composition vs the old full CPU Options
  render at 3840×2160 has RMSE **0.00049–0.00062** across all five tabs
  (differences are only antialias/rounding edge residuals), and visual checks
  confirm complete Game/Controls/Audio/Video/Online layouts.

## Files

* `native/include/dao/ui/display_quad.hpp` (new),
  `native/include/dao/ui/title_screen.hpp`, `native/src/ui/title_screen.cpp`,
  `native/include/dao/ui/options_menu.hpp`, `native/src/ui/options_menu.cpp`,
  `native/include/dao/render/render.hpp`, `native/src/render/vulkan.cpp`,
  `native/tools/dao-game.cpp`.
