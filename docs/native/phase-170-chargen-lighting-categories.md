# Phase 170 — Chargen lighting wrap, category ribbon and margin polish

## What changed

- **Retail-style studio lighting** in `render_paperdoll` (body + weapon preview):
  - Warm amber key on the viewer's right (model `-X`, camera-relative) with a
    slightly lower cool ambient.
  - Cool cyan/blue fill on the viewer's left (model `+X`) so the shadow side of
    the face/armor gets the retail blue-green wrap instead of flat grey.
  - Warm low bounce on boots/legs kept; overall ambient raised to
    `0.15/0.16/0.19` and key `1.22/0.90/0.58` so the full-body skirt, boots and
    face stay readable against the dark stone backdrop.
- **Appearance category list** closer to retail `SliderGroupList_mc`:
  - labels right-aligned at `x=549` against a thin vertical muted-gold divider
    at `x=567` spanning all ten rows;
  - selected row has a dark backing band, thin gold top/bottom rails and a
    small gold diamond cap at the divider;
  - unselected labels use dim gold, hovered/selected bright gold.
- **Bust framing / edge margins**:
  - Appearance bust widened to `head_height * 1.86` and shifted
    `head_center_z - head_height * 0.26` so both pauldrons stay inside the
    340x700 panel with visible margin while the face remains much larger than
    full-body;
  - Race/Gender full-body right-shift reduced `0.17 -> 0.15` frame widths to
    give the viewer-right arm/hand more breathing room against the right edge.
- No behavior/test changes to gameplay; existing click coords/tests unchanged.

## Verification

- `dao-chargen-shot` real-install screenshots inspected:
  - full-body Race/Gender: readable face/armor/boots, subtle warm-right/cool-left
    split, left column/plinth, floor contact shadow, both edges clear;
  - Appearance bust: both shoulders fully inside frame, clear warm right/cool
    left wrap on face/armor, face readable, no geometry/clipping; belt/forearms
    crop naturally at the bottom edge;
  - category crop: right-aligned labels, continuous vertical divider, selected
    'Hair' dark banner with thin gold rails and diamond cap; no overlap with
    text, divider, or slider arrows/track;
  - slider rows remain arrows/diamond/thin track/right label with no clipping.
- `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529 passed /
  20 skipped.
