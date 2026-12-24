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

## Real save files mounted (phase 45.2)

The user supplied two folders under the Steam Proton Documents tree:

```
Characters/Aedan/Saves/{AutoSave_1,QuickSave_1}/savegame.das(.met)
Characters/Hero/Saves/Slot_1..Slot_21/savegame.das(.met)
Settings/Profile.dap
```

All reads are read-only; no save or settings file was modified or copied into
the repository.  There are 23 `.das` files (2 Aedan + 21 Hero); all 23 parse.

### GFF4 reader correction found by the saves: fixed tlkString layout

A fixed-struct `tlkstring` (field type 17) is 8 bytes: a uint32 talk-table
strref followed by a uint32 **data-relative pointer** to the UTF-16 string
(0 and 0xFFFFFFFF mean no text).  The previous readers treated bytes at
`position+4` as an inline string length, which happened to look empty on
`.plo` records with a zero pointer but failed on the Aedan player name
(`Aedan` at `data_offset + 0x2F23C`; strref 215786) and on the campaign
strings.  Both `gff4.py` and `gff4.cpp` now resolve the pointer;
`native/tests/gff4_values_tests.cpp` fixture was updated to the real layout.

### Save layout observed in Aedan AutoSave_1 (build 13263, internal 1)

- Root header: `GFF V4.0PC  SAVEV1.1`, 78 struct templates, data offset
  0x25D0.  Sibling `.met`: `GFF V4.0PC  SVMTV1.1`, 1 template.
- Root 16004 `SavegameVersion`: 16007 cheat 0, 16770 build 13263, 16771
  internal 1.
- Root 16000 `SavegameCampaign`: 16014 campaign resource `single player`,
  group list 3 entries, journal, world map (`bhn01al_castle_cousland` /
  `bhn100ar_castle_cousland`), script vars; 16008 story so far; 16006 addins
  19 entries; 16500 world DB 3 id pools.
- Root 16001 `SavegameAreaList`: generic list of ARE1 structs (template 45).
  ARE1 field 1 = area resref, 23 = area object id, 16010 placeables
  (`PLC1`, template 34; fields 3 resref, 4 position, 5 orientation, 23
  ObjectID, 16100 placeable state, 16102 usable, 16201 active, 16222 tag,
  16250 plot), 16011 creatures (CRP1, template 33; 57), 16012 triggers
  (46), 16015 waypoints (33), 16016 area map bytes (113), 16018 rooms viewed
  (10), 16019 sounds (74), 16020 min creature importance (1).
- Root 16002 `SavegamePlayerchar` → 16208 `SavegamePlayerCharChar` (CRP1,
  template 53): 3 template resref `default_player`, 4 position
  `(-37.8555107, -10.0016975, 0.0228390)`, 5 orientation
  `(0, 0, -0.0436196, 0.9990482)`, 23 ObjectID 130, 16255 name tlkstrref
  215786 `"Aedan"`, 16320 appearance (type 15, gender 1, morph empty),
  16951 sound set `ss_pc_mhuman_wise`, 16295 map zoom 1.0, 16296 legend 0,
  16298 time played 81.
- Root 16003 `SavegamePartyList` (PRTY template 62): 16278 party leader 130,
  16270 selected character 130, 16212 money 0, 16400 plot manager
  (`PLMR` template 58) → 16401 plot list of 972 `PLEN` entries (16402 GUID
  string, 16403..16406 four uint32 flag words), 16521 unread codex 5; 50
  entries have nonzero words (all in words 0/1 for this save).
- `.met` SVMT fields: 16511 description, 16800 area name `Castle Cousland`,
  16801 time 81, 16802 level 1, 16803 class 1, 16804 gender 1, 16805 race 3,
  16806 background 5, 16807 name `Aedan`, 16808 save name empty, 16809
  `single player;`, 16810 `SP;`.
- Character XML `Aedan/Aedan.xml` agrees: `PlayerCharacter Name="Aedan"
  Race="3" Class="1" Gender="1" Origin="5" SoundSet="ss_pc_mhuman_wise"
  Level="1"` and equipment slots; Hero has no XML folder file.
- Aedan QuickSave_1 differs at player pos `(-34.4430, -5.7880, 0.0618)`,
  orientation `(0,0,0.6994736,0.7146585)`, time 758, 52 nonzero plots,
  17 rooms viewed; same area/placeable/creature counts.
- Hero saves (21 slots, 1.6–13.1 MB): build 9353/internal 1, 898 plot
  entries (e.g. Slot_1 614 nonzero; Slot_21 630 nonzero), player name
  `Александра`, sound set `ss_pc_fdwarf_sultry`, appearance type 3/gender 2,
  area in the `.das` list `bdn110ar_proving` for sampled slots while their
  `.met` area names are localized (`Лагерь`, `Остагар`, `После коронации`);
  all parse and expose their full area/creature/placeable state.
- `Settings/Profile.dap` (PSAV V1.0, 6 templates): 26000 build 13263,
  26001 initial build 13263, 26002 `default`, 26003 one profile struct
  (account `default`, achievement data/list, addin tokens), 26100 19 addin
  entries (name/shown/enabled/token/user), 26101 9 offer entries.  It holds
  no character or save-slot references; the per-character XML sits beside the
  character folder (Aedan has one, Hero does not).  We did not overwrite or
  edit it.

### Reader / tools / viewer

- Python `savegame.py` and native `savegame.{hpp,cpp}` decode the same model:
  version, campaign, player, party/plot flags/codex, area placeables,
  creatures, waypoints, triggers/map/rooms/sounds, `.met`, and `Profile.dap`.
- `native/tools/dao-save.cpp` prints canonical lines or `--summary`;
  `native/tools/compare_savegame.py` compares Python/native output line for
  line.  On the four sampled saves (Aedan Auto, Aedan Quick, Hero Slot_1,
  Hero Slot_21) it reports 1,129 / 1,131 / 11,011 / 12,810 identical lines and
  0 mismatches.
- `dao-area-view --load-save <savegame.das>` seeds area, player position and
  yaw, placeholder player template from the saved sound set (race/gender),
  saved plot words, and door open/locked/useable state from saved placeables
  matched by template resref + position.  Loading Aedan AutoSave renders the
  Castle Cousland room with the player at `(-37.9,-10.0)` and logged
  `save: build=13263 area=bhn100ar_castle_cousland player='Aedan' ...`.
  Saved creature state is parsed but the viewer still spawns creatures from
  the ARE; overlay/hiding dead creatures is next.
- Tests: Python `tests/test_savegame.py` (skips the real corpus check when
  saves are not mounted) and native `native/tests/savegame_tests.cpp`
  (`savegame` ctest).  Full validation: ctest 43/43, pytest 472 passed/17
  skipped with saves mounted, compare_savegame 4/4 0 mismatches,
  compare_plot_table 1193/0, compare_dialog limit 50 0, compare_cutplay
  limit 10 0.

### Creature-state application and patch save writer (phase 45.3)

- **Saved creature rows applied in the viewer:** the ARE and save both list 57
  creatures for Aedan's Castle Cousland save, but the orders differ and most
  saved creature `Tag` fields are empty.  Matching by nonempty tag first, then
  template resref + exact position (within 0.01 m), then nearest same-template
  row restores position, orientation and `SavegameObjectActive` for 57/57
  rows.  The area's initial active flags already agree (18 inactive).
- **Save writer (`patch_save_bytes` / `write_save`):**
  - The first serializer patches gameplay values into an existing GFF4 save
    buffer using the parsed template field offsets and `Struct.position`
    values.  It preserves the base save's templates, string blocks, untouched
    campaign/world/journal data and layout byte-for-byte.
  - Patched fields: player position (CRP1 field 4, vector3f), orientation
    (field 5, quaternionf), active (16201), appearance type/gender; party
    leader/selected/money; plot flag words 16403..16406 for each matching GUID;
    placeable state (16100), usable (16102), active (16201), plot (16250); and
    creature position/orientation/active/plot/rank/group/team fields.
  - Note: save template 33 (CRP1) has no 16251/16252 health fields (its
    16209 stats pointer is null for most ambient creatures); health is not a
    persisted field there and is not claimed as patched.
  - The sibling `.met` is copied unchanged by `write_save`.  Changing strings
    (name/tag lengths) or adding plot/area entries is not supported yet.
  - Identity check: `patch_save_bytes(base, read_save(base)) == base` for all
    four sampled real saves in both Python and C++ (compare_savegame checks
    byte-identical output).  A mutated model round-trips the changed player
    pose/flag/placeable/creature values in the Python test.
- **Viewer `--save-out <path>`:** at the end of an interactive run seeded with
  `--load-save`, writes the patched save (player current position and yaw,
  persisted plot words, door open/locked/useable state mapped to placeable
  state, sibling `.met` copied).  Verification: loading Aedan AutoSave with
  `--at -30 5 0 --save-out native/build/scratch/aedan_saved_out.das` wrote
  359,404 bytes; `dao-save --summary` on the output shows
  `pos=(-30,5,0.00912002)`, 972 plots, 56 placeables, 57 creatures and the
  copied `.met`.  No user save or Settings file was touched.
- **Validation:** ctest 43/43; pytest 473 passed / 17 skipped;
  compare_savegame 4/4 with byte-identical patch check; compare_plot_table
  1193/0; compare_dialog limit 50 0; compare_cutplay limit 10 0.

### Save-slot discovery, character XML, and menu loading (phase 45.4)

- **Character XML (`CharacterXml`):** `Aedan/Aedan.xml` is a
  `PlayerCharacter` element whose attributes match the save metadata
  (`Name=Aedan`, `Folder=Aedan`, `Race=3`, `Class=1`, `Gender=1`,
  `Origin=5`, `SoundSet=ss_pc_mhuman_wise`, `Level=1`, `XP=0`, `XPNeeded=1`,
  `MaxHealth=140`, `Platform=PC`, portrait/avatar filenames) plus
  `EquippedItems`, talent/skill/stat lists.  Hero has no character XML file;
  the `.met` name (`Александра`) is the fallback display name.
- **Discovery (`discover_save_slots` / `discover_document_saves`):** reads
  `Characters/<folder>/` (optional `<folder>.xml` or first `*.xml`) and
  `Saves/<slot>/savegame.das` + optional `.met` read-only, sorted by character
  folder then save folder.  On the user's Documents tree it finds 2 Aedan
  slots (both with XML) + 21 Hero slots (none with XML) = 23 slots.
  Canonical projection has 3 `CHARACTER` lines + 23 `SLOT` lines = 25 lines,
  matching Python/native exactly (`compare_saves_discovery.py`: 0 mismatches).
- **Tools:** `native/build/dao-saves <documents>` prints the canonical lines;
  Python oracle exposes `discover_save_slots`, `discovery_canonical_lines`,
  `CharacterXml.parse_text`, `parse_character_xml`.
- **Game shell:** `dao-game --load-save <savegame.das>` bypasses New Game and
  launches `dao-area-view --load-save <path>`; `dao-game --documents <dir>`
  (or `DAO_DOCUMENTS` env) discovers saves and the menu's Load Game row launches
  the newest save (by `.das` write time) with status `Load Game:
  <Character>/<Slot>`.  Dry-run verified with Aedan AutoSave:
  `would run ... --load-save ... --rooms --props --interactive ...`.  There
  is still no multi-slot load UI/selection screen; the menu picks one newest
  slot.
- **Validation:** ctest 43/43; pytest 475 passed / 17 skipped;
  compare_savegame 4/4 byte-identical patches; compare_saves_discovery 25/25
  lines (0 only/mismatch); compare_plot_table 1193/0.

### Portable saves (phase 45.5)

- **Portable default:** tools resolve the Documents-shaped save root as
  `<reimplementation root>/saves` (walking up from the source/executable to the
  directory holding `PROJECT_STATE.md`; if installed without that marker, the
  fallback is `saves` beside the executable).  `DAO_SAVES` overrides the whole
  root; `DAO_DOCUMENTS` and `--documents` override it for `dao-game`;
  `--documents` overrides it for `dao-saves`.  Layout is
  `saves/Characters/<character>/<character>.xml` plus
  `saves/Characters/<character>/Saves/<slot>/savegame.das(.met)`, matching the
  original Documents tree so the existing readers/XML/`.met` logic works
  unchanged.  `.gitignore` excludes `saves/`, `*.das`, `*.das.met` (saves are
  never committed).
- `dao-saves` with no argument lists the portable root; `dao-saves --print-root`
  prints it.
- `dao-save <source.das> --portable-slot <character>/<slot>` imports/writes a
  patched save into the portable tree, copies `.met` and copies the character
  XML when the  source is under `Characters/<character>/`.
- `dao-area-view --load-save <base> --save-slot <character>/<slot>` writes
  runtime state (player pose, plot words, door states) directly into the
  portable tree, copies `.met`, and adds `<character>.xml` when missing.
- **Verification** (using `DAO_SAVES=native/build/scratch/portable_test`, so the
  project's real `saves/` stayed untouched): imported Aedan AutoSave with
  `--portable-slot Aedan/AutoSave_1` -> byte-identical 359,404-byte save,
  copied `.met`, copied `Aedan.xml`; `dao-saves --portable` reports 2 slots and
  `CHARACTER Aedan 1 ...`; a viewer run with `--save-slot Aedan/Manual_1` writes
  `pos=(-30,5,0.00912002)`; `dao-game` with no `--documents` discovers the
  portable root (2 slots, Load Game target `Aedan/Manual_1` in the test root).
  Existing saves in the Proton Documents tree were not copied or modified;
  `dao-save <existing> --portable-slot ...` imports them on demand.  A future
  launcher can choose between portable and installed Documents via these
  overrides.
- **Validation:** ctest 43/43; pytest 477 passed / 17 skipped;
  compare_saves_discovery 23 slots / 25 lines (0 mismatches);
  compare_savegame Aedan 1,129 lines + byte-identical patch.

### Save/load select screen layout from `saveload.gfx` (phase 45.6)

- **Movie data:** `saveload.gfx` is a 1024x768, 99-frame GFX movie with six
  `stop()` scenes (frames 1/20/40/60/81/99 = Save / Load / LoadEmpty /
  SelectHero / SelectHeroEmpty, `SaveLoad.as::UpdateScene`).  The Load scene
  (timeline frame 40, zero-based index 39) has root clips:
  `SaveDetails_mc` at (517,75), `ScrollingSaveList_mc` at (4,87) with a
  500x431 scroll viewport, `LoadHeader_mc` at (617,25), and the button group.
  The save list item is `bu_savefile_m` (500x28 highlight image
  `SaveLoad_I16`, item height 30, spacing 0); its text field is 18 px
  (`$TitleFont`, right aligned) and the row label comes from engine
  `SaveLoad.SaveFileList.<i>.Name`.  Details: screenshot thumbnail at (529,87)
  410x231 (`SaveDetails_mc/Screenshot_mc/ScreenGrab_mc`), class icon at
  (915,325) 24x24, player name right-aligned at x909 y329 (`#ffffff` in the
  movie), metadata labels x529 y372/399/426 (`$BodyFont` 14) and right-aligned
  values ending at x939, story text field at (526,455) width ~412 height 145
  (`$TitleFont` 14), and header title right-aligned at x937 y27 (`$TitleFont`
  24, `#ceb874`).  Button rollover shapes give rects: Switch Character
  (92,619)-(492,670), Load Game (533,619)-(933,670), Delete Save
  (485,655)-(741,701), Cancel (725,655)-(981,701).  Art IDs match
  `SaveLoad_I4`/`SaveLoad_IB` for the wide buttons, `Login_I62`/`Login_I66`
  for the split buttons, `SaveLoad_I16` for the selected row and
  `DefaultClassIcon` for the icon.  `SaveFile.as` populates the right panel
  from `SaveFileList.<i>` fields `Name`, `Slot`, `Area`, `TimePlayed`,
  `LastPlayed`, `Story`, `ClassID`, `Screenshot`; `SaveLoad.as` localizes
  `Load Game` (169422), `Switch Character` (336195), `Delete Save` (336200),
  `Cancel` (325484), `Location` (363234), `Time played` (336197), `Last played`
  (336196), `No saves` (336199) and reads `SaveLoad.CurrentHero`.
- **Baked art (`native/tools/bake_save_menu.py`, also called by
  `bake_menu.py --mode start`):** `save_bg.rgba` (1920x1080 title landscape
  with StartButtons/Logo/Cloud/Login hidden), wide/split normal+hover button
  art, the 500x28 row highlight, class icon and default screenshot fallback.
  The selected slot's real `screen.dds` in the save folder is decoded through
  the native DDS reader when present.
- **Runtime (`native/src/ui/save_menu.cpp`, `dao::ui::SaveMenuRenderer`):**
  renders the 1024x768 layout centred at native 1:1 scale on 1920x1080
  (offset 448,156) over a heavily darkened backdrop (movie uses a gradient
  scrim; the supplied retail screenshots calibrate the runtime scrim to a
  0.30 multiplier).  The same renderer accepts a supplied paused-game
  backdrop; the main-menu path uses the baked `save_bg` plate.  `dao-game`
  now opens this screen from `LoadGameButton`; Up/Down (or W/S) selects a
  slot, Left/Right/Tab/A/D cycles characters (`Switch Character ...`),
  Enter/Space loads the selected slot (`--load-save` path into the viewer),
  Esc returns to the main menu, Delete reports not wired.  `--load-menu`
  starts on the screen and `--focus <clip>` chooses a menu row for headless
  testing.  Slot rows sort newest first, so Aedan's `QuickSave_1` precedes
  `AutoSave_1`; slot labels follow `SaveFile.as` formatting (`Quick Save (1) -
  Castle Cousland`, `Auto-save (1) - Castle Cousland`, manual slots `Save (N)
  - <custom name or area>`); time played is formatted `H:MM:SS` and Last
  played comes from the save file mtime formatted `H:MM AM/PM, DD/MM/YYYY`.
- **Verification:** headless screenshot
  `SDL_VIDEODRIVER=dummy ./native/build/dao-game "$ROOT" --menu
  native/build/menu/title --focus LoadGameButton --activate --documents
  "$DOCS" --software --frames 2 --shot native/build/scratch/save_select_flow.bmp`
  opens the layout via the real menu button-flow; `--load-menu --activate
  --dry-run` prints `Load Game: Quick Save (1) - Castle Cousland -> area
  bhn100ar_castle_cousland` and the viewer `--load-save` command; portable
  save root test (`DAO_SAVES=scratch/portable_test`) lists the two imported
  slots.  Layout compared against the supplied main-menu and in-game
  reference screenshots: two-column geometry, title, list, thumbnail,
  metadata, story and buttons match; remaining differences are the runtime's
  FreeType serif metrics vs the GFX font (story wraps slightly differently)
  and the flat scrim vs the movie's gradient fill.
- **Limits:** the in-game pause menu itself is not wired in the viewer yet;
  `SaveMenuRenderer::render` already takes a backdrop for that path.  Delete
  Save confirmation and the character-select scene are not wired; the screen
  cycles available characters instead.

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
