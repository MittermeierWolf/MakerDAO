# Phase 69 — Patch-save resizing for journal and unread codex

## Why appending works

GFF V4 structures hold 4-byte relative pointers (relative to the file's data
offset) for strings and list blocks. Existing structs never move, so a patch
writer can append new string/list blocks at the end of the file, rewrite the
pointer field in the existing struct, and keep all untouched bytes identical.
The format has no total-size header field. This was used for the campaign
journal `JRNL` (16505 active / 16506 completed QEST lists, 16510 story plot
string, 16511 story text tlkstring) and plot manager field 16521 (string list
of unread codex names).

## Implementation

- Python and C++ `patch_save_bytes` now append:
  - QEST entry strings and rebuilt template structs for active/completed
    journal lists, using the base save's existing QEST template layout;
  - story plot/text strings in the JRNL struct;
  - unread codex string list blocks in the plot manager.
- Writes are skipped when the journal/unread model equals the base save, so an
  unchanged model stays byte-identical.
- From-scratch save schema gained plot-manager field 16521 as a string list
  declaration so the patched fresh-save path can resize unread codex too; fresh
  save digest updated on both sides (1,856 bytes, FNV `0xD91FC22F8AF870B9`).
- Tests:
  - Python `test_patch_resizes_journal_and_unread_codex_on_fresh_save` and
    `test_real_save_patch_resizes_journal_and_unread_codex` (real AutoSave:
    append active quest, change story, replace unread list, idempotent second
    patch);
  - C++ `test_patch_resizes_journal_and_unread_codex_on_fresh_save` verifies the
    same resized fresh-save payload digest
    (`0x54E12DC38A8C2E0A`, 2,578 bytes) matches the Python oracle.

## Limits kept explicit

- Journal destination lists (16513), conversation records (16516), orphan list
  (16522), plot groups (16525) are now parsed, emitted, patched and canonical
  (phase 71); only the journal UI remains open.
- From-scratch save emission now serializes unread codex string lists too
  (phase 70), and destination/conversation/orphan/group lists are emitted
  since phase 71; only the journal UI remains open.
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 500 passed / 17
  skipped, `compare_savegame.py` 4/4 real saves 0 mismatches with byte-identical
  patches.
