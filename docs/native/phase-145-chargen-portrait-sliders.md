# Phase 145 — Portrait group sliders (framing, backdrop, expression)

## What changed

- Added `ChargenPortraitSettings` (public `ChargenMenu::portrait_settings()`) with
  shipped `portraits.gda` default-row values:
  pitch -7.5, yaw 23.5, distance 0.675, horizontal 0.007, vertical 0.038,
  background 1, expression 0.0.
- Appearance group 8 ("Portrait") now draws seven real sliders in the right panel
  (x=580 labels, x=710..880 track, x=896 numeric value; 34 px row pitch, hit rect
  700..960) and handles clicks as `ChargenHitType::AppearanceSlider`:
  - Look Up / Down   -30..30 step 1 (deg)
  - Turn Left / Right -45..45 step 1 (deg)
  - Camera Distance  0.5..0.72 step 0.005
  - Move Left / Right -0.036..0.036 step 0.004
  - Move Up / Down   -0.02..0.1 step 0.01
  - Background       1..20 integer
  - Expression       0..0.13333334 step 0.005
  Clicks map the track x to the value, snap to step, clamp, and bump revision.
- `viewer::render_head_portrait` gained `HeadPortraitOptions` (defaults = shipped
  neutral, so HUD portraits are unchanged): yaw/pitch deltas rotate the orbit
  camera, distance scales the camera distance, horizontal/vertical offsets shift
  the framing along camera right / world Z, and `background_enabled` fills the
  circular cut-out behind the head with a colour.
- `viewer::portrait_background_color(index)` provides a provisional 20-entry muted
  palette (index 1 = neutral grey 126,126,126 matching the baked placeholder disk;
  18 = slate blue/teal used in the shot verification).
- `dao-game` and `dao-chargen-shot` include the full portrait settings in the
  cached `race:gender:preset:...` key and pass `HeadPortraitOptions` to
  `render_head_portrait` (portrait updates only when a slider changes, no per-frame
  or hover render work). `dao-chargen-shot` now captures the Portrait slider group
  and a frame after changing Turn Left/Right and Background.
- New `appearance-portrait-sliders` test verifies defaults and clicks on pitch,
  yaw (both ends), distance, background (20/1), and expression, plus selection
  preservation.

## Verification

- Clean build; `ctest` 55/55 passed (chargen-menu subtests include the new slider
  test); `pytest` 526 passed / 20 skipped; `parity.py --only script_run` 253/253 PASS.
- Real-install `dao-chargen-shot` (~2.2 s):
  - `06_appearance_portrait_group.bmp`: all seven sliders visible with labels,
    tracks/thumbs, and numeric values, cleanly above the portrait circle; vision
    check confirmed no overlap.
  - `07_appearance_portrait_turned.bmp`: after Turn Left/Right and Background
    clicks printed `portrait settings: pitch=-7.50 yaw=13.00 distance=0.675
    h=0.007 v=0.038 bg=18 expr=0.000`; vision check confirmed the portrait angle
    changed and the circular backdrop became slate blue instead of grey, with
    slider values updated to 13 and 18.

## Facts (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`, facts only)

- `GUI::GUICharGen` builds 10 slider groups from TLK strrefs 0x5b7a3..0x5b7e6:
  Preset, Skin, Hair, Eyes, Nose, Mouth, Jaw / Cheeks, Neck / Ears, Portrait,
  Voice. Group 8 Portrait uses slider ids 50..57.
- `GUI::GUIPaperdoll::BuildSliderEntries` ranges/ids for the Portrait group:
  50 (Look Up/Down, -30..30), 51 (Turn Left/Right, -45..45), 52 (Camera Distance,
  0.5..0.72), 53 (Move Left/Right, -0.036..0.036), 54 (Move Up/Down, -0.02..0.1),
  56 (Background, 1..20 integer, backed by `portraitTint`), 57 (Expression,
  0..0.13333334 via `GetPortraitExpressionMax`). Slider getters/setters map onto
  `PortraitProperties` pitch/yaw/distance/verticalOffset/horizontalOffset/
  portraitTint/expressionTime.
- `portraits.gda` "Default" row (id 1) values: pitch -7.5, yaw 23.5,
  distance 0.675, verticalOffset 0.038, horizontalOffset 0.007, tint 1,
  expressionTime 0.0. NPC rows carry their own camera settings (e.g. Morrigan
  yaw 30, distance 0.60, tint 16).
- `GUIPaperdoll` also persists portrait pitch/yaw/distance/offsets/tint/expression
  into save fields `SavegamePlayerPortrait*` (not yet ported to our save model).

## Still open

- Background palette is provisional: the retail tint-index -> concrete colour
  mapping (portrait scene `Tint` attribute) was not extracted. Expression slider
  updates its value/UI but facial expressions are not animated yet.
- Portrait settings are not yet propagated into the in-game HUD portrait or saved
  player fields; only the creator preview updates.
- Non-Preset face/body morph sliders (Skin/Hair/Eyes/Nose/Mouth/Jaw/Neck), difficulty
  runtime state, and the fresh-save nested ability-list layout remain later work.
