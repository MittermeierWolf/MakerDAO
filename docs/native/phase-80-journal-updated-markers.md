# Phase 80 — Codex unread highlights and quest subplot status bullets

Objective: keep the journal at 1:1 fidelity with the original. The original
marks unread codex content and updated/completed quest subplots with the
journal.gfx highlight art and colours, not generic text or glow substitutes.

## Codex unread state

- Codex category banners use the gold `journal_I65.dds` highlight
  (`journal_group_hover`) whenever any child entry is still unread/updated;
  selecting or hovering a banner continues to use the same highlight. Quest
  group banners follow the same rule when a child quest is updated.
- A codex tile that is discovered and still `updated`/`unread` draws the
  original `CodexEntry.Highlight_mc` glow (`journal_IF3.dds`, 52x65) at
  (-6,-6) around the 40x53 page. Its 60-frame alpha triangle is reproduced
  from the UI clock (`time_seconds`, 30 fps: frame 0→29 fades to full,
  30→59 fades out).
- The selected codex tile draws the original `CodexEntry.Down_mc` corner
  brackets (`journal_IF7.dds`, 57x72) at (-8,-8); selection no longer reuses
  the unread glow, and hover no longer applies a fake selected glow.
- Reading an entry (`journal_mark_selected_codex_read`) clears
  `updated`/`unread`; the tile glow and an empty category banner stop
  highlighting on the next frame.
- `JournalMenuState::time_seconds` is updated from `ui_time_seconds` by both
  the UI redraw and the interactive event loop so the glow pulses.

## Quest right-pane subplot bullets

`JournalListRow` now carries `parent_plot`. For Current/Completed Quests the
right pane builds a `ParentPlot`/`ChildPlot`/`GrandchildPlot` layout instead of
one flat paragraph:

- The selected quest's own description is the parent paragraph (body 14 pt,
  normal ink, no bullet).
- Direct children (`parent_plot == selected.resref`) use the 13 pt body face,
  text indented 40 px and a bullet at x=0; grandchildren use the 12 pt face,
  text indented 70 px and a bullet at x=30. Bullets are drawn at y=-7 using
  the original 59x54/53x53 textures.
- Bullet state and text colour:
  - active: `ActiveBullet` (`inventory_I1C3.dds`), `#392612` ink;
  - updated: `UpdatedBullet` (`inventory_I1C5.dds`), `#702e01`
    (`ColorDefines.JOURNAL_TEXT_UPDATED`);
  - completed: `CompletedBullet` (`journal_I136.dds`), `#454545`
    (`ColorDefines.JOURNAL_TEXT_COMPLETE`).
- Subplot rows reserve 55 px (matching the template symbol bounds) with 4 px
  spacing; long descriptions wrap inside the remaining pane width. The
  description scrollbar and scroll clamping use the composed block height.

## Art additions

`native/tools/bake_journal_menu.py` now emits:

- `journal_codex_entry_glow` (52x65, `journal_IF3.dds`)
- `journal_codex_entry_brackets` (57x72, `journal_IF7.dds`)
- `journal_quest_bullet_updated` (59x54, `inventory_I1C5.dds`)
- `journal_quest_bullet_completed` (53x53, `journal_I136.dds`)
- `journal_quest_bullet_active` (59x54, `inventory_I1C3.dds`)

The old `journal_codex_entry_selected` glow asset was replaced because it was
the unread highlight, not the selected state.

## Tests and verification

- `journal-menu` test asserts the builder propagates `parent_plot` for quest
  entries; the earlier unread/mark-read tests continue to cover state clearing.
- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`:
  48/48; `.venv/bin/pytest -q`: 504 passed, 17 skipped; `ruff check .` clean.
- Headless renders verified:
  - Codex: a scratch save with two Culture codex entries made the
    `Culture and History` banner gold with `3/69`, tile 93 selected with
    corner brackets and tile 94 with the gold unread glow.
  - Current Quests: a scratch save with a child and grandchild showed the
    gold updated bullet with rust `#702e01` text and the active bullet on the
    indented grandchild.
  - Completed Quests: the synthetic completed child showed the gold checkmark
    with grey `#454545` text.

Remaining journal follow-up: DLC offer startup / Stone Prisoner active quest
was completed in phase 81; only the retired-server Content-tab store flow
stays out of scope.
