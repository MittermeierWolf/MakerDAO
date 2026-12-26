# Phase 66 — Save serialization and restore for journal entries

## Engine save fields used

DAODecomp `Journal::WriteToSave` / `Journal::ReadFromSave` and the real
`AutoSave_1` layout (`GFF4` template `JRNL` under campaign field 16504):

- 16505 active journal entry list and 16506 completed entry list; each entry
  (`QEST` template) carries 16507 title tlkstring, 16508 text tlkstring, 16509
  parent plot string, 16510 resref string, 16512 area tag, 16523 completed byte,
  16524 group name, 16540 updated byte, 16541 offer id.
- 16510 story plot resref and 16511 story text tlkstring (in `JRNL`).
- 16521 unread codex names remain the `PLMR` string list already parsed.

## Implementation

- Added `SavedJournalEntry` and `SaveGame` fields (`journal_active`,
  `journal_completed`, `journal_story_plot`, `journal_story_text`,
  `journal_story_text_strref`) in Python and C++.
- `parse_save_bytes` now reads active/completed journal entries and story
  plot/text from real saves; canonical output adds `JOURNAL` lines (one per
  entry, ordered as stored) and a `STORY` line when present.  Empty journal
  state leaves existing canonical line ordering/counts unchanged.
- From-scratch saves (`build_save_bytes`) now include the campaign `JRNL`
  structure and template entries; the C++ template ordering follows the Python
  depth-first schema order so the cross-language FNV digest remains identical.
- Viewer save snapshot copies `PlotState::journal` into a from-scratch save
  (active/completed entries, story plot/text) and startup restores saved journal
  entries + unread codex names into `PlotState::journal` on `--load-save`.
- Tests: Python `test_journal_entries_round_trip_from_scratch` and C++
  `test_journal_entries_round_trip_from_scratch`; real-save comparison now
  reports 26,401 identical canonical lines (AutoSave 1,132; QuickSave 1,134;
  Hero Slot_1 11,166; Hero Slot_21 12,969) with byte-identical patch output.

## Limits kept explicit

- `patch_save_bytes` now resizes active/completed journal lists, story text
  and unread codex by appending GFF4 blocks (phase 69); unchanged models stay
  byte-identical. From-scratch unread codex values serialize since phase 70;
  destination/conversation/orphan/group lists are not modelled.
- Journal destination lists (16513), conversation records (16516), orphan list
  (16522), plot groups (16525), area display/Journal UI remain open; from-scratch
  unread codex serialization is done (phase 70).
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 496 passed / 17
  skipped, `compare_savegame.py` 4/4 saves 0 mismatches, script parity 253/253.
