# Phase 81 — BookBack journal chrome, exact blood timeline, DLC offer startup

Objective: keep the journal at 1:1 fidelity with the original. This fixes the
two remaining reference differences: the right/top-right/bottom book frame and
page blood splatters, plus the original new-game DLC offer (Stone Prisoner /
Sulcher's Pass) journal entry.

## BookBack chrome and exact page composition

- `journal_base` is now composed from two shipped Scaleform scenes instead of
  approximated paper/blood crops:
  1. `bookback.gfx` frame 25 supplies the full open-book background
     (`BookBack_I3.dds`, 1024x768): leather cover, gold corner ornaments,
     right/top/bottom page framing, central gutter and aged parchment pages.
  2. `journal.gfx` frame 28 supplies its original static layers at their
     timeline placements: blood sprite 548 (final frame 156 of its 157-frame
     reveal), `journalR`/`journalL` multiply-blended watermarks, top/bottom
     `printy` dividers, the left leather frame (557), header ribbon/footer
     crest (651, frame 6) and header medallions (654/657).
- The old manual `paperspice`/`paperfold` fills and atlas blood-crop
  approximations were removed; they drifted the splatters and dropped the
  right page cover frame. The blood splatters now come from the real animation
  data on both pages, and the right/top-right/bottom gold corners and deckled
  page edges come from the real BookBack asset.
- `dao_port.gfx._draw_display` now propagates a parent placement's blend mode
  to child shapes (so the multiply watermarks/dividers/blood apply to the
  bookback paper), defers bitmap-fill blending to the mask composite for
  clipped shapes, and renders clip groups over a copy of the destination so
  multiply children are not multiplied against transparent intermediates.

## DLC offer startup / Stone Prisoner active quest

- `seed_dlc_offer_startup` runs at plot setup before the area starter. When the
  Stone Prisoner offer graph is present it sets `shl000pt_main`'s
  `SHL_INSTALLED` flag (8) with `call_script=false`; the plot table then adds
  the active quest with title strref 402878 "Sulcher's Pass", description
  strref 404370 ("Travel to Sulcher's Pass..."), parent group
  `gwb_plot_group` (localized 395092 "Premium Content") and updated=true.
- `JournalState::apply_flag` (Python oracle and C++ runtime) now reproduces
  `Journal::UpdateEntry`'s first-added auto-selection: when a new active quest
  is added while `active_plot` is empty, that quest becomes active. A fresh
  campaign therefore opens with Sulcher's Pass selected under Premium Content,
  matching the real new-game AutoSave ordering (shl first, Father's Task
  second; active plot field 16510 = `shl000pt_main`).
- Installs without the offer resource leave no entry; loading a save that
  already has the entry in active/completed is idempotent. Protected V2.2
  Addins payloads are still never decrypted; only the V2.0 Offers plot
  resources and public TLK strings are read.

## Tests and verification

- Unit tests: C++ `journal-menu` covers seeding/idempotence/empty-table
  no-op; Python `test_plot_table.py` covers the matching oracle method and
  first-added auto-activation.
- `cmake --build native/build -j 8` clean; ctest 48/48; pytest 505 passed / 17
  skipped; ruff clean.
- Headless 1920x1080 render verified the open-book frame with top-right/right/
  bottom leather/gold details, the exact two-page blood layout, and Current
  Quests showing `Premium Content` -> `Sulcher's Pass` selected/active with
  its right-pane title and description. The real original `AutoSave_1` save
  was read back to confirm active entry/title/text/group, active-plot field
  and flag 8 before implementing.

Remaining journal scope: Content tab store/purchase/redemption/download flow
(server-dependent, retired); protected V2.2 DLC codex text stays placeholder.
