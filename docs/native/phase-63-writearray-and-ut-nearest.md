# Phase 63 — `writearray` and distance-aware `UT_GetNearestObjectByTag`

## Runtime changes

- Implemented `writearray` (opcode `0x30`, type byte + array stack offset + element
  size) in both the Python oracle and C++ VM.  It pops the value and index, locates
  the stored array at the SP-relative slot and overwrites an in-range element; the
  shared array value is mutated in place (Python replaces the immutable tuple in
  the slot).  This closes the parsed-but-unimplemented opcode noted in phase 62.
- `UT_GetNearestObjectByTag` (360) now uses the source object argument, tag
  case-insensitively, honours `include_self`, and picks the nearest matching placed
  object by squared distance using the same positions as
  `GetNearestObjectsByTag`, instead of returning the first dict match.

## Verification

- Python `tests/test_script_vm.py::test_writearray_and_ut_nearest_distance` covers
  writing an object element through `writearray` then reading it back and the
  single nearest `UT_GetNearestObjectByTag` choice across two same-tag objects
  (`493 -> 494` passed, 17 skipped).
- Native `native/tests/script_vm_tests.cpp::test_writearray_and_ut_nearest_distance`
  runs the same bytecode; `ctest` 47/47.
- `native/tools/compare_script_run.py <install>`: 253/253 matched, 0 mismatched,
  0 errors.
- Human Noble area-load smoke still reports event 38 `retn` with one conversation.

## Remaining limits

- `writearray` ignores element width other than 4 bytes (all script values are
  word-sized in this VM) and does not resize an array on out-of-range writes.
- Team membership (`GetTeam` empty array), living/perceived nearest filters, and
  journal/codex side effects remain open.
