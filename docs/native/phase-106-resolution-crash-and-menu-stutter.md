# Phase 106 — In-game resolution crash fix and menu stutter

## Resolution / full-screen crash (VK_ERROR_DEVICE_LOST)

- `VulkanBackend` swapchain recreation on resize/full-screen mode changes was
  unsafe:
  - `VK_SUBOPTIMAL_KHR` from `vkAcquireNextImageKHR` is a successful acquire
    that has already signalled the image-available semaphore; treating it like
    `VK_ERROR_OUT_OF_DATE_KHR` destroyed the swapchain and semaphores while an
    image was acquired, then ignored the replacement acquire result.  The
    stale `swap_index_` could index past the new swapchain image vector and
    lose the device.
  - `VK_ERROR_OUT_OF_DATE_KHR` retries now recreate before any image is
    acquired; a replacement acquire that is still out of date skips the frame
    (`recording_ = false`) and retries on the next frame after SDL has pumped
    the resize/full-screen events, instead of throwing and dropping to the
    software fallback.
  - `VK_SUBOPTIMAL_KHR` images are used without recreating the swapchain.
    Some compositors/drivers report `SUBOPTIMAL` persistently; recreating on it
    caused per-frame swapchain teardown (and device loss on resize/present).
    Swapchain recreation is now driven only by `OUT_OF_DATE` before an image
    is acquired, or by `swapchain_extent_stale()` (a defined surface
    `currentExtent` that differs from the active swapchain extent) at the
    start of the next frame before acquiring an image.
  - Present results schedule recreation only for `OUT_OF_DATE`; persistent
    `SUBOPTIMAL` is ignored and unrelated present errors are logged only in
    timing mode.
  - Swapchain extent is clamped to the surface min/max image extents;
    `destroy_swapchain` resets `swap_acquired_`, `swap_index_` and the recreate
    flag.
- `dao::platform::apply_video_mode` no longer toggles the window out of and
  back into full-screen when it is already in desktop full-screen (Wayland /
  fallback): that just recreates the surface/swapchain while the compositor
  owns the output mode.  Windowed transitions only leave full-screen if it is
  actually active before resizing.

## Options-menu stutter while moving the pointer

- The gameplay hover raycast and floating-name overlay now skip while any game
  menu is open (`!ctx.game_menu.active()`), removing per-frame mouse-driven
  pick/name work behind the Options screen.
- Pause screen chrome scrim/layer is cached per `(width, height)`, and the
  pause menu art (`pause_chrome`, pause button normal/focus) is baked at 2x
  (2048x1536 / 588x114) so the 4K pause screen uses exact-size blits and is
  crisp.  Rollover hover tween redraws at 3840x2160 dropped from ~13.4 ms to
  ~6.1 ms CPU (and the initial cache build from ~163 ms to ~126 ms including
  first-time 2x font-atlas load); at 1080p ~3.1 ms.
- `OptionsMenuState::open` resets `keyboard_nav` so a previous keyboard
  interaction cannot leave hover repaint mode active when reopened by mouse.

## Files

- `native/src/render/vulkan.cpp`: safe acquire/recreate loop, semantics of
  SUBOPTIMAL, present-result handling, swapchain extent clamping.
- `native/include/dao/platform/video_mode.hpp`: desktop full-screen no-op,
  conditional full-screen exit for windowed mode.
- `native/src/viewer/interactive_loop.hpp`: skip hover pick while menus are
  active.
- `native/src/ui/options_menu.cpp`: reset `keyboard_nav` in `open`.
- `native/src/ui/game_menu.cpp`: cached pause scrim/chrome layer.
- `native/tools/bake_pause_menu.py`: 2x pause chrome/button bake.

## Verified

- Build clean; `ctest`: 51/51; pytest: 513 passed, 17 skipped.
- Software Xvfb viewer resolution change (1280x720 -> 1024x768) still logs
  `video: mode 1024x768 fullscreen=0` and rebuilds faces without crash.
- Xvfb viewer Options mouse-motion test: redraw counter unchanged before/after
  pointer sweep; no UI repaint on hover.
- Pause render benchmark at 3840x2160: first build ~126 ms, steady redraw
  ~6.1 ms; 1920x1080 ~3.1 ms.
