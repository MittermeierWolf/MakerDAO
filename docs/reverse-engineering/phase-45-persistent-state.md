# Phase 45 — persistent game state (start): real plot tables and VM plot flags

This phase starts the move away from one-off, per-run fiction in the script and
dialogue hosts. It replaces the viewer's hard-coded plot lookup with the real
shipped plot definitions and gives the VM real persisted plot-flag words.

## Plot resources are `.plo` GFF V4 ``PLTS`` files

- `PlotManager::LoadPlotResources` (`DAODecomp` `src/Game/PlotManager.cpp:582`)
  lists every resource with extension `PLO`, loads it with high priority and
  reads its ``PLTS`` root fields.
- Data layout (GFF V4, labels from `include/Gff4/FieldIds.h`):
  - `13016 PlotPlots`: list of plot structs.
  - plot fields: `3` template resref, `13000 PlotFlags` list, `13007 PlotGuid`,
    `13008 PlotName` tlkstring, `13009 PlotScript`, `13010 PlotPriority`,
    `13011..13014 PlotFlags1..4` four uint32 words, `13015 PlotJournalImage`,
    `13017 PlotParentPlot`, `13022 PlotEntryType`, `13023 PlotAllowPausing`,
    `13025 PlotParentPlotGuid`.
  - flag fields: `13001 PlotFlagID`, `13002 PlotFlagName`,
    `13003 PlotFlagReward`, `13004 PlotFlagJournal` tlkstring,
    `13005 PlotFlagEndsPlot`, `13006 PlotFlagMultiReward`,
    `13018 PlotFlagAreaLocationTag`, `13019 PlotAssistList` (`13020` tag,
    `13021` advances), `13024 PlotFlagOfferID`.
- The GFF file type is `PLTS`, type version `V1.0`; DLC/offer addin copies
  stored as protected V2.2 payloads stay opaque and are counted, never
  decrypted.

## Parsed installation corpus (read-only)

`dao_port.plot_table.PlotTable.load` and `dao::content::PlotTable::load` walk
`ResourceManager::list_extension("plo")` in sorted name order and apply the
engine duplicate rule: a repeated GUID replaces an earlier entry only when the
resource name equals `<template resref>.plo`.

Measured on the local install (C++/Python comparator, identical):

```
plots 1193  resources 1193  skipped 0  protected 186  failed 0
```

- `gen00pt_class_race_gend.plo` (GUID `64F06DB1ED4B49F18DF326A0B1C2D06C`,
  name strref 40, priority 1, entry type 1, script `gen00pt_class_race_gend`)
  declares flags 256..276 (`GEN_CLASS_MAGE` 256 … `GEN_RACE_HUMAN` 263 and
  advanced classes 264..276); its stored `13011..13014` words are all zero.

## Plot flag semantics

- `PlotManager::GetStoredFlag` / `SetStoredFlag` (`PlotManager.cpp:47`): flag
  values `0..127` are bits in four 32-bit words; `flag >> 5` selects the word,
  `1 << (flag & 31)` the bit; values above 127 are not stored bits.
- `PlotManager::GetPlotFlag` / `SetPlotFlag`: flags above 127 call the plot
  script (events `0x1c` / `0x1b`). The runtime does not run plot scripts yet;
  it exposes `set_computed(guid, flag, value)` for host-supplied answers.
  The viewer uses that for the character-creation plot's flags 256..263 from
  `--player` / `--hero-gender|race|class` (same inputs as phase 44.35).
- `SetPlotFlag` refuses unknown GUIDs and undeclared flags
  (`PlotsHasFlag`); both parsers expose the declared flag list so this rule is
  enforced (tested).

## Script VM routines implemented

From `src/Scripting/ScriptCommand.cpp` and the shipped `script.ldf`:

| id | LDF declaration | engine handler |
|---:|---|---|
| 660 | `int GetPartyPlotFlag(object, string strPlot, int nFlag, int nCallScript = FALSE)` | reads flag |
| 661 | `void SetPartyPlotFlag(object, string strPlot, int nFlag, int nValue, int nCallScript = FALSE)` | writes declared flag |
| 665 | `int GetPlotEntryName(string strPlot)` (`COMMAND_GETPLOTNAME`) | returns plot name `LocString.stringId` (talk strref), 0 when absent |
| 742 | `string GetPlotResRef(string strPlot)` | template resref |
| 743 | `string GetPlotFlagName(string strPlot, int nFlag)` | declared flag name |
| 181 | `int GetPlotFlagRewardId(string strPlot, int nFlag)` | declared reward id |
| 853 | `string GetPlotGUID(string strPlotResRef)` | GUID by resref |

The VM's argument convention is the existing one: the compiled script pushes
arguments in reverse, so the first declared parameter is popped first. 661 is
declared void and leaves no stack value.

## Native and Python lockstep

- Python: `src/dao_port/plot_table.py` (`PlotTable`, `PlotDefinition`,
  `PlotFlag`, `PlotAssist`, `PlotState`, `parse_plot_bytes`).
- C++: `native/include/dao/content/plot_table.hpp`,
  `native/src/content/plot_table.cpp` with the same fields and canonical line
  projection.
- `dao::content::GameState` (Python and C++) now carries `plots` (`PlotState`),
  and both VMs answer plot routines from it. A tableless `GameState` reads all
  flags unset and refuses writes, preserving fresh-runtime honesty.
- Viewer (`native/tools/dao-area-view.cpp`) constructs one `PlotState` per run
  from the install's plot table, feeds dialogue conditions and trigger/use
  scripts from it; the old `active_plot_flags` map is gone.
- Tools: `native/build/dao-plot-table <root>` prints canonical plot lines and a
  summary; `native/tools/compare_plot_table.py <root>` compares it with the
  Python oracle: `only_python 0`, `only_native 0`, summary counts equal.
- Tests: Python `tests/test_plot_table.py` (9 tests in the suite), native
  `native/tests/plot_table_tests.cpp` (`plot-table` ctest). Full validation:
  `ctest` 42/42, `pytest` 469 passed / 17 skipped, compare_plot_table 1193/0,
  compare_dialog (limit 200) 0 mismatches, compare_cutplay (limit 30) 0.
- Read speed: `dao-plot-table` 0.85 s; `dao-area-view` startup rose to about
  1.1 s for the one-area headless render.

## Next: real DAO save files

- DAO1 saves are **not** ERF containers. `SaveGame::Read` checks the raw file
  for the GFF V4 PC header directly (`HasPcV40Header`: `GFF `, `V4.0`,
  `PC  `); `SaveGame::CreateFile` writes GFF4 file type `SAVE`, type version
  `V1.1`; the `.das` is the save and a sibling `.met` is another GFF4 file
  (metadata type `SVMT V1.1`).
- Plot state is stored at root field `16003 SavegamePartyList` → party struct
  `16400 SavegamePlotManager` (`PLMR`) → list `16401 SavegamePlotList` of
  `PLEN` elements (`16402` string GUID, `16403..16406` four uint32 words).
- No `.das` save exists in the local install or home directory, so a save
  reader/writer against the decompiled `SaveGame::BuildRootTemplate` schema is
  the next step; it needs a GFF4 writer in both languages and a synthetic
  golden fixture (or an externally supplied save for validation).

## Open gaps kept explicit

- Plot scripts for flags >127 are not executed (only host-computed values).
- Journal/codex side effects of `SetPlotFlag` (`AddPlotDestination`,
  `SetStoryText`, codex entries) are not wired yet.
- Save/load of the running state (player transform, plot words, doors,
  creatures) is not implemented yet; plot words are already held in the shape
  the save uses.
- Source suggestion said "DAO saves are ERF containers of GFF"; that premise is
  corrected above from `SaveGame.cpp` — the port has not yet touched save
  files.
