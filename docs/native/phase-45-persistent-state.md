# Phase 45 — persistent state foundation: real plot tables in the runtime

Phase 45.1 replaces the viewer's hand-maintained plot lookup with the shipped
plot resources and real persisted flag words, the first layer of the persistent
game-state plan.  The full RE evidence and field ids are in
`docs/reverse-engineering/phase-45-persistent-state.md`.

## What changed

- `dao_port/plot_table.py` (Python oracle) and
  `native/{include,src}/…/content/plot_table.{hpp,cpp}` (runtime) load every
  shipping `.plo` (`PLTS V1.0`) resource through `ResourceManager`, build the
  GUID/resref plot index with the engine duplicate rule, decode plot flags and
  the four stored flag words, and expose a canonical text projection used by
  `native/tools/compare_plot_table.py`.
- Real corpus result: `plots 1193 resources 1193 skipped 0 protected 186
  failed 0`; 186 protected V2.2 addin payloads stay opaque and are counted.
- `PlotState` owns mutable four-word flag state per GUID.  Flags `0..127` use
  engine bit semantics; unknown GUIDs and undeclared flags are refused by
  `set_flag`; flags above 127 are script-driven and read only host-provided
  `set_computed` values (never saved bits).
- `GameState` (Python and C++) carries `plots`; both script VMs implement
  `GetPartyPlotFlag` (660), `SetPartyPlotFlag` (661, declared void),
  `GetPlotEntryName` (665, returns plot name talk strref), `GetPlotResRef`
  (742), `GetPlotFlagName` (743), `GetPlotFlagRewardId` (181) and
  `GetPlotGUID` (853).
- `dao-area-view` builds one `PlotState` from the install and uses it for
  dialogue conditions and trigger/placeable scripts.  The character-creation
  plot (`gen00pt_class_race_gend`, flags 256..263, above stored range) gets its
  host-computed flags from `--player` / `--hero-gender|race|class` as before;
  all other plot flags now come from real definitions and persisted words.
- New native tool `dao-plot-table` and comparator `compare_plot_table.py`;
  native test `dao-plot-table-tests` (`plot-table` ctest) and Python
  `tests/test_plot_table.py`.

## Validation

- `ctest --test-dir native/build --output-on-failure`: 42/42.
- `.venv/bin/pytest -q`: 469 passed, 17 skipped.
- `compare_plot_table.py <root>`: 1193 Python plots, 1193 native plots,
  `only_python 0`, `only_native 0`, summary counts identical
  (`protected 186`, `failed 0`).
- `compare_dialog.py <root> --limit 200`: 0 mismatches.
- `compare_cutplay.py <root> --limit 30`: 0 mismatches.
- `dao-plot-table` takes about 0.85 s; headless `dao-area-view --limit 1`
  startup about 1.1 s.

## Next step (persistent game state)

Correct the save-format premise before writing a serializer: DAO1 `.das` saves
are raw GFF V4 files (`SAVE V1.1`, `PC  `), not ERF containers, and the
metadata is a separate `.met` GFF4 file (`SVMT V1.1`) — see
`SaveGame::Read` / `HasPcV40Header` / `CreateFile` in DAODecomp
`src/Save/SaveGame.cpp`.  Plot words already have the save shape:
`SavegamePartyList` (16003) → `SavegamePlotManager` (16400) → `PLEN` list
(16401) entries with GUID 16402 and words 16403..16406.  The next milestone is
a GFF4 save writer/reader in both languages plus runtime save/load (player
transform, plot state, doors, creatures) and a synthetic golden fixture; no
retail `.das` exists locally for validation, so that limitation must stay
explicit.

## Known gaps

- Plot scripts for flags >127 are not evaluated; only host-computed values.
- Journal/codex side effects of setting flags are not implemented yet.
- Save/load of the running area is still to do.
