# Phase 72 — In-game Journal UI (quest log, codex index, conversation history)

## Scaleform facts (`journal.gfx`)

`journal.gfx` resolves from `packages/core/patch/patch003.erf` (three layers
tie; the newest patch wins) and has a 1024x768 stage:

- Root frames: 51 Current Quests, 74 Completed Quests, 97 Conversation
  History; frame 28 adds the PRC/content list. All share the leather frame
  (sprite 557, frame 42..708), banner ribbon/crest (651 frame 6), header
  medallions 654/657, five nav icons in `NavIcons_mc` frame 20 (sprite 502 at
  173,117: sprites 501/496/487/477/467, local x = 0/42/84/125/169), close
  button 534 (897.45,60.5) and the parchment detail page 551 (521,78).
- Left list viewport: `ScrollingQuestList_mc` (448) at (93,176), mask shape
  300 (`-15.1,0..379.9,486`), scroll ornament 299 at x=469. The list page art
  `bgArt_journalL_75` (image 16, 269x249 scaled to 357x331) sits at
  (100,235); the leather interior uses the authoring background grey 204,
  which the leather border leaves transparent. Rows therefore start at the
  parchment top (235) and clip to 357x331, matching the eight-row visible list.
- Detail viewport: `QuestDescription`/`ConversationText_mc` at (547,144) with
  `bgArt_journalR_75` (image 15) scaled to the full page, divider 456 at
  y=130/654, scroll ornament 299 at x=547+346.
- Items: quest group header `QuestGroupButton` (backgrounds
  `journal_I5E`/`journal_I65` 369x42, `$TitleFont` 18 centred, ink #392612),
  quest row `bu_qentry_m` (37 px, highlight `journal_I7A`/`journal_ICA`
  366x24, ActiveStar 218 395x58), codex group `CodexGroupButton` (title
  left-aligned at +38, `Progress_text` right), codex grid 7 columns of 40x53
  page icons (`journal_IE8` available, `journal_IE8` dim disabled,
  `Highlight_mc` 246/245 frame 29 full-opacity selected glow), codex index
  number `$BodyFont` 18, conversation row `bu_centry_m` (32 px, label
  `$TitleFont` 14 ink). (Follow-up phase 73 measured the retail grid as 6
  columns of 48x57 cells; see `phase-73-journal-fidelity.md`.)
- Buttons: Current Quests `BU_Leather2L`/`BU_Leather2R` at (99,640) and
  (279,640); Codex `BU_leather1` wide at (99,631); labels `$TitleFont` 14
  gold #ceb874. Strings: Journal 373297, Current Quests 336164, Completed
  Quests 336165, Codex 336163, Conversation History 336167, Make Active
  299991, Mark All as Read 5000737 (all in `core_en-us.tlk`, fallbacks
  included).

## Art baking

`native/tools/bake_journal_menu.py <root> [out_dir]` renders the static
chrome from the movie timeline + the item/button/nav states into straight
RGBA `.rgba`/`.size` pairs (`journal_base`, close/button states, group
plaques, row strips, codex tiles, ActiveStar ornament, 5x3 nav icons) and a
`journal_base.png` preview. Bright parchment textures need the matte-cloud
heuristic disabled (same flag the save menu bake uses); phase 73 replaced the
flat grey backing with an aged-parchment composite from the shared atlas
(`phase-73-journal-fidelity.md`). `bake_menu.py --mode
start` runs it with the pause/save/loading bakes; outputs are not committed.

## Native implementation

- `dao::ui::JournalMenuState` holds five tab row lists (group headers +
  quest/codex/conversation entries), per-tab selection/scroll, description
  scroll, hover state and read/active actions. Groups collapse/expand;
  locked codex entries are skipped by keyboard selection; Current Quests
  defaults to the active quest (root 16510, restored into
  `JournalState::active_plot` on `--load-save` and written back from runtime
  snapshots).
- `dao::ui::JournalMenuRenderer` draws the 1024x768 interface with the same
  centred 1080p safe-area scale and FreeType faces as the pause/save menus
  (`nogard.ttf` title/body roles and `nogard_text.ttf` from the install,
  system serif/sans fallback). It parses/removes Scaleform markup and wraps
  descriptions in the page box. All row/button/close/tab/description hit
  tests live on the renderer; selection scrolls into view; wheel scrolls
  the list or the description when the cursor is over it.
- `viewer/journal_menu_ops` builds the model from `PlotState`/`PlotTable`,
  the loaded save's conversation records and the talk table:
  - quest entries keep their group (`group_name`, or `parent_plot`, else
    "Other", never an unresolved internal resref);
  - codex groups are the `PlotType` codex categories with localized TLK
    names; every codex plot definition is a tile with `found/total` progress,
    discovered flags resolved from plot words + runtime/unread codex, titles/
    descriptions from the talk table, and one global 1-based index sorted by
    resRef across categories (phase 73; phase 72 used title sorting and
    per-group numbering);
  - conversation rows are labeled by the first speaker and the right pane
    shows the full `Speaker: line` transcript (player replies use the
    character name; non-ASCII names render through the UTF-8 FontFace glyph
    atlas since phase 79, with an empty name falling back to "Player").
- Actions mutate both the runtime model and the UI state: Make Active writes
  `JournalState::active_plot`, Mark All Quests/Codex Read clears
  updated/unread, selecting an unlocked codex tile marks that entry read
  (so save snapshots' unread-codex list follows the UI).
- Viewer wiring: J in gameplay opens the journal (`GameMenuScreen::Journal`,
  gameplay paused + HUD hidden, same single overlay texture); Esc/J closes;
  Left/Right/A/D/Tab switch tabs; Up/Down/W/S move rows; Enter toggles a
  group or makes the selected current quest active; PageUp/PageDown scroll
  the list; mouse hover/click handles tabs, close, rows, bottom buttons and
  wheel. `GameMenuRenderer` delegates the Journal screen to the journal
  renderer; `ui_wiring` passes the journal state/renderer through redraw.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48 (new hermetic `journal-menu` test covers builder output, default
  active selection, collapsed-group/locked-codex navigation, all read/active
  actions on runtime+view and renderer hit geometry without art);
  `.venv/bin/pytest -q` 502 passed / 17 skipped.
- Headless `dao-area-view --load-save Hero/Slot_1 --interactive
  --offscreen ... --width 1920 --height 1080` with `DAO_SIM_INPUT`:
  - J opened on Current Quests with "The Final Battle" active row selected,
    gold ActiveStar ornaments, title/description and low-res fonts correct;
  - two Right presses reached Codex (tab icon glow, `Codex - Creatures`
    `33 / 41`, selected page icon glow, "Abomination" text); another Right
    reached Conversation History ("Loghain: ... / Player: Never mind. /
    Loghain: Of course.");
  - a simulated click at (728,809) on the Codex Mark All as Read button
    logged `menu: marked all codex entries as read`;
  - keyboard Up/Up/Enter logged `menu: make active lite_fite_grease`.
- `compare_savegame.py` remains 4 checked / 0 mismatches (no save reader or
  Python writer change; the C++ runtime snapshot now writes field 16510 from
  `JournalState::active_plot` when set).

## Known gaps / next

- PRC/Downloadable Content tab (chest icon) originally showed the chrome and
  placeholder only; **phase 75** fills it from the shipped content manifests;
  **phase 76** formats it to the retail `downloadble.jpeg` layout: the
  19-Addin "Active Content" list with compact rows/dark olive selection and
  the OfferDetails pane with 132x132 per-DLC thumbnail, red Enabled status,
  publisher/date dividers, Information body with hanging-indent bullets and
  dynamic scrollbar (`docs/native/phase-76-journal-content-layout.md`).
  Add Points/Buy Content and BioWare-points balance are intentionally omitted
  (retired store servers); OfferDetails store purchase/redemption/download
  flows remain unimplemented.
- Scroll ornaments were baked static poses (no moving thumb); **resolved in
  phase 74**: full-height scrollbar tracks/arrows/thumb are rendered from the
  journal.gfx Scrollbar/Slider sprites and the thumb follows list/description
  scrolling (`docs/native/phase-74-journal-scrollbar.md`).
- Title/codex description rich formatting (`<emp>`/`<desc>`/`<attrib>`/
  `<title>`/`<u>`/`<center>`) renders with synthetic bold/italic/underline/
  centering as of **phase 77** (`docs/native/phase-77-journal-rich-text.md`);
  name tokens resolve in **phase 78** (`docs/native/phase-78-journal-tokens.md`);
  codex unread category/tile highlights and updated/completed subplot bullets
  landed in **phase 80**
  (`docs/native/phase-80-journal-updated-markers.md`). (The retail DLC
  reference shows plain text, not underlined proper names.)
- Player names outside ASCII (for example Cyrillic) render directly since
  **phase 79** (`docs/native/phase-79-font-unicode.md`) via UTF-8 decoding and
  wider FontFace glyph ranges; only an empty name falls back to "Player".
  CJK codepoints are outside the selected ranges/game fonts and show `?`.
- Make Active dims/disables when the selected quest is already active
  (**resolved in phase 74**, also suppresses hover); double-click activation
  and journal filtering/sorting beyond the shipped group order are not
  implemented.
