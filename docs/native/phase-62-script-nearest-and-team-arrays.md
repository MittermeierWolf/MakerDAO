# Phase 62 — Nearest-object filters, repeated tags, team arrays and incsp

## Runtime changes

- `ObjectState` now carries the object's world position (and ARE `Group`) in both
  the Python and C++ VMs.  The script runner passes all placed area objects in
  area order via `Machine::set_object_list`; repeated tags are retained instead of
  collapsing to one dict entry.  `GetObjectByTag` and per-object locals still
  resolve the first occurrence.
- `GetNearestObjectsByTag` (435, `GetNearestObjects` command `0x1b3`) now follows
  the engine's 7-argument shape: source object, tag (case-insensitive), type mask
  (`-1` = all; otherwise `object.type_id() & mask`), count (default 1), living,
  perceived, include-source.  Candidates are sorted by squared distance from the
  source position with area order as the stable tie-break and truncated to count.
  `Group`/hostility/living/perceived filters are not modelled (tag commands pass
  group `-1` and hostility `0`; living/perceived remain accepted no-ops).
- `GetTeam` (808) returns an empty object array instead of integer 0, matching the
  engine's object-array result for missing team membership.
- Implemented NCS `incsp` (0x24) and `decsp` (0x23) for SP-relative integer loop
  counters.  Shipped area scripts only reach these once `GetNearestObjectsByTag`
  loops over a non-empty array (Human Noble event 38 now executes 422
  instructions, `halted retn`, `conversations 1`).

## Verification

- Python `tests/test_script_vm.py`: distance ordering (`Guard` at 1 m before
  `guard` at 5 m with count 2), `GetTeam` empty array, and `incsp` incrementing
  an SP-relative cell 5 -> 6 (493 passed / 17 skipped overall).
- Native `native/tests/script_vm_tests.cpp::test_nearest_objects_sort_by_distance_and_get_team_is_an_array`
  runs the same bytecode; `ctest` 47/47.
- `native/tools/compare_script_run.py <install>`: 253/253 scripts matched, 0
  mismatches, 0 errors.
- Human Noble area-load smoke prints event 40 (`retn`, 192), event 38 (`retn`,
  422, conversations 1), event 39 (`retn`, 1478, writes 13).

## Limits kept explicit

- Team membership/map (teamType masks) is not modelled; `GetTeam` is truthful
  empty.
- `GetNearestObjectsByTag` ignores living/perceived filters and group selection
  (only tag commands pass group -1); `GetNearestObjectByTag` (360) still returns
  a single first match without distance ordering.
- `writearray` (0x30) is parsed but still unimplemented in the interpreter; no
  shipped executed path has needed it yet.
