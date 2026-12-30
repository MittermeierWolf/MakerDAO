# Phase 132 — Vulkan swapchain extent on Wayland (blurry UI in-game and after quitting)

## Symptom

The Options menu was crisp on the first main-menu launch, but blurry when opened during
gameplay and blurry again on the main menu after Exit Game. Every in-game overlay looked
soft at 4K, not just Options. The UI occupied the same physical size in all three
screenshots, so the difference was internal render resolution rather than UI layout.

## Root cause

`VulkanBackend` created its swapchain in the constructor, before `begin_frame()` knew the
requested render size (`width_`/`height_` were still 0). `create_swapchain()` fell back to
1280x720 when the surface reported an undefined `currentExtent`. X11 reports a concrete
`currentExtent`, so the extent self-corrected there. Wayland reports
`0xFFFFFFFF` (`undefined`), and `swapchain_extent_stale()` explicitly returned `false` in
that case, so the 1280x720 swapchain was never recreated.

Why only some launches were sharp:

- First main-menu launch: the window was created windowed and later set to fullscreen,
  changing the Wayland surface size and producing an out-of-date swapchain, which was
  recreated using the current render target size. Viewer swapchain setup also first ran
  the constructor with no render size, and the viewer never resizes the window; the
  1280x720 swapchain stayed, then the compositor upscaled it to 4K, softening all UI.
  Returning to the menu created a fresh overlay backend on an already-fullscreen window,
  so no resize event occurred and the 1280x720 fallback again stayed for the returned menu.
  Changing the in-game Video resolution had the same stale-extent problem.

## Fix

`native/src/render/vulkan.cpp`:

- Do not create the swapchain in `VulkanBackend`'s constructor; create it from
  `begin_frame()` after `create_targets(width, height)` has set `width_` and `height_`,
  when a swapchain is not already present.
- In `swapchain_extent_stale()`, for surfaces with undefined `currentExtent` (Wayland),
  compare `swap_extent_` against `width_`/`height_` instead of always returning false.
  This also recreates the swapchain when a live Video resolution change alters the render
  target on Wayland.

## Validation

- Clean build; `ctest --test-dir native/build --output-on-failure` 53/53;
  `.venv/bin/pytest -q` 521 passed, 20 skipped.
- Headless X11 smoke run of the main menu/Options shot at 3840x2160 completes.
- Root cause is Wayland-specific; the user's Wayland desktop is the confirmation target.
