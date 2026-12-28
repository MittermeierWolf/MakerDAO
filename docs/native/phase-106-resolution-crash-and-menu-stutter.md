# Phase 106 — In-game resolution crash fix and menu stutter

## Resolution / full-screen crash (VK_ERROR_DEVICE_LOST)

- **Stale texture descriptors on overlay resize (root cause of the resolution
  change crash).** When the menu overlay texture changed size (window 1280x720
  -> 1024x768, 3840x2004 -> 2560x1440), `upload_texture` destroyed its image
  view and created a new one.  The cached `texture_sets_` entry only compared
  the `VkImageView` handle values; drivers readily recycle the same handle
  value, so the "unchanged" check returned the old descriptor set still
  pointing at the destroyed view.  The next submitted frame sampled the stale
  view and the GPU dropped the device (`vkWaitForFences`/`vkQueueSubmit -4`).
  `TextureSetSlot` now carries a `texture_generation_` stamp, bumped whenever
  an existing texture view is destroyed, forcing cached descriptor sets to be
  rewritten before use.
- **Double swapchain acquire at startup (`vkAcquireNextImageKHR failed (1)`).**
  `dao-area-view` called the initial `draw_scene()` before the interactive
  loop even in presenting mode; that called `begin_frame()` and acquired a
  swapchain image without resolving.  The loop's first `begin_frame()` then
  acquired a second image with the already-signalled `image_available_`
  semaphore, which returned `VK_NOT_READY` (1).  The earlier strict handling
  threw it as fatal, producing `GPU window failed (status 1)` on every new
  game/load and a destructor/fallback crash.  The pre-interactive draw is now
  skipped for the interactive presenting path (the still-frame path still
  uses it), and `VK_NOT_READY`/`VK_TIMEOUT` skip the frame rather than aborting.
- **Target resize order.** `begin_frame` used to acquire the swapchain image
  and then call `create_targets()`, whose `destroy_targets()` calls
  `vkDeviceWaitIdle()` with the acquired image/acquire semaphore outstanding;
  on NVIDIA that stalls the queue.  Targets/frame buffers are now resized and
  cleaned up before swapchain acquire; the swapchain fallback extent also sees
  the new size on Wayland.  `vkWaitForFences` results are now checked.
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

## Options menu resolution state after in-game apply

- `MenuActivationState` keeps value copies of the viewer width/height/fullscreen.
  After applying a new Video mode from the pause Options screen, those copies
  were not updated, so reopening Options mapped the original dimensions back
  into a resolution index and displayed the old mode (e.g. 4K after switching
  to 720p).  The apply callback now syncs `menu_activation_state.width`,
  `height` and `fullscreen` alongside the live viewer dimensions/fullscreen
  state, so reopening Options preselects the active mode and the next change
  compares against it correctly.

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
- Headless Vulkan repro (`native/build/scratch/vk_resize_headless.cpp`): three
  1280x720 frames, then resizing the overlay texture and render target to
  1024x768 for four frames — previously `vkQueueSubmit failed (-4)` on the
  second resized frame; now completes all frames.
- Live Xvfb Vulkan viewer (`--present --future 300` interactive walk):
  opened Esc -> Options -> Video, selected 1024x768, OK; log shows
  `video: mode 1024x768 fullscreen=0`, swapchain recreated 1280x720 ->
  1024x768, and all 300 interactive frames completed with exit status 0 and
  no device-lost error.
- Reopen check on the same Vulkan viewer: after 1280x720 -> 1024x768 OK,
  reopened Pause -> Options -> Video; selecting the 1280x720 picker row (entry
  1) and OK produced `video: mode 1280x720 fullscreen=0` and saved
  `Resolution=1280x720`.  With the stale state the reopened menu showed the old
  1280x720 mode, so selecting entry 1 would have been a no-op and no mode
  change would have been logged.
- Software Xvfb viewer resolution change (1280x720 -> 1024x768) still logs
  `video: mode 1024x768 fullscreen=0` and rebuilds faces without crash.
- Xvfb viewer Options mouse-motion test: redraw counter unchanged before/after
  pointer sweep; no UI repaint on hover.
- Pause render benchmark at 3840x2160: first build ~126 ms, steady redraw
  ~6.1 ms; 1920x1080 ~3.1 ms.
