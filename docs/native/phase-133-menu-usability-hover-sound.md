# Phase 133 — Save/Load, popup and pause menu hover, mouse and UI sounds

## Scope

Extend the Options-menu GPU-layered presentation and usability fixes to the
save/load screens, save-name and exit-confirmation popups, and the in-game Esc
pause menu:

- Main-menu **Load Game** now has full mouse support (it previously handled
  keyboard only), hover RollOver animation, click/double-click activation and
  UI sounds.
- In-game save/load hover and button rollovers are GPU quads over the cached
  straight-alpha overlay, so mouse motion does not recomposite or re-upload the
  full-resolution UI texture.
- Pause-menu RollOver animation is layered on the GPU: the cached overlay holds
  the scrim/chrome only; plaque alpha tween, gold focus plaque and the six
  labels are drawn as GPU quads every frame. Hover/keyboard focus changes no
  longer dirty the full overlay.
- Modal popups (`SaveName`, `ScriptPopup`, `ExitConfirm`) draw the GPU hover
  outline for the hovered button.
- GUI sounds: `glo_gui/gui_rollover` on hover/focus changes and
  `glo_gui/gui_button1` on activation/accept/cancel, issued through the viewer
  `cut_audio->play_ui_event` path (the same path as the title screen), covering
  pause navigation/click, Options navigation/click, save/load rows/buttons,
  save-name/ScriptPopup/ExitConfirm buttons, and main-menu Load Game.

## Implementation

- `native/tools/dao-game.cpp`
  - `Screen::SaveSelect` is now presented as GPU layers: full-window backdrop
    (0.30 multiply tint), pre-warmed stage-resolution overlay texture
    (`save_stage_texture`, re-rendered only on state change, no CPU hover), and
    per-frame hover button/row quads with `button_rollover`/`row_rollover`.
  - Added SDL mouse motion/click handling for `SaveSelect`: row hover and click
    selection, 300 ms double-click load, Load/Save primary button, Switch
    Character, Cancel (returns to main menu) and Delete (prints the existing
    "not wired yet" notice).
  - Keyboard list navigation resets hover state and plays rollover/click
    sounds; `Load Game` entry resets hover and click tracking.
  - Options mouse hover/picker/action/control clicks also play the GUI sounds.
- `native/src/ui/game_menu.cpp` / `native/include/dao/ui/game_menu.hpp`
  - `GameMenuRenderer::render(..., include_save_hover=false)` also skips CPU
    pause plaques/labels/focus (and keeps the login prompt); `include_save_hover`
    already gated Save/Load CPU hover and SaveName.
  - Added `pause_button_normal_image()`, `pause_button_focus_image()`,
    `render_pause_labels()` (stage-resolution transparent label layer),
    `pause_button_rect()` and `pause_roll_alphas()` so the host matches the CPU
    layout and `mainmenu.gfx` RollOver frame alpha tables exactly.
- `native/src/viewer/ui_wiring.{hpp,cpp}`, `native/tools/dao-area-view.cpp`
  - New persistent textures: pause button normal, pause button focus, pause
    label layer, plus the existing 1×1 white texture.
  - `ui_draw_overlay` draws:
    - pause: normal plaque twice per button using the RollOver frame alpha pair,
      gold focus plaque when hovered/focused/pressed, then the label layer;
    - save/load: hovered button art and row highlight from progress values;
    - save-name/ScriptPopup/ExitConfirm: 1.5 px gold outline per hovered button.
  - `ui_redraw_overlay` passes `include_save_hover=false`; pause hover/focus
    changes and RollOver progress no longer set `ui_dirty`.
  - `dao-area-view` prewarms `SaveMenuRenderer`, fills pause GPU textures and
    renders the pause label layer once at stage scale.
- `native/src/viewer/interactive_loop.hpp` / `menu_save_ops.cpp` /
  `interactive_context.hpp`
  - `play_menu_ui_sound` lambda wired to pause, Options, Save/Load, SaveName,
    popup and ExitConfirm hover/click/keyboard paths.
  - Pause/Options modal hover cleared on screen transitions
    (`clear_modal_hover()`).
- `native/src/ui/save_menu.cpp`
  - Hit-testing fixes for `save_layout` names; `button_at`/`hover_row_at`
    remain shared between CPU and GPU layers.
- `native/tests/save_menu_tests.cpp`
  - Tests for `reset_hover`, hover-row mapping, button hit-testing by mode and
    hover clearing on `populate_for_save`.

## Validation

- `cmake --build native/build` clean (only pre-existing unused `read_rows`
  warning in `dao-game.cpp`).
- `ctest --test-dir native/build --output-on-failure`: 53/53 passed.
- `.venv/bin/pytest -q`: 521 passed, 20 skipped.
- Main-menu Load Game under Xvfb with synthetic XTest pointer:
  hover row produced `gui_rollover`, click printed
  `dao-game: selected save -> antes do ratos` and `gui_button1`, hover Cancel
  produced `gui_rollover`, Cancel click printed `dao-game: Load Game cancelled`
  and returned to the title screen.
- Headless `dao-area-view` interactive runs: pause arrow navigation logs
  `glo_gui/gui_rollover`; Enter on Exit Game logs `gui_button1` and
  `menu: Exit Game confirmation`; Escape logs `menu: Exit Game cancelled`;
  Save screen navigation/cancel logs rollover/button sounds.
- Pause GPU-layer render checked from an Xvfb `--present` capture: six gold
  labels, plaques, frame and login prompt visible and aligned with no double
  text.
- Unchanged known gap: Delete Save remains unwired (`Delete Save: not wired yet`).

Validation after phase 132: clean build, `ctest 53/53`,
`pytest 521 passed / 20 skipped`.
