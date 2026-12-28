# Phase 104 — Video resolution and full-screen apply

The Options → Video selections now drive the actual window/back-buffer size
instead of only writing `DragonAge.ini`.

## Behaviour

- `Options → Video → Resolution` maps the eight shipped choices to concrete
  sizes via `options_resolution_mode(index)` (`1024x768` through `3840x2160`).
- `OK` compares the working settings against the snapshot opened from the live
  window state (so an untouched OK does not apply stale defaults):
  - Windowed mode resizes the SDL window to the chosen size and centres it.
  - Full-screen mode requests an exclusive SDL full-screen mode at the chosen
    size, with a borderless desktop-full-screen fallback when the driver or
    compositor rejects the mode switch.
  - Persisted settings are applied at the next `dao-game` boot; the area viewer
    receives the updated `--width/--height` and the resolved window is reused
    after returning to the main menu / loading the next area.
- In-game (`dao-area-view`) apply updates:
  - `width/height` and `render_width/height = size * supersample`,
  - the Vulkan render target/swapchain (swapchain recreation also handles
    `VK_SUBOPTIMAL_KHR` after a window resize) and the software SDL texture,
  - the UI overlay canvas/texture and all menu renderers,
  - the HUD/dialogue/floaty font faces (reloaded for the new frame height),
  - the area transition outcome so the host keeps the new size.
- Typeface scaling: `OptionsMenuRenderer`, `GameMenuRenderer` and
  `SaveMenuRenderer` reload their FreeType faces by the stage safe-area scale
  (`min(width/1920, height/1080)`), so 4K renders rasterize 13–26 px glyphs at
  native pixels rather than upscaling a 1080p canvas.  The main menu Options
  overlay/save surfaces are dynamically sized with the window resolution.
- Mouse coordinate mapping follows the current logical window size for the
  main menu, Options/save overlays and the area viewer's stage hit tests.

## Files

- `native/include/dao/platform/video_mode.hpp`: `apply_video_mode` and
  `sync_video_settings` (SDL window size/full-screen mode + live-state sync).
- `native/src/ui/options_menu.{hpp,cpp}`: resolution-mode lookup helpers and
  font-scale-aware Options renderer.
- `native/src/ui/game_menu.cpp`, `native/src/ui/save_menu.cpp`: font scale
  refresh for pause/save overlays.
- `native/src/viewer/startup.{hpp,cpp}`: `load_viewer_fonts` reusable for
  runtime resolution changes; HUD face clamp extended for 4K.
- `native/tools/dao-game.cpp`: startup saved-video apply, dynamic save/options
  surfaces, main-menu OK applies video mode, returned-menu size restore.
- `native/tools/dao-area-view.cpp`, `native/src/viewer/interactive_loop.hpp`,
  `native/src/viewer/menu_save_ops.{hpp,cpp}`: in-game OK apply callback,
  option-to-live-window sync, UI/HUD target rebuild, transition size handoff.
- `native/include/dao/runtime/area_view.hpp`,
  `native/src/render/vulkan.cpp`: transition size fields and swapchain
  suboptimal/out-of-date handling.

## Verified

- Build clean; `ctest --test-dir native/build`: 51/51; pytest 513 passed,
  17 skipped.
- Xvfb + XTest main-menu flow: Options → Video → Resolution → 1024x768 → OK
  wrote `FullScreen=0, Resolution=1024x768` and logged
  `video: mode 1024x768 fullscreen=0`; a fresh start with that `DragonAge.ini`
  logged the same mode at boot.
- Xvfb + XTest in-game flow (software viewer, pause → Options → Video →
  1024x768 → OK): logged `video: mode 1024x768 fullscreen=0` and rebuilt faces
  (`text: 13 px face`, dialogue 16 px), confirming the live UI/HUD path.
- 3840x2160 Options Video preview crop reviewed at native pixels: dynamic
  labels render at scaled 26 px glyph height (crisp), while the baked GFX
  chrome scales separately.

## Notes

- The title screen is baked at native 3840x2160 (phase 105), and Options
  labels are drawn dynamically with FreeType over the baked chrome; dynamic
  Options/HUD/dialogue/journal text is rendered at the selected resolution.
- Audio volume/disable and vsync settings remain persisted values for future
  mixer/renderer apply hooks (the resolution/full-screen path is live).
