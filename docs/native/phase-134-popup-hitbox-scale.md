# Phase 134 — Save-name popup hover box / mouse hitbox alignment

## Symptom

In the in-game Save Name prompt the gold hover outline for Save and Cancel was
drawn as a white rectangle shifted downward (both buttons missed mouse clicks
near the top of their visible plaques).

## Root cause

`GameMenuRenderer::popup_button_at` and `popup_button_rect` wrapped the popup
message with `wrap_text(..., kPopupTextWidth)` using **434 unscaled pixels**,
while the CPU popup renderer (`render`/`draw_popup`) uses
`ps(kPopupTextWidth)` (434 × render scale). At 4K (`scale = 2`) the scaled
button font made `"Please name this saved game."` exceed 434 px, so the input
hit-test/outline thought the message wrapped to two lines and calculated a
lower `button_y` than the one rendered on screen. The same mismatch existed in
`popup_button_rect` used by the GPU hover outline.

The GPU outline also rendered white instead of gold because textured backend
draws replace `DrawItem.colour.rgb` with `texel.rgb * tint`; the outline quad
kept `tint = white` and only set `colour = gold`.

## Fix

- `native/src/ui/game_menu.cpp`: `popup_button_at` and `popup_button_rect` now
  wrap with the current `font_scale` (`lround(kPopupTextWidth * scale)`),
  matching the CPU popup renderer line for line and therefore sharing the exact
  button rectangle.
- `native/src/viewer/ui_wiring.cpp`: `push_quad` carries the requested RGB in
  `DrawItem.tint` (and uses white `colour.rgb`, keeping `colour.a` as the
  opacity), so the gold modal outline is gold and textured hover quads keep
  their existing colour.

## Validation

- Headless interactive viewer at 3840x2160 (`scale = 2`), Save Name prompt
  opened via `DAO_SIM_INPUT`:
  - click near the top of Cancel (`lmb@2157/1165`) logged
    `menu-debug: click event=(2157,1165) stage=(630.5,426.5) screen=3` and
    `menu: save name cancelled`;
  - click near the top of Save (`lmb@1683/1165`) logged
    `menu: saving 'Haven Chantry' ...` and `menu: saving finished`.
- `cmake --build native/build`, `ctest 53/53`, `.venv/bin/pytest -q`
  `521 passed, 20 skipped`.
