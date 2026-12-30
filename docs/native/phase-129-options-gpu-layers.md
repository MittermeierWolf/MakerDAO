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

* **GPU layer composition for Options**: an Options frame is composed as a
  layered quad stack each frame:
  1. the live animated title quads from `TitleScreen::build_frame` (clouds,
     blood-drop, shine and menu rows keep moving behind the dialog),
  2. a 1×1 black `veil` quad at 51/255 alpha (the 20% black scrim),
  3. the selected tab's 2048×1536 straight-alpha chrome base (centred
     1024×768 stage scaled to the output),
  4. a dynamic widget layer (`render_overlay`) of stage size (2048×1536 at 4K,
     1024×768 at 1080p) holding labels, ticks, sliders, picker rows,
     key-binding rows and scrollbar in transparent straight alpha.
* **Pre-rendered per-tab overlay cache**: `dao-game` renders all five tabs'
  dynamic layers once during startup/prewarm with the current Options state
  into five persistent GPU `render::Texture`s keyed by the visual state
  relevant to that tab (tab-specific settings, key bindings on Controls,
  picker/remap/scroll state, keyboard-navigation hover state; mouse hover is
  ignored while `keyboard_nav` is false, matching what the renderer actually
  draws). Tab clicks only point the quad list at that tab's already-uploaded
  texture — no CPU raster, no 12.5 MB copy and no texture upload.
* **Base artwork preload**: all five base textures, the veil and all five
  dynamic layers are pre-uploaded via `render::Backend::preload_texture`
  (`VulkanBackend::ensure_image`) before interaction.
* **Present every frame**: the Options screen submits the layered frame on
  every vsync with the animated title backdrop, so MangoHud sees normal FPS
  and the main menu animations never freeze behind the Options panel. The
  SDL software fallback still uses the cached static backdrop worker.
* **Shared quad API**: `TitleQuad` is now an alias of `dao::ui::DisplayQuad`
  (adds per-quad RGB tint for the darkened backdrop), and
  `compose_display_quads` provides the CPU mirror used for BMP shots/parity.

## Measurements (3840×2160 output, xvfb Vulkan)

* The Options frame is the same ~39-quad draw as the animated main menu plus
  the overlay/base/veil (previously 34–36), all textures pre-uploaded; there is
  no per-frame CPU composition or upload.
* Cache misses (control/hover/scroll changes) re-render that tab's dynamic
  layer on CPU: ~2 ms for Game/Audio/Video/Online and ~16 ms for Controls
  (≈1000 glyphs), then upload ~2.4 ms once. Ordinary tab clicks are cache hits
  and only swap texture pointers.
* In the earlier upload-per-tab draft, per-tab cache lookup/copy was
  0.9–1.2 ms, upload ~2.4 ms and present record/draw ~2.4 ms CPU at 4K; the
  persistent per-tab textures remove the copy and upload from tab clicks.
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
