# Phase 55 — Parallel Python sweeps

Date: 2026-12-25. Scope: parallelize the full-installation Python validation
sweeps that were marked `slow` in `native/parity_manifest.json`, using the
`ProcessPoolExecutor` + worker-initializer pattern already established by
`src/dao_port/cut_audit.py`. The motivating case was the area-collision sweep:
the sequential Python oracle took about 847 s over the installation while the
native scanner takes about 92 s.

## Shared pattern

Each sweep exposes `--workers N` with the same default as `cut_audit.py`
(`min(8, os.cpu_count() or 1)`; `1` is the original sequential path). Worker
state is process-global and built once per worker in the pool initializer;
task lists are ordered and consumed through `pool.map` (or `chunksize` batches)
so output rows are still sorted and diagnostics/counts remain deterministic.

## Changes

- `native/tools/compare_area_collision_scan.py` — `_init_worker` loads the
  cached resource index once per worker (`index_cache.load_index`, warmed once
  by the parent); one pool task scans one `.arl` environment and computes its
  row/digest. The sequential path shares `_scan_one`; errors, totals and sorted
  stdout are unchanged.
- `native/tools/compare_phy_scan.py` — loose `.phy` files and container `.phy`
  entries become independent tasks (`chunksize=16`); skips and counts are
  merged in task order and stdout remains sorted.
- `native/tools/compare_gff4_structure.py` and
  `native/tools/compare_gff4_values.py` — loose GFF4 files and 64-entry
  container batches are processed by workers, keeping the exact seek/read/zlib
  path and per-entry skip accounting; `emitted`/`skipped` counts and sorted
  stdout are unchanged.
- `src/dao_port/area_templates.py` + `native/tools/compare_area_templates.py` —
  `_scan(manager, workers=1)` now chunks template names (32 per task), builds a
  `ResourceManager` per worker from the caller's root/language/disabled/addin
  settings, and merges sorted rows plus totals. Both the comparator and the
  module CLI accept `--workers`.
- `src/dao_port/resource_index.py` + `native/tools/compare_resource_index.py` —
  `build_index(root, max_entries=..., workers=1)` chunks container headers (32
  per task) and merges candidates in header order before the existing
  `candidate_order` sort. The default stays sequential (`workers=1`), so
  `ResourceManager` and other callers do not spawn nested pools; the comparator
  and module CLI pass the selected worker count. While refactoring, the
  container-relative path/language/content metadata is computed once per
  container instead of once per entry, which also speeds up the sequential
  path.

## Validation

- Sequential vs parallel output was diffed on the full installation for
  `compare_resource_index` (309,667 rows identical), `compare_area_templates`
  (6,473 rows identical), and on a 3-area and an 8-area sample for
  `compare_area_collision_scan` (stdout and stderr identical).
- Full parity runs against the native executables all passed with zero
  mismatches:
  - `area_collision_scan`: 216/216 rows
  - `area_templates`: 6,473/6,473
  - `resource_index`: 309,667/309,667
  - `gff4_structure`: 29,767/29,767
  - `gff4_values`: 29,767/29,767
  - `phy_scan`: 19,451/19,451
- Recorded on the local loaded host (system load average around 13 from
  unrelated processes): `compare_resource_index` 15.4 s → 8.7 s;
  `compare_area_templates --no-samples` 28.4 s → 15.2 s; an 8-area
  area-collision sample 38.2 s → 21.1 s; the full parallel area-collision
  sweep completed in 441 s (the documented sequential figure is 847 s).
- `.venv/bin/pytest -q`: 485 passed, 17 skipped; ruff and the existing native
  ctest remain green.
