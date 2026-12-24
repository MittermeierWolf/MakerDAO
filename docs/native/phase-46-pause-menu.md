# Phase 46 — In-game pause / save / load / exit menu

- Added `dao::ui::GameMenuState` / `GameMenuRenderer` (`native/include/dao/ui/game_menu.hpp`,
  `native/src/ui/game_menu.cpp`): pause chrome layout from `mainmenu.gfx` (1024x768
  centered 1:1 over the live frame), localized six-entry menu, focus plaque,
  login prompt, save-name modal, saving banner and exit confirmation dialog.
- Added `native/tools/bake_pause_menu.py` (also run by `bake_menu.py --mode start`):
  settles `mainmenu.gfx` frame 12, forces runtime-visible layers, renders on
  transparent black and un-premultiplies into `pause_chrome.rgba` (1024x768) and
  `pause_button_focus.rgba` (294x56).
- Extended `SaveMenuState`/`SaveMenuRenderer` with `SaveMenuMode::Save`,
  `populate_for_save(...)`, transparent overlay mode, Save-mode details rules
  (no Last played/story/Switch Character, dimmed Delete Save) and an alpha-aware
  compositor.
- `dao-area-view`:
  - Esc opens the in-game pause menu instead of exiting; simulation `dt` is 0
    while any menu screen is active (including Saving, which lasts 0.8 s).
  - keyboard + mouse handling for pause entries, Save/Load screens, save-name
    text input, saving banner and exit confirmation.
  - renders the menu as a straight-alpha full-screen texture quad through the
    backend on every frame before `resolve()` (works with `--software` and
    Vulkan `--present`).
  - Save writes from the loaded base save through the existing patch writer to
    the portable root (`Slot_N`), copies character XML, then resumes after the
    banner. Load emits `AreaTransitionOutcome::load_save`; Exit emits
    `return_to_menu`.
  - `DAO_SIM_INPUT` accepts named keys (`esc`, `up`, `down`, `left`, `right`,
    `enter`, `space`, `backspace`, `tab`, `delete`).
- `dao-game`:
  - viewer loop handles `load_save` by relaunching the viewer at that save and
    `return_to_menu` by returning to the menu loop.
  - releases/recreates the menu SDL renderer/textures around the viewer run so
    Exit Game can restore the main menu in the same window.
- `native/tests/save_menu_tests.cpp` covers Save-mode model behavior.

- Input handling fix (after first playtest): mouse focus is polled from the
  live absolute pointer (`SDL_GetMouseState`) once per frame only when the
  pointer moved, relative camera-look mode is cleared while menus are open,
  clicks use live pointer coordinates, and key repeat only navigates lists
  instead of re-activating buttons. `DAO_MENU_DEBUG=1` prints hover/click
  raw+stage coordinates and window/render sizes.

- Event-coordinate fix (third playtest): `SDL_GetMouseState` returned
  out-of-window coords in the log; hover/clicks now use `SDL_MOUSEMOTION` /
  `SDL_MOUSEBUTTONDOWN` window-relative event coordinates directly, with the
  poll loop removed.
- Hit-target fix from the `DAO_MENU_DEBUG` playtest log: pause entries overlap
  by 7 px in the movie (57 px plaques on a 50 px stride), so one pointer
  position matched two entries (hover last, click first). Both hover and
  click now use one disjoint band lookup plus a 3 px jitter threshold; the
  Save/Load screen's overlapping primary/bottom buttons get explicit
  priority/partitioned hit regions.
- Buffering/performance fix (second playtest): scrim fills, 1:1 native-size
  blits and pixel blending were optimized (hover/focus redraw ~4 ms, modal
  ~12 ms); the talk table, glyph atlases and chrome are pre-warmed at viewer
  startup; screen transitions flush buffered SDL input and apply an input
  timestamp epoch so old key/click events cannot replay into the new screen.

## Validation

- `ctest --test-dir native/build --output-on-failure`: 44/44.
- `.venv/bin/pytest -q`: 477 passed / 17 skipped.
- Headless viewer runs with `DAO_SIM_INPUT` confirmed: pause screen (labels,
  focus, login, dimmed world), Save Game screen, save-name prompt, `Saving
  game...` banner and `Slot_2` save output (`compare_savegame.py` 1129 lines,
  0 mismatches), exit confirmation and the full `dao-game` Exit Game → main
  menu restoration path.

## Open

- Persist user-entered save names into `.met`; support saving without a loaded
  base save; wire Delete Save/Options/Profile/character-select; add in-game
  loading after Load Game beyond the viewer relaunch; pause during cutscenes.
