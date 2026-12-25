# Phase 50 — Parity harness totals, runner and divergence ledger

Date: 2026-12-25. Scope: make every Python/native comparison fail on **row
count** differences, not only differing digests, and add one runner plus a
machine-readable manifest. The motivating incident was a broad `except
Exception` that silently dropped 6,688 `.phy` files with no log line.

## Problem

- Several `compare_*.py` scripts caught `except Exception` and either counted
  it in a local `errors` counter or skipped it with no diagnostic.
- Self-comparing scripts printed ad-hoc counters and returned
  `0 if errors == 0`; a digest comparison over the rows that survived could
  pass while rows were missing on one side.
- Paired oracle/native emitter scripts relied on callers running `diff`, so
  there was no single place enforcing equal totals, ordering and error counts.

## Shared accounting (`native/tools/parity_common.py`)

Every harness emits one tab-separated line to stderr:

```text
TOTAL<TAB><name><TAB>oracle=N<TAB>native=N<TAB>matched=N<TAB>mismatched=N
<TAB>only_oracle=N<TAB>only_native=N<TAB>oracle_errors=N<TAB>native_errors=N
```

`Totals.ok()` requires `oracle == native` **and** zero mismatched, only-oracle,
only-native, oracle-error and native-error rows. `compare_keyed()` and
`compare_sequences()` print this line and detail lines (`MISSING`, `EXTRA`,
`DIFF`, `ORDER`); long detail lines are clipped at 400 chars. `parse_total()` is
used by the runner. Emitter scripts that are paired with a native executable do
not print `TOTAL` themselves; the runner prints it for their two stdout streams.

## Harness changes

- 41 scripts were updated to use `parity_common` or narrowed exception
  handlers (never remember broad `except Exception` / bare `except` in
  `native/tools/compare_*.py`; a pytest guard checks this).
- Self-comparing harnesses now compare keyed/set/ordered results through the
  shared helpers and return nonzero when totals differ. `compare_keyed` catches
  missing and extra keys as well as value differences.
- Paired emitter scripts narrow parse skips to `(OSError, ValueError[, zlib.error])`,
  print each skipped payload with its reason, and print `emitted`/`skipped`
  counts to stderr. Their stdout remains the canonical row stream compared by
  the runner.
- Three physics scripts (`compare_physics_actors.py`, `compare_physics_props.py`,
  `compare_physics_probe.py`) are now self-comparing harnesses that invoke the
  native tool and compare the atomic fields (counts plus FNV-1a digest); the
  native tools also emit Jolt-only columns or a large JSON document, so raw
  stdout line equality was not the right contract. `compare_physics_probe.py`
  compares the JSON summary fields (`static_meshes`, `static_actors`,
  `models.instances`, `missing`, `digest`).
- `compare_actors.py` now emits rows in the manifest shape (`container`,
  `entry.lower()`, slots, bound, digest) and catches only
  `(OSError, ValueError)` while logging the failing entry.

## Runner and manifest

- `native/parity_manifest.json` schema `1` lists all 45 pairwise checks. Each
  entry has `name`, `reader`, `mode` (`harness` or `paired`), `oracle`,
  `native`, `sample`, `digest`, `counts`, `order`, `timeout`, plus `command`
  for harnesses or `args` for paired checks; optional `slow`, `requires`
  (`saves`, `documents`).
- `native/tools/parity.py` expands `{root}`, `{native_dir}`, `{saves}`,
  `{documents}`, runs the selected checks and prints per-check
  `PASS`/`FAIL`/`SKIP` lines plus a final
  `PARITY checks=N passed=N failed=N skipped=N`.
- For `harness` checks the runner requires a parseable `TOTAL` line, checks
  the harness exit code and all count fields, and prints the harness's
  `TOTAL` line. For `paired` checks it runs the oracle emitter and native tool,
  requires non-empty output on both sides, compares exact ordered line streams
  with `compare_sequences`, and reports oracle/native totals. A native scanner
  that exits nonzero solely because it counted protected V2.2 skips is accepted
  only when the row streams and totals match; it is printed as a `NOTE`.
- CLI: `--list`, `--only <prefix>` (repeatable), `--skip-slow`, `--root`,
  `--native-dir`, `--saves`, `--documents`, `--timeout`, `--max-detail`,
  `--verbose`. Examples from fish:

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
.venv/bin/python native/tools/parity.py --list
.venv/bin/python native/tools/parity.py --root "$ROOT" --only gff3_hash
.venv/bin/python native/tools/parity.py --root "$ROOT" --skip-slow
```

## Validation (2026-12-25)

`native/tools/parity.py` was exercised against the retail installation with
these checks (all passed, oracle = native = matched, zero mismatches/only/errors):

| Check | Rows | Check | Rows |
|---|---:|---|---:|
| actors | 80 | area_layout_scan | 216 |
| adpcm_scan | 201 | area_objects | 680 |
| animation | 200 | area_scene | 2 |
| area_templates | 6473 | assembly | 10 |
| campaign | 84 | content_catalog | 28 |
| cub | 50 | cutplay | 10 |
| cutscene | 120 | dds | 200 |
| dialog | 200 | facefx | 41 |
| fev_scan | 2418 | fsb_scan | 2450 |
| gff3_hash | 680 | gff4_structure | 29767 |
| gff4_values | 29767 | material | 300 |
| mesh | 200 | model | 200 |
| nav | 1 | ncs_scan | 253 |
| opf_scan | 132 | physics_actors | 1 |
| physics_probe | 1 | physics_props | 1 |
| placeables | 64 | plot_table | 1193 |
| resource_index | 309667 | resource_manager | 39849 |
| rml_scan | 9870 | runtime | 8 |
| script_ldf | 2 | script_run | 253 |
| skeleton | 200 | skinning | 200 |
| talk_table | 811 | | |

Notes: `gff3_hash` and `area_objects` printed `NOTE` because the scanners exit
nonzero after counting protected V2.2 skips; their row streams and counts match
the oracle exactly. `area_collision_scan` and `phy_scan` are marked `slow` and
were not run to completion in this pass (the local timeout expired on the full
sweep); `savegame` and `saves_discovery` need `--saves` / `--documents`.

Tests: `tests/test_parity_common.py` (7 tests) checks `Totals.ok()` count
mismatches, keyed/ordered missing-row detection, `parse_total` round-trip,
manifest coverage of all `compare_*.py`, no broad exception handlers, and the
runner `--list` output. `.venv/bin/pytest -q` is 485 passed, 17 skipped.

## Known open mismatches

The divergence ledger lives in `docs/divergences.md`: `astest.ncs` VM replay,
the Python oracle's missing `.mor` head-morph reader, and FEV event decoding.
These are intentionally not hidden by the parity totals; add any new mismatch
there with status, evidence and the next reproduction command.
