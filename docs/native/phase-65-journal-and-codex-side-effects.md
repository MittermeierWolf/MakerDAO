# Phase 65 — Journal and codex side effects of plot flags

## Engine facts used

- `PlotManager::SetPlotFlag` (DAODecomp `src/Game/PlotManager.cpp`) runs, when
  setting a persisted flag to true:
  - assist links (`PlotAssistList`): `advances_plot` adds the plot GUID to that
    tag's destination list, otherwise removes it;
  - for plot entry type 2 matching the current story plot resref, copies the
    flag's journal LocString into the story text;
  - for type 1 (quest): adds/updates an active journal entry, or completes the
    plot when `ends_plot` is set;
  - for codex entry types (classification comes from the shipped
    `plottypes.gda` table, columns 10008 codex / 10009 tutorial), updates/adds
    the codex entry; tutorial codex rows are not left unread.
- `SetStoryPlot` (750) resolves the plot GUID to its resref
  (`Journal::SetStoryPlot`).
- Shipped `plottypes.gda` rows parsed: types 3..11 and 16 are codex rows; types
  13 and 15 are tutorial rows (`Tutorial - Controls`, `Tutorial - Plot`).

## Implementation

- Both `PlotTable` implementations load `plottypes.gda` into a plot-type
  classification map (`PlotTypeTable` in Python, `plot_types` in C++).
- `PlotState.journal` (`JournalState`) mirrors active/completed journal entries,
  codex entries, destination tags, story plot/text and unread codex names.
  `PlotState::set_flag` records the old bit and calls `apply_flag` on the
  journal state; `set_story_plot(guid)` stores the plot resref.
- The VM's `SetStoryPlot` (750) now resolves the GUID through `PlotState`
  instead of returning a bare stub, in both Python and C++.
- Tests build a synthetic table covering story text, quest start/complete,
  assist destinations, codex/tutorial classification and unread codex names
  (`tests/test_plot_table.py::test_journal_and_codex_side_effects_of_plot_flags`
  and `native/tests/plot_table_tests.cpp::test_journal_and_codex_side_effects_of_plot_flags`).

## Limits kept explicit

- Journal entries, codex state and destinations are runtime memory only; they
  are not yet serialized into `.das` saves (the save model still carries only
  the plot words and existing unread-codex list) nor shown in a journal UI.
- Quest-group parent gating, type 12 chanters quests, alerts/tutorial flag+1
  recursion and plot scripts for flags above 127 are not modelled here.
- Validated: build clean, `ctest` 47/47, `.venv/bin/pytest -q` 495 passed / 17
  skipped, script parity 253/253 matched.
