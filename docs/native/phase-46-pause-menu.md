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

- Ground-truth UI correction (fourth playtest, "do not guess"):
  - Pause: hit test is the authored 294x57 plaques at (365, 216/266/316/366/
    416/516) with Scaleform topmost-depth priority (Resume 63, Save 51,
    Load 39, Options 27, Online Features/Profile 15, Exit 1), no jitter
    threshold.  PC MainMenu leaves FocusManager without a current focus, so
    open_pause starts `pause_focus = -1`; any arrow selects the topmost
    Resume, then navigation clamps (GeometricContainer BRD_IGNORE on all
    directions); Enter does nothing until a button is focused.
  - Save/Load: list mask is 500x352 at (4,87) and rows use OptimizedList
    stride 32 (item height 30 + 2 px gap), 11 fully visible rows, first row
    at y=87, highlight 500x28 at row+1, right-aligned gold label whose right
    edge is stage x=504 at top y=row+2.  Clicks hit-test those rows and the
    movie's actual HitArea_mc rects for Save/Load plaque, Delete, Cancel and
    Switch Character; double-click (300 ms, same row) activates like
    StickyButton.  Details/title/player/story text coordinates now use the
    DisplayList values (right edges 939/907, labels x527, story x526).
  - Save labels match SaveLoadProxy::AddSaveFileInfo: manual slots show only
    the title (no "Save (N) - " prefix), QuickSave/AutoSave/PostCampaign get
    prefix + " (N) - "; Last played is shown in Save mode for existing rows
    and hidden for New Save; Last played uses DateTimeLocalization
    "[12h]:[mm] [AM/PM], [d]/[M]/[yyyy]" (no zero-padded hour/day/month).
    New Save/empty-list labels are looked up from the talk table in render.
  - SaveName/ExitConfirmation are the real popuplayer.gfx DiagPop_2_m layout
    (518 wide at (253, top), 68.8 text inset, 434 text width, 24.9 divider,
    450x36.9 input, two 252.9x46 buttons 237 px apart with right button on
    top, LayOutProperly height = Buttons.y + 46 - Text.y + 120) with baked
    popup_background/popup_divider/popup_button assets; localized Save/Cancel,
    Exit/Cancel and overwrite prompt; 20-char name limit; Popups alpha-0.5
    scrim.  Click hit-testing calls the renderer's popup_button_at() so the
    right (topmost) button wins the 16 px overlap.
  - New Game's save-name default resolves the ARE root Name locstring from
    the merged talk table (Area.Name) instead of the raw area resource.
  - `DAO_SIM_INPUT` supports optional window coordinates `@x/y` for
    `lmb`/`rmb` and a `move` pseudo-event for headless click/hover tests;
    `DAO_MENU_DEBUG=1` also logs menu key presses.

- **Pause buttons (RollOver / Down, fifth playtest):** the gold outline was
  wrongly drawn as the hover/focus highlight.  Re-reading `mainmenu.gfx` after
  fixing `dao_port/gfx.py` `_apply()` (PlaceObject2 `move` with a color
  transform ignored the new alpha) shows char38 `bu_escape_m` is a
  SharedLibrary.PushButton with:
  - `RollOver_mc` char31: 10-frame 60 fps animation, two copies of char30
    -> sprite30 -> shape29 (`MainMenu_I1C`, 294x57).  Frame0 has depth1 alpha
    0.80078125 and depth3 alpha 0; frames 1..9 ramp depth1 to 1.0 and depth3
    0->1.0 (values in `game_menu.cpp`).  RollOver.as plays this forward on
    `onRollOverHitArea` and backward on `onRollOutHitArea`; FocusItem
    `NavigateOn/Off` call the same handlers; MainMenu.as chains the rollover
    sound onto `onRollOverHitArea`.  Hover is therefore a brightening of the
    normal plaque, not a ring.
  - `Down_mc` char35 frame1 overlays char34 -> sprite34 -> shape33
    (`MainMenu_I20`, 294x57 gold outline) while the button is held; it is not
    the focus/hover art.  `Disable_mc` char37 frame1 dims the plaque and text
    to alpha 0.5 (unused in pause; Save is always enabled in-game).
  - Mouse RollOver is independent of FocusManager focus: on PC MainMenu
    never sets an initial focus, moving the mouse onto a button plays that
    button's RollOver without changing `pause_focus`, moving off plays it
    backward (`pause_hover = -1`), and keyboard focus plays its own RollOver.
  - `bake_pause_menu.py` now removes the char38 button clips from
    `pause_chrome` and renders the two 294x57 source sprites separately:
    `pause_button_normal` (char30) and `pause_button_focus` named for the
    Down overlay (char34).  The runtime draws normal/hover per button using
    the frame alpha table, animates progress at 9/60 s, overlays Down only
    while pressed, keeps the label at `#ceb874` in all states, and clears
    hover/rollover state when leaving Pause for Save/Load/Exit screens.
  - Headless validation: rest has six faint plaques and no highlight; moving
    the pointer over Save Game brightens only that plaque; moving off returns
    to rest; keyboard Down brightens Resume; click at Save Game still opens
    the save screen.

## Validation

- `ctest --test-dir native/build --output-on-failure`: 44/44.
- `.venv/bin/pytest -q`: 477 passed / 17 skipped.
- Headless viewer runs with `DAO_SIM_INPUT` confirmed: pause screen (labels,
  focus, login, dimmed world), Save Game screen, save-name prompt, `Saving
  game...` banner and `Slot_2` save output (`compare_savegame.py` 1129 lines,
  0 mismatches), exit confirmation and the full `dao-game` Exit Game → main
  menu restoration path.

## Open

- Wire Delete Save/Options/Profile/character-select; add in-game loading after
  Load Game beyond the viewer relaunch; pause during cutscenes.
- Save-name overwrite prompt and creature health / journal / codex persistence
  for New Game saves (the minimal writer only carries the fields documented
  above).
- RollOver/Down button artwork and FocusManager state (next fix, based on
  `mainmenu.gfx` char38/31/35 animation and the `_apply` color-transform parser
  fix).
