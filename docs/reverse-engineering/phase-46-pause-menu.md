# Phase 46 — In-game pause / save / load / exit menu

## Observed data (read-only extraction)

### `mainmenu.gfx` (the in-game pause menu)

- `mainmenu.gfx` resolves to `packages/core/patch/patch003.erf`; stage 1024x768,
  10 root frames. Root clips: `Background_mc` (char 64, the runtime placeholder
  for the paused game frame — not a static backdrop), `LoginWidgetContainer_mc`
  (char 57, at (-12, 742.6)), and `Menu_mc` (char 79).
- `Menu_mc` timeline (13 frames) is the slide-in animation; frame 12 is the
  settled menu (`Sprite79.frames[12]`):
  - two 180-degree mirrored ornament instances `Sprite69` at (73,120) and
    (951,120), whose frame-0 artwork is the `MainMenu_I42`/`MainMenu_I41`
    side filigree;
  - the panel backing `Sprite74` at (276,115), scale 1.0, shape 73 tiled from
    `MainMenu_I48` (235x152) + `MainMenu_I46` (236x1 strip, used as the
    236x118 stretched middle band) + `MainMenu_I47` (235x278), bounds
    472x550;
  - the button container `Sprite78` at (365,216), scale 1.0, with six
    `bu_escape_m` button clips (294x57) at y offsets 0, 50, 100, 150, 200,
    and 300 (`ResumeGame_mc`, `SaveGame_mc`, `LoadGame_mc`, `Options_mc`,
    `Screenshots_mc`, `Exit_mc`), plus the winged divider `Sprite77`
    (`MainMenu_I4B`, 160x81) between `Player Profile` and `Exit Game`.
  - The normal button plaque art is `MainMenu_I1C` (294x57); the bright
    gold-outlined focus plaque is `MainMenu_I20` (294x57).
- The ActionScript makes the timeline layers visible at runtime: the authored
  placements have alpha 0. `native/tools/bake_pause_menu.py` settles
  `Sprite79` at frame 12, forces the authoring alpha to 1 for those layers,
  hides the runtime `Background_mc` placeholder and the login widget, removes
  the authored `ButtonText_MC` strings (the runtime draws localized labels),
  and renders `pause_chrome` on transparent black. The renderer accumulates
  premultiplied colour on transparent black; the bake un-premultiplies to
  straight RGBA.
- Login prompt geometry from the mainmenu widget tree: `Log In` label at
  root/LoginWidget x ~= 3.3, y ~= 717 (18 px `$TitleFont` `#ceb874`), subtext
  at x ~= 1.2, y ~= 746 (12 px, same colour). Talk-table text: `Log In`
  strref 325624, `(Click here to connect to the Dragon Age servers)` strref
  378159 (the movie's own default fields contain `LOGIN` and a `?`-marked
  connect prompt).
- Pause labels and localization ids (from `mainmenu.gfx` Localization class,
  confirmed in `core_en-us.tlk`): Resume Game 336209, Save Game 336194, Load
  Game 169422, Options 169423, Player Profile 378170, Exit Game 336210.

### `saveload.gfx` Save mode and the dialogs

- The Save Game screen uses the same 1024x768 two-column layout as Load Game
  (pinned in phase 45.6). Save mode differences from the retail screenshot
  `menu_save.jpg` and `SaveLoad.as`:
  - header/title and primary button read `Save Game` (strref 336194);
  - the list starts with a `New Save` row (selected by default), followed by
    the current character's existing saves (newest first, their custom saved
    name as the row label, e.g. `Castle Cousland`);
  - the bottom-left `Switch Character ...` button is absent;
  - metadata shows only `Location` and `Time played` (no `Last played`, no
    story paragraph);
  - `Delete Save` is dimmed while `New Save` is selected.
- `menu_namesave.jpg` naming prompt: text `Please name this saved game.`
  strref 363233; input starts with the current location display name; buttons
  `Save` / `Cancel` (Cancel strref 325484).
- `savinggame.jpg`: centered narrow banner with `Saving game...` strref
  336213; the game world and HUD remain visible while it shows; the game is
  paused for the duration.
- `exitgame_message.jpg`: text `Are you sure you want to quit the game in
  progress and return to the main menu?` strref 325620, broken after
  `progress`, buttons `Exit` / `Cancel`.

## Runtime implementation

- **Overlay rendering.** `native/src/ui/game_menu.cpp` (`GameMenuRenderer`)
  renders every in-game menu screen as a straight-alpha 1920x1080 overlay:
  transparent outside the UI, with a dark scrim over the live paused 3D
  frame (`GameMenuScreen::Pause` uses the baked `pause_chrome` at 1024x768
  centered 1:1 with button labels/focus plaque; `Saving` draws only the
  centered banner). `dao-area-view.cpp` draws that RGBA as one full-screen
  texture quad through the render backend (`Blend::Alpha`, no depth test)
  after the scene/HUD and before `resolve()`, so it works on both the
  software surface and the Vulkan `--present` swapchain.
- **Save/Load screens.** `dao::ui::SaveMenuRenderer` gained
  `SaveMenuMode::Save`, `populate_for_save(...)` (New Save + existing slots
  for the current character), overlay mode (transparent canvas + scrim),
  Hide-last-played/story/Switch-Character rules and the dimmed Delete Save
  state. The modal prompts (`SaveName`, `ExitConfirm`) draw the underlying
  screen, an extra dimming scrim and a bordered modal on top.
- **Viewer state machine (`dao-area-view.cpp`).** `Esc` in normal play opens
  `GameMenuScreen::Pause` (clearing movement/mouse-look) instead of exiting.
  Up/W and Down/S cycle Resume Game, Save Game, Load Game, Options, Player
  Profile, Exit Game; Enter activates; Esc resumes. Mouse motion/click hit
  tests use the same stage geometry. While any menu screen is active the
  simulation `dt` is forced to 0 (paused), including during `Saving`.
  - Save Game opens the Save screen for the current character (folder derived
    from `--load-save`, display name from `.met`/player name, location from
    `.met` area name or area resref, playtime from `.met` + session time).
    Enter/click on a row opens the name prompt prefilled with the location
    name (or the existing slot's label). `SDL_StartTextInput` is used outside
    `DAO_SIM_INPUT`; text input, Backspace, Tab/arrows focus toggle, Enter
    confirm, Esc cancel.
  - Confirming Save writes the patched GFF4 save (same writer as `--save-out`)
    from the loaded base save to `<portable root>/Characters/<folder>/Saves/
    Slot_N/savegame.das` (next free number) for New Save, or the selected
    existing slot, copies the character XML, shows the `Saving game...`
    banner for 0.8 s and then resumes gameplay. Saving from a session with no
    loaded base save logs `menu: cannot save yet without a loaded base save`.
  - Load Game opens the normal Load screen; Enter sets
    `AreaTransitionOutcome::load_save` and exits the viewer. `dao-game`'s
    viewer loop relaunches `dao-area-view --load-save <slot>` directly.
  - Exit Game opens the confirmation dialog (default focus Exit; Tab/arrows
    toggle; Enter activates; Esc cancels). Exit sets
    `AreaTransitionOutcome::return_to_menu`; `dao-game` rebuilds the menu
    renderer/textures on the shared window, re-discovers saves and shows the
    main menu again instead of terminating.
- **Event-coordinate fix (third playtest log).** The log showed
  `SDL_GetMouseState` returning out-of-window positions for clicks (`raw=(2047,843)`,
  `(1979,680)`, … in a 1912x998 window), so clicks were hit-testing completely
  wrong stage points and hover used stale coordinates. Menu hover and clicks
  now use the window-client-relative `SDL_MOUSEMOTION`/`SDL_MOUSEBUTTONDOWN`
  event coordinates directly; the per-frame pointer poll was removed and the
  jitter anchor is reset to a sentinel on each screen transition so the first
  real motion event (or click) establishes focus.
- **Hit-target fix (debug log playtest).** The debug log showed adjacent pause
  entries both matching the same pointer position: the authored plaques are
  57 px tall on a 50 px stride, so their rectangles overlap by 7 px. Hover
  picked the last matching entry while click picked the first, and one motion
  event could reassign focus twice (`raw=(844,485)` → 2 then 3), explaining
  both the highlight flipping and "clicking Save Game activated Resume". The
  pause menu now hit-tests disjoint 50 px bands centred on each button
  (`216, 269.5, 319.5, 369.5, 419.5, 494.5, 600`), with a 3 px pointer
  movement threshold to ignore jitter. On the Save/Load screen the overlapping
  movie button rectangles are similarly disambiguated: the primary
  Save/Load plaque wins over the top 15 px of the bottom row, Delete Save ends
  at x=733 and Cancel starts at x=733.
- **Input hardening (after first playtest).** The menu no longer consumes
  queued `SDL_MOUSEMOTION` events for highlighting: it clears any leftover
  relative mouse mode (camera look) on entering/while inside the menu and
  samples the live pointer once per frame with `SDL_GetMouseState`, only
  updating focus when the pointer actually moves. Clicks also read the live
  pointer coordinates; key auto-repeat only repeats Up/Down list movement and
  never re-triggers Enter/Esc activation. `DAO_MENU_DEBUG=1` logs window/render
  size, hover/click raw + stage coordinates, screen transitions and overlay
  redraw time.
- **Buffering fix (second playtest).** Overlay rendering was the input-lag
  culprit: each hover/focus change redrew the whole 1920x1080 overlay with
  per-pixel floating-point blending and bilinear blits, taking hundreds of ms
  while SDL queued keyboard/mouse events; the buffered events then replayed
  in bursts and flipped between screens. Rendering now uses direct scrim
  writes, a 1:1 native-size fast blit path and integer/short-cut pixel blends,
  bringing a hover/focus redraw to ~4 ms (12 ms for a modal with a second
  scrim). The whole menu (talk table, glyph atlases, chrome) is pre-warmed at
  viewer startup, menu transitions call `SDL_FlushEvents` plus an input-epoch
  timestamp guard to discard events buffered before the transition, and the
  pointer position is re-snapshotted so a stationary cursor cannot steal
  keyboard focus.
- **Test input hook.** `DAO_SIM_INPUT` now accepts key names in addition to
  single letters/mouse buttons: `esc`, `up`, `down`, `left`, `right`,
  `enter`, `space`, `backspace`, `tab`, `delete`.
- **`dao-game` multiple menu visits.** The menu renderer/textures are
  released before launching the viewer and recreated when the viewer returns
  with `return_to_menu`, so one SDL window survives the round trip. Exit from
  the main menu still ends the process.

## Verification

- `native/tools/bake_pause_menu.py "$ROOT" native/build/menu` bakes
  `pause_chrome` (1024x768) and `pause_button_focus` (294x56);
  `bake_menu.py --mode start` invokes it along with the save-menu art.
- `native/tests/save_menu_tests.cpp` covers the save-mode model (New Save
  selected first, existing labels, no character switching).
- Headless `dao-area-view` runs (dummy SDL, software backend, 1920x1080):
  - Esc pause screenshot shows the dimmed paused Castle Cousland frame, the
    centered `pause_chrome` panel, all six talk-table labels, the focus plaque
    on Resume Game and the Log In prompt bottom-left.
  - Esc → Down → Enter opens the `Save Game` screen showing New Save plus the
    portable test slots, Location / Time played, Save Game / dimmed Delete
    Save / Cancel and no Switch Character.
  - Enter on New Save opens `Please name this saved game.` with the default
    `Castle Cousland` in the input field, caret, Save/Cancel buttons and the
    dimmed Save screen behind.
  - Enter confirms the save: logs `Slot_2/savegame.das` (359404 bytes,
    character XML copied), shows the centered `Saving game...` banner over
    the world with HUD visible, and the saved file passes
    `compare_savegame.py` (1129 canonical lines, byte-identical patch).
  - Esc → five Downs → Enter opens the exit confirmation with the two-line
    message and Exit/Cancel.
  - Full `dao-game --load-save ... --software` run with injected keys: pause →
    Exit Game → Exit logs `returning to the main menu`, `main menu restored`,
    repaints the main menu (`focus -> New Game`) and exits on the frame cap.

## Limits / open items

- Typed save names and the existing slot's `.met`/string metadata are not
  rewritten yet (the writer patches numeric/float fields and copies `.met`
  unchanged); a new save therefore keeps the base save's saved-name metadata
  and uses the next `Slot_N` folder, while the prompt displays the typed name.
- Saving requires a loaded base save (`--load-save`); creating a save from a
  brand-new session needs a from-scratch GFF4 writer.
- Options, Player Profile, Delete Save and the character-select scene remain
  unwired. Login prompt is drawn but not clickable.
- Pause menu opens only in normal play (Esc still closes a conversation line
  first, as before); no pause during cutscenes yet.
