# Phase 68 — From-scratch saves emit CRS1 health stats

## What changed

- The from-scratch save schema now replaces the custom 16251/16252 creature
  health labels with the real layout observed in retail saves:
  - creature field 16209 (`CRS1` stats) pointing at a stats template whose
    16350 property list contains DPLT-shaped entries;
  - property entry fields 16353 index, 16300 base, 16301 modifier, 16302
    current, 16303 regen and 16304 out-of-combat regen.
- For a saved creature with non-zero health/max health, the writer emits one
  property index 7 (health) entry with base=max_health, modifier=0 and
  current=health; creatures with no health leave the property list empty.
- Readers still fall back to the legacy 16251/16252 labels for previously
  generated saves that lack a `CRS1` stats struct.
- C++ template ordering follows the Python depth-first schema order; the fresh
  save digest was updated on both sides (then 1,840 bytes, FNV
  `0x31415C78F8636AF1`; phase 69 extended plot manager with field 16521 to
  1,856 bytes, FNV `0xD91FC22F8AF870B9`; phase 71 added destination,
  conversation and plot-group templates, now 2,104 bytes, FNV
  `0xE2280D5346D06E91`).
- Tests added in Python and C++ round-trip a creature with health 77 /
  max 120 through `build_save_bytes` → `parse_save_bytes` → canonical
  `CREATURE` line and confirm the patched payload is byte-identical.

## Limits kept explicit

- The new from-scratch stats struct carries only the health property entry, not
  the full 23-property retail list; the attribute/constitution row is omitted
  because max health is stored directly in the base field.
- The viewer from-scratch snapshot still initializes live creatures with
  health 0 / max 0 until a creature-template stat source is wired; the save
  layout can now carry real values when available.
- Patch-save journal resizing and the journal UI remain open.
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 498 passed / 17
  skipped, `compare_savegame.py` 4/4 real saves 0 mismatches with byte-identical
  patches.
