# Phase 80 — journal.gfx unread codex and subplot state facts

Source: `journal.gfx`, resolved from `packages/core/patch/patch003.erf`
(size 155,370, SHA-256
`db25f153d02e2acc22ca1399620e56092642be77de3e6881900f1d75d828b874`,
same movie hash recorded in phase 73). The decoded tags and ActionScript
constants were inspected with read-only Python probes over the resolved
payload (zlib-decompressed CFX body, tag 59 class records):
`PYTHONPATH=src .venv/bin/python` plus `dao_port.gfx.parse_movie`.

## Codex group and entry highlight art

- `CodexGroupButton` (export 119) has one frame with children
  `RollOver_mc`, `Highlight_mc` (117) and `Down_mc` (118).
  `Highlight_mc` frame 1 contains image `journal_I65.dds` (369x42, opaque
  gold-filled banner; sampled center RGBA `(219,204,123,255)`), frame 0 is
  empty. Normal background `journal_I5E.dds` (369x42) has a transparent dark
  interior (center RGBA `(51,41,0,49)`) and only the bevel, while
  `journal_I69.dds` is the pressed/inset state. The class strings include
  `Journal.PlotGroups`, `.Updated`, `Highlight`, `UnHighlight`,
  `UpdateHighlight`, and the shared `Highlightable` behaviour; unread/updated
  children therefore turn the header gold.
- `CodexEntry` (export 250) children:
  - depth 1 `Disable_mc` (240), `CodexEntry_disable` frame 0 =
    page `journal_IEB.dds` 40x53 + `CodexIndex` textfield, frame 1 = page
    background only (locked state).
  - depth 6 `RollOver_mc` (242): frame 1 shape 241, solid `(51,51,51,255)`
    interior rectangle.
  - depth 8 `Highlight_mc` (246): frame 1 sprite 245 (60 frames) with
    shape 244 placed at (-4,-3), bitmap `journal_IF3.dds` 52x65, shape
    bounds (-2,-3..50,62) px -> image at (-6,-6) relative to the page.
    Sprite 245 frame alpha is a linear triangle: frame 0 = 0,
    frame 29 = 1.0, frame 59 = 0 (e.g. frame 1 = 0.03515625).
  - depth 10 `Down_mc` (249): frame 0 child shape 248 placed at (-8,-6),
    bounds (0,-2..57.9,69.95) px, bitmap `journal_IF7.dds` 57x72 (corner
    brackets with transparent centre); image origin is (-8,-8) relative to
    the page.
- `ColorDefines` / `CodexEntry` class strings include `.Updated`,
  `UpdateHighlight`, `Highlight`, `UnHighlight`,
  `Journal.MarkCodexAsRead`, `Journal.CodexUpdated`; selection marks the
  entry read and clears the highlight.

## QuestDescription subplot layouts and colours

- `QuestDescription` (457) uses `QuestDescriptionContainer`, which adds
  `ParentPlot` (322), `ChildPlot` (320), `GrandchildPlot` (318) and
  `HorizontalRule` children. Class strings: `AddParentPlot`,
  `AddChildPlot`, `AddGrandchildPlot`, `AddSubplotDescriptions`,
  `a_sDescription`, `a_bUpdated`, `a_bCompleted`,
  `a_bShowCompletedAsGrey` / `a_bShowCompletedTextAsGrey`.
- `ParentPlot` frame 0: only `TextField` (321) at (2,2); DefineEditText
  bounds (-2,-2..349,18.8) px, font height 280 twips (14 pt), left margin
  0. No bullet.
- `ChildPlot` frame 0: `Bullet_mc`/`CheckBox` (316) at (0,-7) and
  `TextField` (319) at (2.1,2); bounds (-2,-2..345,36.6) px, font height
  260 twips (13 pt), layout LeftMargin 800 twips (40 px).
- `GrandchildPlot` frame 0: `CheckBox` at (30,-7), `TextField` (317) at
  (2.05,2); bounds (-2,-2..342,36.6) px, font height 240 twips (12 pt),
  LeftMargin 1400 twips (70 px).
- `CheckBox` (316) frame 0 holds three overlapping bullet sprites:
  `UpdatedBullet_mc` (309) -> shape 308 bounds 59x55, bitmap
  `inventory_I1C5.dds` (59x54, gold/dark crest with halo);
  `CompletedBullet_mc` (312) -> shape 311 bounds 53x55, bitmap
  `journal_I136.dds` (53x53, gold checkmark);
  `ActiveBullet_mc` (315) -> shape 314 bounds 59x55, bitmap
  `inventory_I1C3.dds` (59x54, winged/leaf crest).
  The QuestDescription class chooses the bullet and text colour from
  `a_bUpdated`/`a_bCompleted` via `ColorDefines.JOURNAL_TEXT_UPDATED` and
  `ColorDefines.JOURNAL_TEXT_COMPLETE`.
- `ColorDefines` class constants decoded from the tag-59 AVM1 int pushes
  (`0x96` Push, format 7 int32 little-endian):
  - `TEXT_DEFAULT_LIGHT` = `#ceb874`
  - `ITEM_TEXT_RED_ON_LIGHT` = `#990000`
  - `ITEM_TEXT_RED_ON_DARK` = `#cc0000`
  - `ITEM_TEXT_GREEN_ON_LIGHT` = `#229900`
  - `ITEM_TEXT_GREEN_ON_DARK` = `#55ff22`
  - `ITEM_TEXT_GREY` = `#999999`
  - `ITEM_TEXT_GIFT` = `#ff62ff`
  - `FAILED_REQUIREMENT_TEXT_RED_ON_LIGHT` = `#990000`
  - `FAILED_REQUIREMENT_TEXT_RED_ON_DARK` = `#bb0000`
  - `TACTICS_TEXT_BEIGE` = `#e0d491`
  - `TACTICS_TEXT_HOSTILE` = `#bb0000`
  - `JOURNAL_TEXT_UPDATED` = `#702e01`
  - `JOURNAL_TEXT_COMPLETE` = `#454545`
  - `PRC_REQUIREMENTS_NOT_MET` = `#cc0000`
- `js/Scope` note: `AddSubplotDescriptions` is invoked with the selected
  entry's resref and follows the plot parent links recursively; completed
  quest lists pass the completed grey flag, while the selected quest's own
  `ParentPlot` paragraph stays normal ink.

## Renderer cross-check

Headless 1920x1080 captures (scratch saves under gitignored
`native/build/scratch/`) confirmed the unread codex gold banner/glow and the
three subplot bullet states. No game install files are modified; the bake
script only reads the resolved resources and writes
`native/build/menu/journal_*.{rgba,size}`.
