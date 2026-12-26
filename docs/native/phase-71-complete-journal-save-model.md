# Phase 71 — Complete journal save model: destinations, conversations, orphans, plot groups

## Save structures observed and parsed

From the retail `AutoSave_1` / `QuickSave_1` / `Hero` saves under campaign JRNL
(16504):

- 16513 destination list, `PDST` entries: 16514 tag string, 16515 plot GUID
  string list (`FLAG_LIST | type 14`).
- 16516 conversation list, `CONV` entries: 16517 nested `CLIN` struct list;
  each line has 16518 first uint32, 16519 second uint32, 16520 flag byte.
- 16522 orphan list: same `QEST` entry layout as active/completed journal
  entries.
- 16525 plot group list, `GROU` entries: 16526 name string, 16527/16528 byte
  flags, 16529 uint16 group type.

## Implementation

- Python and C++ models gained `SavedJournalDestination`,
  `SavedConversationLine` / `SavedConversation`, `SavedPlotGroup`, and
  `SaveGame` fields `journal_destinations`, `journal_conversations`,
  `journal_orphans`, `plot_groups`.
- Parsers read all four lists; canonical output adds deterministic
  `DEST`, `CONV`, `ORPHAN`, `GROUP` lines (2,148 new canonical lines across the
  four sampled retail saves; total 27,128 matched Python/C++ lines).
- From-scratch save templates now define PDST destination, CONV/CLIN
  conversation and GROU plot-group schemas plus the orphan field 16522; the
  writer emits all four lists. Fresh-save digest with empty lists is now
  2,104 bytes / FNV `0xE2280D5346D06E91`; the new list fixture is 2,462 bytes /
  FNV `0x4C832700BB1E3068`.
- `patch_save_bytes` appends/resizes destination string-list blocks, nested
  CONV→CLIN struct-list blocks, orphan QEST blocks and GROU blocks using the
  base save's existing templates; unchanged models still round-trip
  byte-identically. The fresh resized-payload test digest is 3,126 bytes / FNV
  `0xE9EE09F870D64222` in both Python and C++.
- Viewer plumbing: `--load-save` restores destinations and plot-group names into
  `JournalState`; save snapshots now sync live journal active/completed/story,
  destinations and unread codex for **both** from-scratch and loaded saves
  (preserving loaded casing/order when entries are unchanged), so runtime
  `SetPlotFlag` journal changes are persistable into patched retail saves.
- Tests: Python fresh list round-trip, fresh patch resize with all lists, real
  AutoSave patch resize with all lists; C++ matching fresh digests and patched
  digest; `compare_savegame.py` identity + canonical match on all 4 sampled
  saves.

## What remains on this part of the project

- The journal UI was subsequently implemented in
  `docs/native/phase-72-journal-ui.md`; the save model, from-scratch emission,
  retail parsing and patch resizing here are complete for
  active/completed/orphan entries, story text, destinations, conversations,
  plot groups and unread codex.
- Plot groups' runtime production by `SetPlotFlag` (beyond destination assist
  links) and conversation/orphan record generation are not exercised by the
  current script samples; when produced they now have model and save support.
- Validated: clean build, `ctest` 47/47, `.venv/bin/pytest -q` 501 passed / 17
  skipped, `compare_savegame.py` 4/4 saves 0 mismatches with byte-identical
  patches.
