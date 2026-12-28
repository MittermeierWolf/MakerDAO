# Phase 102 — Options menu GUI

The Options screen is now wired in both entry points that expose an **Options**
button: the in-game Esc pause menu and the title/main menu.  The layout uses
DAO's own `optionsmenu.gfx` art and element geometry rather than a rebuilt
lookalike.

## Source of truth extracted from the install

- `optionsmenu.gfx` (winning container `packages/core/patch/patch003.erf`),
  stage 1024×768, 60 frames.
- Tab scenes: Game frame 9, Controls 19, Audio 29, Video 39, Online 49.
- Root tab row `OptionTabsGroup_mc` at (39, 63), 5 tabs of width 199:
  `{40, 230, 420, 610, 800}`.
- Bottom actions: `RestoreDefaults_mc` at (558.5, 628.5) 358×46; `OK_mc` at
  (488.5, 705.5) 257×46 and `Cancel_mc` at (728.5, 705.5) 257×46.
- Per-tab control geometry composed from the ActionScript-named clips
  (`OptDifficulty_mc` etc.); hit boxes follow the 355×33 picker boxes, the
  285 px sliders with ± arrows, checkbox rows, and the 371×395 key-bindings
  viewport at (550, 195) with its scrollbar at x=931.
- Control lists and dynamic asset names come from the GFX tree: 11 Game,
  5 Controls, 7 Audio, 8 Video, 6 Online controls.
- Option names/defaults follow binary-derived `CClientOptions` facts:
  `[GameOptions] [OnlineOptions] [ControlOptions] [AudioOptions] [VideoOptions]`
  in `DragonAge.ini`; `Settings/DragonAge.ini` under the portable documents
  root.  Defaults: Normal difficulty, explored-area plot helpers, gore/autosave/
  loot shimmer on, ambient subtitles, party/hostile damage numbers +
  special-move floaties + tutorials on, mouse sensitivity 1.0, zoom
  sensitivity 2.0, volumes 10.0, full-screen on, 1920×1080, gamma 0.50,
  texture Medium, graphics Very High, AA Off, framebuffer effects on, online
  telemetry/screenshots/notification/profile upload on.
- Controls actions and default keys come from `Input::RegisterActions` /
  `SetDefaultKeyBindings` + `InputWord::ToDisplayText`, localized through
  `core_en-us.tlk` (group strings 376842–376847, action strings 373290–383016).
- `Localization.as` supplied the tab/button/option LabelString refs
  (`LOC_OPTIONS=169423`, `LOC_OK=325483`, `LOC_CANCEL=325484`, etc.).

## Implementation

- `native/include/dao/ui/options_menu.hpp` + `native/src/ui/options_menu.cpp`
  - `OptionsSettings`: plain value type mirroring the five INI groups; load/save
    to `<documents>/Settings/DragonAge.ini`.
  - `OptionsMenuState`: working snapshot vs. initial snapshot, hover/drag/picker
    state, primary/secondary key bindings, per-tab restore, Cancel revert, key
    remap state.
  - `OptionsMenuRenderer`: straight-alpha 1024×768 baked per-tab bases drawn on
    the same centred 1080p-safe-area transform as save/journal/pause; the main
    menu stretches the title backdrop behind a 20% black scrim, the in-game
    screen outputs a transparent overlay so the paused scene stays visible.
    Dynamic widgets drawn per state: checkbox ticks (`options_checkmark`),
    dropdown values and open picker rows (`options_picker_row`), slider values,
    slider thumbs, key-binding row/header art, remapped key buttons, scrollbar
    thumb, hover outlines and picker/arrow hit testing.
- `native/tools/bake_options_menu.py` bakes the five tab bases and widgets from
  `optionsmenu.gfx`; `bake_menu.py --mode start` calls it.  Section-header
  labels are rendered in the original dark ink on the pale gold bars (the GFX
  template fill is the body gold; the bake tool now accepts per-label colours).
- `GameMenuState`/`GameMenuRenderer` gained `GameMenuScreen::Options` and the
  shared Options renderer; `menu_save_ops.cpp` opens Options from pause button
  index 3 (resume/save/load/options/profile/exit).
- `interactive_loop.hpp` handles Options mouse move/down/up/wheel, tab clicks,
  picker open/choose/close, toggle clicks, slider drag/arrows, checkbox tied
  disables (SFX/music/dialogue volume when disabled, gamma when windowed,
  screenshot notification when screenshots off), key-binding capture, keyboard
  tab switching and Escape/Cancel; OK saves settings and returns to Pause.
- `dao-game.cpp` opens the same screen from the main menu **Options** button,
  renders it on the 1920×1080 overlay path, handles mouse/keyboard and returns
  to the main menu on OK/Cancel.
- `native/tests/options_menu_tests.cpp` covers defaults, key-binding table,
  toggle/picker/slider/restore/cancel, tied disables, INI round-trip, hit
  geometry, picker rows and key-binding hits.

## Verified

- `cmake --build native/build --target dao_core dao-game dao-area-view -j8`
  builds cleanly (warnings fixed).
- `ctest --test-dir native/build`: 51/51 passed, including `options-menu`.
- `.venv/bin/pytest -q`: 513 passed, 17 skipped.
- Rendered C++ previews of all five tabs show correct labels/default values/
  ticks; Game/Controls/Video/Online reviewed visually (dark ink section
  headers, default dropdown values, checkmarks, 50 key-binding rows with
  scrolling).  Outputs are scratch-only under `native/build/scratch/`.

## Known limits / follow-ups

- Video/audio selection values and key bindings are persisted in memory/save
  file; applying resolution/full-screen is implemented in phase 104; applying
  vsync/AA/audio volume to the renderer/audio mixer and a dedicated
  `KeyBindings.ini` file are later wiring.  Subtitle level is applied live in
  the viewer.
- Online tab has no network service in the port; checkbox states are stored.
- Special-key display names captured during remapping use SDL key names and the
  engine modifier prefix order; exact parity of every extended scancode text
  against `g_keyboardKeyTexts` is not yet exhaustively checked.
- Slider thumb art is the original dark GFX thumb and remains low-contrast on
  the black panel; new games/options on the main menu use the same shared
  renderer.
