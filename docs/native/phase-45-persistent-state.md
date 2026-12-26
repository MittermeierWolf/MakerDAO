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

## Phase 45.2 — real save-game reader and `--load-save`

- Fixed a GFF4 reader bug exposed by retail saves: fixed `tlkstring` fields
  are 8 bytes (strref + data-relative UTF-16 pointer; 0/0xFFFFFFFF empty), not
  inline lengths.  Both Python and C++ readers updated; native GFF4 fixture
  updated to the real layout.
- Added `src/dao_port/savegame.py` and `native/{include,src}/…/content/savegame.{hpp,cpp}`:
  raw GFF4 `SAVE V1.1` `.das` + sibling `SVMT V1.1` `.met` + `Psav` profile
  reader.  Extracted version, campaign, player (template/pos/orient/name/
  appearance/sound), party (leader/selected/money/plot manager 972 entries/
  codex), area (placeables with state, 57 creatures, 33 waypoints, triggers/
  map/rooms/sounds).
- Tools/tests: `dao-save`, `compare_savegame.py`, `tests/test_savegame.py`,
  `native/tests/savegame_tests.cpp`.  Four sampled real saves compare 0
  mismatches (1,129 / 1,131 / 11,011 / 12,810 canonical lines); all 23 local
  saves parsed by the Python oracle.
- `dao-area-view --load-save <savegame.das>` now seeds area, player pos/yaw/
  placeholder template, saved plot words, and door open/locked/useable state
  from saved placeables.  Verified Aedan AutoSave renders the Castle Cousland
  room with the player at (-37.9,-10.0) and `save:` log line.
- `Profile.dap` inspected: build 13263, profile/addin/offer lists only; no
  save references.  Character XML is per folder (`Aedan/Aedan.xml`), absent
  from Hero; no save/settings files were modified.
- **Known limits:** save writer (serializer) is still pending; viewer still
  spawns creatures from the ARE rather than applying saved creature state;
  menu save list / XML discovery not wired.

## Phase 45.3 — saved creatures and runtime `--save-out`

- `dao-area-view --load-save` now applies saved creature position, orientation
  and active flag onto ARE rows (tag match, exact position+template, then
  nearest same-template; Aedan 57/57 applied).
- Added `patch_save_bytes` / `write_save` in `savegame.py` and
  `savegame.{hpp,cpp}`: keeps the base GFF4 save's templates and layout,
  patches player pose/active/appearance, party ids/money, plot words,
  placeable states and creature pose/active/plot/rank/group/team.  An
  unchanged model round-trips byte-for-byte; the sibling `.met` is copied.
- `dao-save <save> --patch-out <out>` exposes the writer; compare_savegame now
  also verifies byte-identical patch output in both languages.
- `dao-area-view --load-save <base> --save-out <out>` writes current player
  position/yaw, plot words and door states at interactive exit.  Verified
  with Aedan AutoSave moved via `--at -30 5 0`: 359,404-byte output parses
  with pos (-30,5,0.00912002), 972 plots, 56 placeables, 57 creatures.
- **Known limits:** patch writer only updates existing structure/strings stay
  untouched; no from-scratch save yet; creature health is not stored in CRP1
  template 33; menu save list/XML discovery pending.

## Phase 45.4 — character XML + save-slot discovery and `dao-game` loading

- Added `CharacterXml`, `SaveSlotInfo`, `discover_save_slots`,
  `discovery_canonical_lines` (Python and C++), reading the `Aedan/Aedan.xml`
  attributes and optionally missing character XML for Hero (fallback `.met`
  name).  `dao-saves` CLI and `compare_saves_discovery.py` match 23 slots /
  25 canonical lines exactly.
- `dao-game --load-save <savegame.das>` launches the viewer directly with the
  save; `--documents <dir>` / `DAO_DOCUMENTS` discovers saves for the menu's
  Load Game row, which launches the newest `.das` by mtime and reports
  `Load Game: Character/Slot`.  Dry-run command verified.
- **Known limits:** no multi-slot load screen/selection yet; only the newest
  discovered save is picked by Load Game.
- **Verified:** ctest 43/43; pytest 475 passed / 17 skipped;
  compare_saves_discovery 25/0; compare_savegame 4/4 byte-identical patches.

## Phase 45.5 — portable save root

- Added `portable_documents_root` / `portable_save_path` /
  `copy_character_xml_for` (Python + C++): default root is `<repo>/saves`
  discovered by walking up to `PROJECT_STATE.md`, exe-dir `saves` fallback,
  overridden by `DAO_SAVES`; `dao-game` also honours `DAO_DOCUMENTS` and
  `--documents`, and now defaults to the portable root.  `.gitignore` ignores
  `saves/`, `*.das` and `*.das.met`.
- `dao-saves` defaults to the portable root and accepts `--print-root` and
  `--portable`; `dao-save --portable-slot <character>/<slot>` writes to
  `saves/Characters/<character>/Saves/<slot>/savegame.das`, copies `.met` and
  character XML; `dao-area-view --save-slot <character>/<slot>` writes runtime
  state into the same portable layout (with `.met` and XML copy).
- Verified in `native/build/scratch/portable_test` via `DAO_SAVES`: identity
  import of Aedan AutoSave (359,404 bytes), XML copied; `dao-saves` lists 2
  slots; viewer saved Manual_1 at (-30,5,0.00912002); `dao-game` without
  `--documents` discovers portable saves.  User's Proton saves remain untouched.
- **Validation:** ctest 43/43; pytest 477 passed / 17 skipped;
  compare_saves_discovery 25/0; compare_savegame 1,129 lines + byte-identical.
- **Open:** launcher save-path selection UI; default `saves/` folder has no
  imported data until the user runs `dao-save <source> --portable-slot ...`
  (existing saves were not copied automatically); multi-slot load UI; from-
  scratch save generation.

## Phase 45.6 — save-select menu layout

- Extracted the Load scene layout from `saveload.gfx` (1024x768; frame 40,
  clips/positions/text fields/button shapes and art IDs above) and added
  `native/tools/bake_save_menu.py` (also run by `bake_menu.py --mode start`)
  for the 1920x1080 title backdrop, wide/split buttons, row highlight, icon
  and fallback screenshot.  `screen.dds` from each save folder is decoded for
  the thumbnail.
- Added `dao::ui::SaveMenuState`/`SaveMenuRenderer`
  (`native/include/dao/ui/save_menu.hpp`, `native/src/ui/save_menu.cpp`):
  talks to the existing save discovery (newest first, character groups),
  renders the 1024x768 layout centred at 1:1 on 1920x1080 (offset 448,156)
  over a darkened backdrop, with talk-table labels and menu strings; accepts
  an optional paused-game backdrop for the in-game layout.
- `dao-game` Load Game now opens `Screen::SaveSelect` (no direct latest-save
  launch): Up/Down selects, Left/Right/Tab/A/D cycles character, Enter/Space
  loads into the viewer, Esc returns, Delete is reported unwired.  Added
  `--load-menu` and `--focus <clip>` for headless checks.
- Added `native/tests/save_menu_tests.cpp` (`save-menu` ctest) checking
  newest-first slot ordering, label formatting, selection wrapping and
  character cycling.
- **Verified:** ctest 44/44; pytest 477 passed / 17 skipped;
  compare_saves_discovery 25/0.  Headless main-menu flow screenshot and
  `--load-menu --activate --dry-run` confirmed loading Aedan QuickSave_1
  (`bhn100ar_castle_cousland`); portable root screenshot listed imported
  slots.  Visual comparison against the supplied main-menu/ingame reference
  screenshots matches layout, with font-metric wrapping and flat scrim vs
  gradient as remaining differences.
- **Open:** wire the in-game pause menu backdrop, Delete Save confirmation,
  character-select screen, save creation from the menu.

## Validation

- `ctest --test-dir native/build --output-on-failure`: 44/44 (includes
  `plot-table`, `savegame`, `save-menu`).
- `.venv/bin/pytest -q`: 473 passed, 17 skipped with the real saves mounted
  (the real-save test skips when the Proton Documents folder is absent).
- `compare_plot_table.py <root>`: 1193 Python plots, 1193 native plots,
  `only_python 0`, `only_native 0`, summary counts identical
  (`protected 186`, `failed 0`).
- `compare_savegame.py <4 sampled saves>`: 0 mismatches
  (1,129 / 1,131 / 11,011 / 12,810 lines).
- `compare_dialog.py <root> --limit 50`: 0 mismatches.
- `compare_cutplay.py <root> --limit 10`: 0 mismatches.
- `dao-plot-table` takes about 0.85 s; headless `dao-area-view --limit 1`
  startup about 1.1 s. `dao-area-view --load-save Aedan/savegame.das` rendered
  the Castle Cousland room at (-37.9,-10.0).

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
- Runtime journal/codex/destination side effects of `SetPlotFlag`/
  `SetStoryPlot` are modelled in memory (phase 65); active/completed journal
  entries and story text serialize/restore in from-scratch saves (phase 66),
  and patch saves resize journal/unread lists/strings in place by appending
  blocks (phase 69); destination/conversation/orphan/group lists are also
  modelled, emitted and resized (phase 71); only the journal UI remains open.
- Real-save CRS1 stats health read/write works (phase 67); from-scratch saves
  emit a minimal CRS1 health entry (phase 68).
- Save/load of the running area is still to do.
