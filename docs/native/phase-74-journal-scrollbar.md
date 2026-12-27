# Phase 74 — Journal scrollbars and disabled Make Active

## What changed

- **Moving, full-height journal scrollbars.** `bake_journal_menu.py` no
  longer bakes the 26x98 default `Scrollbar` cluster into `journal_base`; it
  renders the Scrollbar component's pieces separately from `journal.gfx`
  (`journal_scroll_arrow_up` sprite 267, `journal_scroll_arrow_down` sprite
  298, `journal_scroll_thumb` sprite 285, `journal_scroll_shaft` sprite 273).
  `JournalMenuRenderer` stretches the shaft across the 486 px list/reading
  viewport and moves the diamond thumb by `scroll / max_scroll`, matching the
  original `journal_codex.jpeg` scrollbar (full track, arrows top/bottom,
  diamond thumb near the top at scroll 0). Both the left list (origin
  469,176) and reading page (origin 893,144) are driven independently from the
  list scroll and description scroll state.
- **Disabled Make Active state.** When the selected Current Quests row is
  already the active quest (or is not a quest entry), Make Active no longer
  hovers and renders disabled (button at 0.72 opacity with dimmed label);
  Mark All as Read likewise suppresses hover when nothing is updated. Any
  selected non-active quest row still enables the button.
- **Warning cleanup in touched code.** Removed shadowing names in
  `journal_menu.cpp` (`reset_navigation`, scrollbar draw lambda, hover compare)
  and the unused `parse_u32`/shadowed `line` in `session_state.cpp`.

## Validation

- `cmake --build native/build -j 8` clean, `ctest --test-dir native/build`
  48/48, `.venv/bin/pytest -q` 504 passed / 17 skipped, ruff clean on the
  baker, `git diff --check` clean.
- Headless loaded save (`saves/Characters/Hero/Saves/Slot_1`, 1920x1080):
  - Codex top: full-height gold track + arrows on both left list and right
    page, diamond thumbs near the top;
  - after 45 Down presses: left-list thumb moved to the bottom of the track
    while the right-pane scrollbar stayed at the top of its own content;
  - Current Quests with Father's Task active: Make Active renders dimmed /
    non-hovering while Mark All as Read stays bright.
- `journal_base.png` preview now contains only static chrome (paper, leather,
  dividers, medallions, ribbon); screenshots show dynamic scrollbars.

## Remaining journal follow-ups

- Double-click activation/filter-sorting remain open (rich markup emphasis
  landed in phase 77, name tokens in phase 78, UTF-8/wide FontFace glyphs in
  phase 79, codex unread highlights and updated/completed subplot bullets in
  phase 80, bookback.gfx chrome/blood timeline and DLC offer startup in phase
  81; the retail DLC screenshot has no underlined links).
- Content tab is done as the retail Active Content list + OfferDetails
  thumbnail/details layout in phase 76 (`phase-76-journal-content-layout.md`);
  store purchase/download/refresh and Add Points/Buy Content flow remain out
  of current scope.
