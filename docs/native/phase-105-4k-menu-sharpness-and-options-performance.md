# Phase 105 — 4K menu sharpness and Options hover performance

## Performance (Options mouse motion)

- Mouse motion over the Options screen no longer dirties the full-resolution UI
  overlay. Hover fields are still tracked for click routing, but hover/focus
  outlines are keyboard-navigation feedback only (`OptionsMenuState.keyboard_nav`),
  and mouse motion clears keyboard focus with a single repaint when needed.
  Moving the pointer across the Options screen therefore keeps the scene at its
  normal frame rate.
- `OptionsMenuRenderer` caches the scrim + per-tab chrome layer per
  `(width, height, tab, backdrop)` in `Impl::StaticCache`. Hover/click redraws
  copy the cached 4K layer (`memcpy`, ~2 ms at 3840x2160) instead of
  re-rasterising the scrim and scaling the art every repaint.
- `GameMenuRenderer::render` skips its full-canvas clear for the Options and
  Journal screens because those renderers overwrite every pixel themselves.
- Mechanical edits that repaint continuously (slider drags, clicks, keyboard
  navigation) remain immediate and are now cheap; only the first open of a tab
  at a new resolution pays the one-time cache build/font-atlas cost.

## Menu text sharpness

- Options static labels (tab labels, title, section headers, control labels,
  buttons) were removed from the baked GFX chrome. `bake_options_menu.py`
  walks the movie text placements and writes `options_labels.txt`
  (`tab|strref|fallback|x|y|align|font_px|colour`). `OptionsMenuRenderer`
  draws those labels with FreeType at the current resolution, so every label
  is native-resolution crisp at 4K. The baked tab bases are rendered at 2x
  (2048x1536) for the surrounding chrome.
- Journal (`JournalMenuRenderer`) now reloads all seven faces scaled by the
  1080p safe-area scale, and its wrap/line-height/scroll layout converts face
  metrics back to stage units so 4K text stays proportionally laid out and
  legible instead of remaining 12–18 px tiny. `scroll_description` uses the
  same runtime scale.
- The main title screen is baked at native 3840x2160 (whole stage scaled with
  the GFX vector font so menu row labels are crisp at 4K); `title.rows` and
  the runtime hit/focus geometry are scaled to the 3840x2160 stage. Title
  renders now fill 16:9 at native resolution, with focus bar thickness and
  hit margins scaled accordingly.
- Save menu fonts were already scale-refreshed in phase 104; pause chrome has
  no baked labels and draws its labels dynamically at scale.

## Files

- `native/include/dao/ui/options_menu.hpp`, `native/src/ui/options_menu.cpp`:
  `keyboard_nav`, static layer cache, label metadata parser/FreeType drawing.
- `native/src/viewer/interactive_loop.hpp`, `native/tools/dao-game.cpp`:
  mouse motion no longer triggers Options repaint; keyboard navigation sets
  `keyboard_nav`; mouse click clears it.
- `native/src/ui/game_menu.cpp`: clear skip for Options/Journal screens.
- `native/src/ui/journal_menu.cpp`: resolution-scaled journal faces and
  layout/scroll metric conversion.
- `native/tools/bake_options_menu.py`: 2x chrome bake, label hiding, label
  placement sidecar.
- `native/tools/menu_shell.py`, `native/tools/bake_menu.py`
  (`--scale 3.75 2.8125` start-menu bake, scaled `title.rows`),
  `native/tools/dao-game.cpp` (stage-scaled compose/focus geometry, minimum
  window size, 4K title asset).

## Verified

- Build clean; `ctest`: 51/51; pytest: 513 passed, 17 skipped.
- Options renderer benchmark at 3840x2160: first tab cache build ~95 ms
  (one-time), subsequent hover redraws ~2–4 ms; at 1920x1080 ~0.2 ms after
  cache.
- Xvfb viewer test (`DAO_MENU_DEBUG=1`): opening Options logged one redraw
  (`157 ms` first open at 1280x720, including font atlas build); moving the
  pointer across the Options panel left `menu-debug: redraw` count unchanged
  (4 before/4 after).
- 4K Options Video preview crop: FreeType labels/tabs/buttons crisp and
  aligned; 1920x1080 preview also shows all labels.
- 4K Journal render crop: title and description crisp at 4K with correct
  wrapping.
- 4K main-menu title crop: GFX vector row labels crisp at native pixels;
  main-menu `--shot` produces a 3840x2160 frame with focus bar scaled.
