# Phase 61 — Script arrays for tagged object lists and party lists

## Runtime changes

- Both `dao_port.script_vm` and the C++ `dao/content/script_vm` now carry a real
  array value kind (`TYPE_ARRAY = 0x40` internally; `ValueKind::array` in C++)
  instead of approximating arrays as their first element.
- `GetNearestObjectsByTag` (435) returns an array of `ObjectRef`s instead of a
  single object.  `GetPartyList` (504) returns an array with the hero followed by
  sorted followers (all `creature` refs).  `GetArraySize` (708) reports the
  element count for arrays and 0 for any other value.
- `readarray` (opcode `0x32`) now indexes the stored array by the popped index,
  returns the element for in-range indices, and returns integer 0 for
  out-of-range indices.  A non-array stack slot still answers index 0 with the
  slot value so shipped scalar-code paths keep working.
- Python and C++ `Value` equality/truthiness handle arrays consistently
  (`same_as` compares lengths and elements; empty array is false, non-empty true).

## Verification

- Python: `tests/test_script_vm.py` covers array results, `GetArraySize`,
  `readarray` index 0 / out-of-range index 1, and `GetPartyList` with a follower
  (`.venv/bin/pytest -q`: 492 passed, 17 skipped).
- C++: `native/tests/script_vm_tests.cpp::test_arrays_read_indices_and_party_list`
  runs the same handcrafted scripts (`ctest`: 47/47).
- Parity oracle/native: `python native/tools/compare_script_run.py <install>`:
  253/253 scripts matched, 0 mismatched, 0 errors.

## Limits kept explicit

- The object registry now retains repeated tags and `GetNearestObjectsByTag`
  sorts candidates by distance (phase 62,
  `docs/native/phase-62-script-nearest-and-team-arrays.md`); `GetTeam` returns an
  empty object array because team membership is not modelled yet.
