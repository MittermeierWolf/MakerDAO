# Phase 73 — Journal fidelity follow-up

Built on phase 72's journal UI (`docs/native/phase-72-journal-ui.md`); RE facts
and hashes in `docs/reverse-engineering/phase-73-journal-codex-fidelity.md`.

## What changed

- **Aged parchment pages.** `bake_journal_menu.py` now builds `journal_base`
  from the shipped shared-atlas paper/fold/blood crops composited under the
  GFX `journalR/L` white-matte watermarks (explicit multiply so the clipped
  shape renderer cannot multiply against a transparent layer). The aged
  parchment covers the left list page and right reading page, with blood
  washes at the lower reading page, top-left gutter, and list-page left edge,
  matching `journal.jpeg`.
- **New-game quests, conversations and live plot flags.**
  - `PlotState::set_flag` runs the plot's `.ncs` on live events through
    `run_plot_flag_script` (event payload recorded from `PlotManager::RunPlotScript`);
  - `GetEventString`/`GetEventInteger` read the event maps (Python + C++);
  - `ScriptVm` acknowledges `SetTrainingMode` (842);
  - the dialogue line callback records played NTRY/RPLY lines into
    `JournalState::conversations` (newest first, 25 cap);
  - `SessionState` v2 persists the new-game conversation history, read
    quest/codex marks and active plot, and startup replays flag words through
    `set_flag` with scripts disabled; new-game Father's Task and "Find Fergus"
    appear from the plot data, and opening the Human Noble intro fills the
    conversation history that matches the real save's two records;
  - `save_snapshot` writes runtime journal conversations;
  - talk-table loading now merges the installed `Offers/*` English TLK
    tables so Sulcher's Pass/DLC offer titles resolve when readable.
- **Codex correctness.**
  - Category labels use the localized TLK names (Creatures, Items, Magic and
    Religion, Culture and History, ...); progress is `found/total`.
  - Discovered description slots concatenate in flag order (Highever article +
    attribution), and `<summary>...</summary>` is dropped from the reading
    pane.
  - Entries sort by resRef with one global 1-based index across categories;
    DLC resource-name placeholders give the same counters/numbers as the
    original (Culture 1/69, Highever 126, Duncan 169, Howe 176, Controls
    284/290/297, Notes credits 250/251). Unmatched/unresolved TLK text no
    longer creates bogus quests (`flag_text_lookup` in `JournalState` /
    Python oracle).
  - Codex categories start collapsed unless they contain an unlocked entry and
    toggle on banner click/Enter; the renderer layout now respects the expanded
    flag (6 columns, 5 visible grid rows). Tab switches start at the top of the
    list rather than scrolling to the selected entry.
- **Starter journal at Castle Cousland / legacy save migration (fix).**
  `seed_area_starter_journal` runs at area entry for
  `bhn100ar_castle_cousland` and writes the active `Father's Task` entry
  directly (leaving its plot flag for the opening dialogue, whose branching
  depends on it) and seeds the Highever/Howe/Duncan codex flags. This makes
  Current Quests ("The Couslands of Highever" -> Father's Task -> "Find Fergus")
  appear immediately on a new game and after an early dismissal of the opening
  talk, and populates old port saves that lack journal metadata. Replaying all
  legacy plot words was rejected because module-randomized `lite_*` flags
  would add unaccepted Chanter's Board/Denerim quests; real saves keep their
  authoritative saved journal lists. Covered by `journal-menu` unit test.
- **Startup plot-table scope + tutorial entries.** `PlotTable::load` accepts
  an excluded-addin set; startup excludes standalone campaign addins
  (`dao_prc_ep_1`, `dao_prc_drk`, `dao_prc_gib`, `dao_prc_lel`,
  `dao_prc_str`). Startup seeds the three starting Controls tutorial codex
  flags (Exploration 284, Journal 290, Plot Helpers 297) and adds the engine's
  plot-group/empty group set to the journal.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`:
  48/48 (added assertions in plot-table, script-vm, session-state and
  journal-menu tests); `.venv/bin/pytest -q`: 504 passed, 17 skipped.
- `native/tools/compare_savegame.py` on the three repo saves: 3 checked,
  0 mismatches (canonical lines match, byte-identical patch).
- Headless `dao-area-view` checks (1920x1080, real install, `DAO_SIM_INPUT`):
  - new game -> Journal Current Quests: The Couslands of Highever / Father's
    Task selected, right pane "Find Fergus" body;
  - Codex after switching tab: Creatures 0/33, Items 0/18, Magic and
    Religion 0/41 collapsed, Culture and History 1/69 expanded; Highever 126
    with full article + attribution; navigating shows Characters 2/30 with
    tiles 169 and 176, and Controls entries 284/290/297 (Exploration, Journal,
    Plot Helpers) with their text;
  - clicking Culture and History collapses its grid and reveals the
    Characters banner beneath it;
  - loaded real save Conversation History: rows "Duncan"/"Teyrn Bryce
    Cousland" and full speaker-labelled transcript (Aedan for player lines).
  - loaded pre-journal repo save (`saves/Characters/Hero/Saves/Slot_1`):
    Current Quests shows only The Couslands of Highever / Father's Task with
    the full Find Fergus body (no module-randomized side quests), and Codex
    Characters 2/30 shows tiles 169 (Duncan) and 176 (Arl Rendon Howe).
  - new game through the normal opening chain (`--opening-talk` +
    `--opening-talk-next`): both conversations record, Father's Task is
    active, and the conversation history has 2 records; unit test covers
    direct starter seeding/idempotence.
- Real-save replay confirmed the new-game session transcript lines match the
  real `AutoSave_1` records; `journal_base.png` visually matches the reference
  aged paper/blood pages.

## Known gaps

- Protected V2.2 DLC codex entries remain locked placeholders (titles resolve
  only as resRefs; `cp3_credits`/`cp7_credits` stay unread-unlocked only when a
  loaded save lists them). Stone Prisoner's `Premium Content`/`Sulcher's
  Pass` active quest is started by phase 81's DLC offer startup
  (`shl000pt_main` flag `SHL_INSTALLED`); protected V2.2 codex text stays
  placeholder.
- Right-pane long descriptions scroll within their pane; rich markup/styles
  are rendered since phase 77; the open-book chrome, watermarks and blood
  timeline are exact journal.gfx/bookback.gfx layers since phase 81.
