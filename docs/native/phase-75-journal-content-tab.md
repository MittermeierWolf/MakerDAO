# Phase 75 — Journal Downloadable Content (PRC) tab

> Superseded by phase 76 (`phase-76-journal-content-layout.md`): the retail
> Content tab lists AddInItems under "Active Content" with the OfferDetails
> layout and per-DLC thumbnail; phase 75's Offer metadata remains in the
> catalog and parity output.

## What changed

- **Offer metadata in the content catalog.** `dao::content::ContentItem` and
  the Python oracle now carry the localized manifest fields needed by the
  journal: `description` (preferring `en-us`, then `DefaultText`), `publisher`,
  `release_date`, `file_size`, `version`, `game_version`. The native parser
  normalises XML line endings to `\n` to match ElementTree; both
  `dao-content-catalog` and `compare_content_catalog.py` emit the new columns
  (escaped single-line) and the full install still matches: 28 items, 19
  addins, 9 offers, 0 diagnostics errors/warnings.
- **Journal Content tab.** `build_journal_menu_state` fills the fifth tab from
  the loaded catalog: an "Installed Content" group header (TLK 378296) and one
  row per `OfferItem`, ordered by ascending priority then title. Selecting an
  offer shows its title in the reading pane and the English description
  followed by localized metadata: `Status: Installed.` (378294/395939),
  `Release date:` (378262), `File size:` (398703, numeric sizes get ` MB`;
  `PLACEHOLDER` is omitted) and `Required game version:` (405887). All labels
  have English fallbacks when no talk table is loaded. The existing list/right
  pane, keyboard/mouse selection, group toggle, list scrollbar and description
  scrollbar are reused; the "No downloadable content available" placeholder is
  drawn only when no offers exist.
- **Viewer wiring.** `dao-area-view` loads `ContentCatalog` once from the
  install root and passes it through `JournalMenuOpsState` /
  `JournalMenuModelInput`; no per-open XML parsing. Unit coverage:
  `content-index` manifest field assertions, Python `test_content_catalog`,
  and a hermetic `journal-menu` content-tab test (ordering, metadata formatting,
  default selection).

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48; `.venv/bin/pytest -q` 504 passed / 17 skipped; ruff clean on touched
  Python files.
- `compare_content_catalog.py` vs `dao-content-catalog` full-install diff: 0
  differences (28 items: 19 addins, 9 offers).
- Headless `dao-area-view --load-save Hero/Slot_1`, 1920x1080, J + four Right
  presses: Downloadable Content tab shows Installed Content with Warden's Keep
  selected first, followed by The Stone Prisoner, Feastday Combo Pack, The
  Golems of Amgarrak, Return to Ostagar, The Darkspawn Chronicles, Witch Hunt,
  Blood Dragon Plate (Leliana's Song below the fold), dynamic scrollbar; right
  pane shows "Warden's Keep" description and the four metadata lines.

## Scope / known gaps

- All nine shipped `Offers/*` entries are presented as installed content (the
  Ultimate Edition install contains their Addin payloads); disabled-content
  status, store prices, redemption/download/refresh flows and per-offer images
  or rating fields are not rendered yet.
- Manifest descriptions are shown as raw paragraphs (`Includes:`, `*` lines)
  until rich-text bullet/emphasis formatting is implemented.
