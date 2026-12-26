# Phase 70 — From-scratch unread codex string-list emission

## What changed

- The from-scratch save writers in Python and C++ now serialize scalar string
  lists (a `type 14` field with `FLAG_LIST`): count-prefixed block of 4-byte
  relative pointers to appended UTF-16 strings, matching what the real save
  reader already expects for plot-manager field 16521.
- `build_save_bytes` now populates plot-manager 16521 from
  `SaveGame.unread_codex` instead of leaving the field empty.
- Added assertions to the Python and C++ journal-round-trip tests that
  `unread_codex` survives `build_save_bytes` → `parse_save_bytes`.
- Existing fresh-save digest fixture has an empty unread list, so its length
  and FNV (`1856` / `0xD91FC22F8AF870B9`) are unchanged; a save with unread
  names grows by the string/list blocks.

## Limits kept explicit

- Journal destination lists (16513 PDST, nested string list), conversation
  records (16516 CONV/CLIN), orphan list (16522 QEST) and plot groups
  (16525 GROU) remain unmodelled (they are preserved untouched when patching,
  but not represented in the save model or canonical output).
- The journal UI remains open.
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 500 passed / 17
  skipped, `compare_savegame.py` 4/4 real saves 0 mismatches with byte-identical
  patches.
