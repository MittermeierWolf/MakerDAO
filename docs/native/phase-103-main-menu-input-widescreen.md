# Phase 103 — Main menu input, 16:9 presentation and frame pacing

The title/main menu and its Options overlay were updated after the Options GUI
landed in phase 102.

## Changes

- **Mouse on the main menu itself**: hover over a title-menu row moves the
  existing gold focus mark (same composited focus bar as keyboard selection);
  left click on a row activates it through the same shared `activate_focus`
  path used by Enter/Space (New Game, Load Game, Options, Quit; unwired rows
  keep the existing status message).
- **Mouse coordinate handling in the main menu and Options overlay**:
  SDL_RenderSetLogicalSize converts incoming mouse events to the logical
  resolution on SDL2 2.32 (verified with a standalone Xvfb test).  The main
  menu and Options/save screens now share a 1920x1080 logical frame, so
  `logical_from_window` uses event coordinates directly when an SDL renderer is
  active, and mirrors the 16:9 letterbox transform only for the Vulkan overlay
  return-to-menu path (no SDL renderer).  This removes the double-scaling that
  made Options controls/dropdowns miss clicks in the main menu.  Options panel
  stage coordinates remain the centred 1024x768 1080p-safe-area transform
  (origin 448,156).
- **16:9 main menu presentation**: SDL logical size is now 1920x1080 for the
  title menu too (previously 1024x768, which SDL letterboxed to 4:3 inside the
  16:9 window).  The 4:3 baked title texture is copied to the full 1920x1080
  destination, and the Vulkan overlay path uses a 1920/1080 aspect override.
  The Options backdrop already stretched to 16:9, so both now match.
- **Frame pacing**: replaced the fixed `SDL_Delay(16)` (which capped the menu
  near 55-60 fps) with a display-refresh target (`SDL_GetCurrentDisplayMode`,
  fallback `SDL_GetDisplayMode`, 120 Hz fallback) using
  `std::this_thread::sleep_until`; long stalls (e.g. returning from the viewer)
  resync instead of bursting.  On a 120 Hz display the menu presents at 120 Hz
  like the in-game Vulkan path.
- **Verified live** under Xvfb with XTest synthetic mouse events: clicking the
  main-menu Options row opens Options; clicking the Video tab selects it;
  clicking the Resolution dropdown opens the eight-entry resolution list
  (1024x768 through 3840x2160) in the main menu overlay.  Scratch captures:
  `native/build/scratch/mainmenu_options.bmp` / `.png`.

## Files

- `native/tools/dao-game.cpp`: `menu_row_at`, shared `activate_focus`,
  `logical_from_window`, `menu_stage_from_window`, 1920x1080 logical size and
  texture destination, 16:9 Vulkan aspect override, refresh-rate pacing,
  title-menu hover/click branches.
- `docs/native/phase-102-options-menu.md` — Options GUI baseline.
- `PROJECT_STATE.md` — updated handoff/numbers.

## Notes

- The baked title artwork from `startmenu2.gfx` is authored at 1024x768; it is
  now displayed across the 16:9 logical frame.  A future 16:9-specific title
  bake/crop can revisit composition without changing input/overlay geometry.
- Main-menu SaveSelect/Origins screens still use keyboard navigation; the
  Options overlay supports the full pointer/tab/picker/slider/key-capture
  interactions in both hosts.
