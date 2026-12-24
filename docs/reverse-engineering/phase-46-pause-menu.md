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

## Ground-truth UI facts recorded in this pass

Source hashes (SHA-256, merged resources read from the install):
`mainmenu.gfx` 6aaddee645a5779692d17d3999b583b8ab26d6c1dc1010d994a4fa4776010533,
`saveload.gfx` 48bb12a06d26a01760757b49f23298993af2258f8225b1c7bfb32aec02774887,
`popuplayer.gfx` 5710581275492afc69b06509f88a4df4260f6b5ab4acbe03d31aa3d5d1c35866,
`datetimelocalization.gda` 9c6c2ce8197aa44f8f37330788b18431fe5f3e4ae3f15102753e3af461009b89.
Re-read with
`PYTHONPATH=src .venv/bin/python - <<... dao_port.gfx.parse_movie(rm.read(...)) ...>>`.

- `mainmenu.gfx` Menu_mc char79 frame12 places char78 ButtonContainer at
  (365,216); char78 frame0 depths: ResumeGame 63 y0, SaveGame 51 y50,
  LoadGame 39 y100, Options 27 y150, Screenshots (OnlineFeatures init) 15
  y200, Exit 1 y300; char38 button symbol covers 294x57.  MainMenu.as
  SetupMainMenuInitFunctions calls FocusManager.SetCurrentFocus only for
  non-PC or controller; default is no focus.  StartScene_Default adds a
  GeometricContainer with BRD_IGNORE for Up/Down/Left/Right; with null
  current focus FindNextValidIndex returns the topmost visible item (Resume)
  for any direction, otherwise border directions ignore (no wrap).
- `saveload.gfx` ScrollingSaveList_mc at (4,87): Viewport_mc (char35 scale
  0.35039,0.50505) masks char34 (shape char? 355x431 at scale 4.0197,1.6172)
  -> visible mask 500x352; Scrollbar_mc at (495,5).  OptimizedList.as uses
  item height 30 plus fixed `_loc16_=2` gap -> stride 32.  bu_savefile_m
  (exp30) Down_mc frame1 shows char24/SaveLoad_I16 500x28 alpha 0.801 at
  item y1; module_bu_txt TextField bounds (-2,-2,498,23.6) at item (1.9,2)
  right-aligned -> label right edge stage x=504, top y=row+2.
  SaveLoad.SaveLoad.as sets no per-mode label differences; AddSaveFileInfo
  prefixes manual empty vs QuickSave/AutoSave/PostCampaign localized prefix.
- HitArea_mc facts: SaveLoad bu_big HitArea char75 world 346x26 -> button
  transform scale (1.10405,1.06154) offset (-58,9.4) => 382x27.6; ArrowButton
  /ArrowButton_Backward scale (0.68204,1.06154) offset (10/11,9.4) =>
  236x27.6.  Clip origins: SaveButton (601,622), LoadButton (600,622),
  Delete (485,655), Cancel (725,655), SelectHero (159,622).  Resulting
  stage hit rects are in `native/include/dao/ui/save_menu_layout.hpp`.
- `popuplayer.gfx` DiagPop_2_m frame1: Background_mc char108 at (-259,0)
  scale y2.75 (inventory_I303 518x112, center alpha 192), Text_mc (-220.4,
  68.8) width 434, HeadDivider char111 at (-173,50.5), FootDivider at
  (-172, text bottom), InputField char176 (shape char5 450x36.9), Buttons_mc
  (-245,..) with two DiagPop_2Bu buttons 237 px apart rotated -1 (253x46,
  DialoguePop_I17); right button depth13 wins 16 px overlap.  PopupLayer.as
  LayOutProperly: text height = line count * dynamic text height (start
  char144 bounds height 98 for 4 lines), divider height 24.9, Background
  height = Buttons.y + 46 - Text.y + 120, dialog top=(768-h)/2; root
  Background_mc scrim alpha 0.5.  ShowDialogBox sets TextField maxChars=20.
  Button labels: left TextField right-aligned ending 506.3, right mirrored
  TextField left-aligned starting 516.05; labels use $TitleFont 18 #ceb874.
  Strings: prompt 363233, overwrite 336206, delete confirm 336201, last-save
  prefix 336202, Delete 336204, Cancel 325484, Exit 363223, Save 363239.
- DateTimeLocalization `/datetimelocalization.gda` row en-us: elapsed
  "[hh]:[mm]:[ss]" (hours unpadded), date "[12h]:[mm] [AM/PM], [d]/[M]/[yyyy]".
  Trailing `\x00` padding in talk-table rows is stripped at render.
- `SaveLoadProxy::HandleMessage(DeleteSaveGameMessage)` 0x006D16B0 deletes the
  slot folder tree and refreshes saves/heroes; UI confirmation text in
  SaveLoad.as (`LOC_DELETE_CONFIRMATION`, prepends `LOC_LAST_SAVE_PROMPT +
  "\n"` when save list has only that entry).  Native still leaves deletion
  unwired; buttons log the not-wired notice.

### From-scratch GFF4 save writer (New Game sessions)

- A New Game session has no loaded base GFF4 to patch (the patch writer only
  preserves/updates fields already present in a retail save).  The from-scratch
  writer emits a complete `SAVE V1.1` GFF4 and sibling `SVMT V1.1` `.met` using
  the same root labels as retail saves:
  - root template 0 fields in declaration order: `16000` Campaign (struct 1),
    `16001` AreaList (struct list 2), `16002` PlayerChar (struct 6),
    `16003` PartyList (struct 9), `16004` SaveVersion (struct 12);
  - nested templates in DFS registration order: 1 Campaign (`16014` string),
    2 Area (`1` resref, `23` object id, `16010` placeables list, `16011`
    creatures list, `16015` waypoints list, `16020` min creature importance),
    3 Placeable (`3,4,5,23,16100 state,16101 usable,16201 active,16222 tag,16250 plot`),
    4 Creature (`3,4,5,23,16201,16222,16250,16236 health,16237 max health,
    16240 rank,16241 group,16245 team`), 5 Waypoint (`4,5,23,16201,16222,
    16710 map note,16711 note enabled,16713 note type`), 6 PlayerChar (`16208`
    player struct, `16295` zoom float, `16296` legend byte, `16298` time),
    7 Player (`3,4,5,23,16255` tlkString name, `16201`, `16320` appearance
    struct, `16951` sound set, `16250`), 8 Appearance (`16321` type, `16322`
    gender, `16328` morph), 9 Party (`16278` leader, `16270` selected,
    `16212` money, `16400` plot manager), 10 PlotManager (`16401` plot list),
    11 PlotEntry (`16402` GUID string, `16403..16406` four flag words),
    12 SaveVersion (`16007` cheat byte, `16770` build, `16771` internal);
  - `SVMT` template 0 has the 12 retail metadata fields `16500..16510`,
    `16514`: strings 16500 description, 16501 area, 16508 name, 16509 save
    name, 16510 module, 16514 module overrides; ints 16502 time, 16503 level,
    16504 class, 16505 gender, 16506 race, 16507 background.
- Physical GFF4 layout: 28-byte header (`GFF V4.0PC  ` + 4-char file type +
  `V1.1` + LE template count + LE data offset), 16-byte templates (BE label,
  LE field count, LE field offset or `0xFFFFFFFF`, LE size), 12-byte field
  declarations (LE label, `(flags << 16) | type`, LE offset), 4-byte aligned
  data.  Inline structs/lists allocate at their parent offset; struct lists
  are a 4-byte count (+`0xFFFFFFFF` for empty) followed by inline entries;
  strings are a 4-byte UTF-16 code-unit count followed by LE units (empty ->
  `0xFFFFFFFF` pointer); tlkString is LE strref + string pointer.
- Plot flags are the full 1,193-entry shipping plot table serialized sorted by
  lowercase GUID; placeables/creatures/waypoints come from the live ARE object
  map (`CREATURE`, `PLACEABLE`, `WAYPOINT`) and doors update placeable state;
  player pose/yaw, area display name, time played and 0.8 s save banner are
  live.  A New Game save in Castle Cousland is 122,384 bytes (56 placeables, 57
  creatures, 1,193 plots); `.met` is 362 bytes and carries the typed save name
  (`Castle Couslande` after typing an extra `e` in the headless test).
- Cross-language parity: Python `savegame.build_save_bytes` /
  `build_metadata_bytes` and C++ `dao::content::build_save_bytes` /
  `build_metadata_bytes` produce identical bytes; the fixture test locks both
  to FNV-1a 64 `0x53229D0EDBF119C3` (SAVE, 1,516 bytes) and
  `0xC1EECDD1BACF2F5B` (SVMT, 346 bytes) / SHA-256 values in the Python test.
  Rebuilding the C++ New Game output in Python is also byte-identical (SHA-256
  `4bcdbe2f...f013e673` for the 122,384-byte `.das`, metadata `7ce5f8d4...`.
- Headless replay: `DAO_SIM_INPUT` Esc, Down, Enter (Save Game), Enter (New
  Save), `e`, Enter writes
  `Characters/Hero/Saves/Slot_1/savegame.das` + `.met`; `dao-save --summary`
  reports build 13263 / 1193 plots / 56 placeables / 57 creatures, `dao-saves`
  lists `Castle Couslande`, and `dao-area-view --load-save` applies 57/57
  creatures and renders.  Overwriting an existing slot from a loaded save uses
  the patch writer and rewrites `.met` with the typed name; after a
  from-scratch save the session keeps that file as its base.

### Pause button state art (mainmenu.gfx char38 `bu_escape_m`)

- `bu_escape_m` (char38) has one frame placing `RollOver_mc` (char31),
  `Down_mc` (char35) and `Disable_mc` (char37); `MainMenu.as` sets button
  labels and chains a rollover sound onto `onRollOverHitArea`.
- `dao_port/gfx.py` `_apply()` ignored color transforms on PlaceObject2
  "move" updates (a placement without HasCharacter merged matrix/ratio/name
  but kept the old `mult_alpha`/`add_alpha`).  `Placement.has_color` now
  records HasColorTransform and the merge applies the new color transform.
  This is what previously hid the RollOver animation (all frames looked
  identical at alpha 0.8).
- Extracted RollOver_mc char31 frame data (60 fps, 10 frames):
  frame 0 depth1 char30 alpha 0.80078125, depth3 char30 alpha 0.0; frames
  1..9 depth1 0.82421875, 0.84375, 0.8671875, 0.890625, 0.91015625,
  0.93359375, 0.95703125, 0.9765625, 1.0; depth3 0.109375, 0.22265625,
  0.33203125, 0.4453125, 0.5546875, 0.66796875, 0.77734375, 0.890625, 1.0.
  char30 -> sprite30 -> shape29 -> `MainMenu_I1C.dds` (294x57).  Normal/hover
  therefore differs only by the plaque alpha/duplicate layer, not the gold
  outline.
- `Down_mc` char35 frame0 empty, frame1 places char34 (sprite34 -> shape33 ->
  `MainMenu_I20.dds`, 294x57 gold outline) and char17 ButtonText_MC at alpha
  1.0.  `SharedLibrary.PushButton`/`Behaviour.PushButton` plays Down_mc
  forward on mouse down and backward on up; `MainMenu.ms_bCanShowPopup`
  guards Exit confirmation.
- `Disable_mc` char37 frame1 places char36 (sprite36 -> shape29) and text at
  alpha 0.5.
- `RollOver.as` handlers: `onRollOverHitArea` PlayForward, `onRollOutHitArea`
  PlayBackward (`MovieController` on RollOver_mc); `FocusItem.NavigateOn/Off`
  call those same handlers.  `MainMenu.as` PC path does not call
  `FocusManager.SetCurrentFocus`, so mouse rollover is per-button RollOver_mc
  state independent of FocusManager focus.  `MainMenu.HideContents` hides
  Menu_mc when pushing SaveLoad/Options/Community screens.
- Bake/runtime facts: `bake_pause_menu.py` removes char38 clips from
  `pause_chrome` and writes `pause_button_normal` (char30 shape29, 294x57)
  plus `pause_button_focus` (char34 shape33 Down overlay, 294x57) on straight
  RGBA.  `GameMenuState` carries `pause_hover` (separate from `pause_focus`),
  per-button `pause_rollover` progress (0..1, 9/60 s) and `pause_pressed` for
  Down; the renderer composes the normal plaque twice with the extracted
  alpha pair per frame, shows Down only while held, and keeps label color
  `#ceb874`.  `clear_pause_hover` resets hover/pressed/rollover on screens
  that hide the pause menu.

## Validation (fourth pass)

- `ctest --test-dir native/build --output-on-failure`: 44/44.
- `.venv/bin/pytest -q`: 477 passed / 17 skipped.
- Headless dummy-SDL software run at 1024x768 with `DAO_SIM_INPUT` window
  coordinates (`lmb@512/335`, etc.): hover at stage (512,292.1) selects Save
  (depth 51 over Load), click opens Save Game; row click at stage (253,103)
  selects New Save and a second click within 300 ms opens the name prompt
  defaulting to `Castle Cousland` (resolved ARE Name); popup Save click logs
  `cannot save yet without a loaded base save`, popup Cancel returns, Cancel
  button at stage (853,678) returns to Pause; keyboard Up/Down no longer wraps
  and Enter with no focus does nothing.  Capture frames confirmed pause
  (no initial highlight), Save Game and popup renders.

### Menu redraw cache, load relaunch and PushButton release (sixth playtest)

- Observed facts from the Python/Scaleform exports and the engine path:
  - `SaveLoad.as` `FinishScene` calls `MainMenu.ShowContents`; its Cancel
    button therefore returns to the pause screen.  The user-facing Escape
    path closes the whole menu stack (gameplay resumes); the next Escape
    reopens MainMenu at screen 1 with no focus.
  - `Behaviour.PushButton.as`: `onPressHitArea` -> `OnButtonDown()` calls
    `Down_mc.PlayForward()` and does not fire `OnButtonAction`; the action
    fires in `OnButtonUp(false)` on release (`ActionOnPress` false for the
    pause buttons), and `onRollOutHitArea`/`onDragOutHitArea` call
    `OnButtonUp(true)` (play backward, no action).  Activating on mouse-down
    skipped the visible `Down_mc` gold outline entirely.
- Diagnostic facts:
  - `VulkanBackend::texture_set` cached by `Texture*` only; the viewer
    allocated a new `Texture` per redraw.  Reused heap addresses returned
    descriptors for the previous screen (Pause vs SaveLoad flicker), and each
    redraw created a new 1920x1080 image + mip chain that stayed in the cache
    (unbounded VRAM growth / heartbeat frametime).  Fix: `Texture::revision`,
    `Texture::mipmaps`; persistent viewer canvas; slot revision/shape check +
    in-place re-upload; one host staging buffer; `dao-vulkan-tests` regression
    for revision and size change.
  - `dao-game` load-save relaunch reused the SDL window after the
    Vulkan-presented viewer destroyed its surface/swapchain.  Recreating the
    SDL_Renderer for the loading screen on that window crashed/died on the
    user's desktop (`dao-game: loading save ...` -> SIGSEGV).  Fix: fresh
    SDL window per viewer/loading pass, `run_viewer` receives `SDL_Window*&`
    and the main menu restores its renderer on the new pointer; loading hint
    area comes from the `.das`.  Verified 3 consecutive viewer passes with
    dummy software and Xvfb Vulkan.
- Validation (sixth pass): `ctest` 44/44 (including the new mutable-texture
  Vulkan test), `pytest` 478 passed / 17 skipped; headless `DAO_SIM_INPUT`
  confirmed Escape from LoadSelect logs `save/load screen cancelled` then
  `resumed`, next Escape logs `paused` with `redraw screen=1 focus=-1`, next
  Escape resumes; held mouse press on Resume renders the `Down_mc` gold
  outline and release opens Save Game.

### MangoHud crash, title Load state and per-character saves (seventh playtest)

- Coredump evidence (dao-game SIGSEGV, `si_code=SIGSEGV_MAPERR`, process run
  under `mangohud` on the user's desktop): main thread stack
  `SDL2 -> SDL3/libSDL -> libMangoHud_opengl.so -> eglGetProcAddress ->
  libMangoHud_opengl.so -> unknown` at the loading-screen
  `SDL_CreateRenderer` call; worker thread was in
  `dao::gff4::Reader::scalar` reading the save.  This is a MangoHud OpenGL
  hook crash triggered by SDL creating a renderer after the Vulkan viewer
  ran, not save corruption.  Menu/loading textures are CPU RGBA blits;
  software hints alone did not prevent the crash on the real desktop, and a
  persistent SDL renderer crashed inside SDL3 after sharing the Vulkan
  window; the final fix (ninth playtest) presents loading and returned-menu
  screens via the Vulkan overlay with no SDL renderer after Vulkan.
- `startmenu2.gfx` bakes `LoadGameButton` dimmed via `Disable_mc`
  (`only_under`) and `dimmed`; the runtime variant `title_enabled` is baked
  by removing those two profile entries, making the label the same gold as
  the other rows.  Runtime selects it when `discover_save_slots` is
  non-empty.
- Character attachment facts: saves live at
  `Characters/<character>/Saves/<slot>/savegame.das`; a new game is a new
  character, so no existing `Characters/<name>` folder may be reused
  (`Hero`, `Hero2`, ...).  In-game Load Game is per current character
  (`SaveSlotInfo::character_folder`); main-menu Load Game groups by
  character and orders newest group/saves first.
- Pause button hover: user observation/retail expectation is that the gold
  outlined plaque appears on hover/focus alone; the renderer now overlays
  `pause_button_focus` for hover, keyboard focus and pressed states, and
  keeps the RollOver alpha tween underneath.  Hovered Save Game render
  checked with vision.
- Validation (seventh pass): `ctest` 44/44, `pytest` 478 passed / 17
  skipped; `--shot` title with saves vs empty root (bright vs dimmed Load
  Game); `--character Hero2` new-game save path + folder isolation;
  in-game Load Game counts 0 for Hero3 and 1 for Hero2; repeated loads under
  `mangohud` Xvfb with `driver=software`.

### Exit Game crash and walk-first start (eighth/ninth playtest)

- Coredump evidence: the 13:30 core showed `main+13330` calling
  `SDL_CreateRenderer` on the return-to-menu path, again through
  `libSDL2-2.0 -> libSDL3 -> libMangoHud_opengl.so eglGetProcAddress`.  A
  first fix kept the startup SDL renderer alive across the Vulkan viewer,
  but the 13:51 core showed `SDL_RenderSetLogicalSize` (called by `main`
  after return) crashing inside `libSDL3` because sdl2-compat's renderer
  state was corrupted by Vulkan using the same SDL window.  Conclusion:
  after a Vulkan viewer has run on the window, SDL's renderer can neither
  be created nor reused.
- Final fix: `VulkanOverlay` in `dao-game.cpp` creates a Vulkan backend
  with a `WindowTarget` surface on the SDL window and presents the
  CPU-composed RGBA canvas as a textured quad (NDC mesh marked dynamic,
  `Blend::Alpha`, no depth test, no mips; letterboxed for menu/save,
  stretched full-window for loading screens).  Loading screens use it
  whenever the GPU viewer path is requested (fallback to the own SDL
  software renderer for software/dummy); after Exit Game the main menu uses
  it too and no SDL renderer is created.  The startup SDL renderer is
  destroyed before `run_viewer`; the software path still creates its own.
  Xvfb Vulkan verification captured the returned menu (1280x1024 root,
  640x480 window at 320,272) showing the full title art, logo and six rows
  with bright Load Game; repeated in-game loads worked.  Note the window
  position explains earlier cropped screenshots: the window was centered on
  the 1280x1024 virtual screen while the 640x480 root capture clipped it.
- Game start camera: `dao-game` passes `--walk` to the viewer (in the
  dry-run command and in-process argument list); `dao-area-view` retains
  `--fly`/`--walk` switches, and the game shell now always starts on foot
  in walk character mode.  The log line `camera mode: walk` confirms it.
- Validation (ninth pass): `ctest` 44/44, `pytest` 478 passed / 17 skipped;
  Xvfb Vulkan Exit Game -> full rendered main menu with Vulkan overlay;
  repeated in-game loads use `loading renderer=overlay
  driver=vulkan overlay`; dummy software path still uses SDL with
  `camera mode: walk`.
