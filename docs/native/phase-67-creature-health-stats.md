# Phase 67 — Real-save creature health from CRS1 stats

## Engine facts used

- DAODecomp `CCCreature::GetHealth` / `GetMaxHealth` read property 7 from the
  creature stats (`CRS1`, field 16209 on saved area creatures):
  - the stats list at 16350 holds property entries keyed by 16353 property
    index; each entry has 16300 base, 16301 modifier, and depletable 16302
    current health;
  - `DerivedFunctionality::Formula_Health` adds
    `max(constitution - 10, 0) * 5` with constitution as property 6.
- Real `AutoSave_1` values observed: `bhn100cr_mother` base 100, modifier 0,
  constitution 14, current 120 → health 120 / max 120; `gen00fl_dog` 150/150;
  `bhn100cr_gilmore` 120/120.  `Hero/Slot_21` demons have fractional stats
  (current 750.5, max 750.5) and the original getters truncate to 750.
- The 16251/16252 labels are kept only as a reader fallback for previously
  generated from-scratch saves; phase 68 replaced them with the 16209 stats
  layout in the from-scratch writer.

## Implementation

- Python and C++ save readers now derive `SavedCreature.health` and
  `max_health` from the real stats property list when present (truncating like
  the engine's float-to-int getters), falling back to the legacy from-scratch
  fields when stats are absent.  Only creatures with a saved `CRS1` stats
  struct carry non-zero health in the sampled saves.
- `patch_save_bytes` now updates the stats property 7 current float (16302) and
  falls back to the legacy labels; when the model is unchanged it writes
  nothing, preserving byte-identical round trips.
- Canonical save output now reports real health/max health in `CREATURE`
  lines; `compare_savegame.py` still matches Python/C++ on all 4 sampled saves
  (26,401 lines, byte-identical patch output).
- Added `tests/test_savegame.py::
  test_real_save_creature_health_comes_from_stats_and_patches_current`
  (health 120/120 for mother, 150/150 for dog, patch to 77 re-parses as
  77/120 and remains idempotent).

## Limits kept explicit

- From-scratch saves now emit the real 16209 `CRS1` stats layout with a health
  property entry (phase 68), but only that one property entry; viewers still
  initialize live creature health at 0/0 until a template stat source is wired.
- Max health adjustment when changing a creature's max patches the health
  property base while preserving the derived constitution bonus; fractional
  stat values remain truncated in the model.
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 497 passed / 17
  skipped, script parity 253/253 matched, `compare_savegame.py` 4/4 saves 0
  mismatches.
