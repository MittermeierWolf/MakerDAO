# Phase 73 — Journal / Codex fidelity: parchment, codex numbering, live quests/history, collapsing categories

Reference decomp: DAODecomp commit `594ba3be1a8c93af7f4a84696b7559d992bb3d23`
(GOG 1.05.13263.0). Addresses below are that build's.

## Shipped data / hashes

Read-only extraction with `dao_port.resource_manager.ResourceManager(root)`
(GOG install; hashes are SHA-256 of the resolved payload):

| Resource | Container (winner) | Size | SHA-256 |
|---|---|---:|---|
| `journal.gfx` | `packages/core/patch/patch003.erf` | 155,370 | `db25f153d02e2acc22ca1399620e56092642be77de3e6881900f1d75d828b874` |
| `atl_shared_dxt1_dat.xml` | `packages/core/data/guiexport.erf` | 199,806 | `a3f67b400d48bf274b5b5cda8b8875312ac1240b5b64f2d00305d617c529a878` |
| `atl_shared_dxt1_00.dds` | `packages/core/data/chargen.gpu.rim` | 2,097,280 | `29749c100097bf007ff8789ed8ee1986ee91d98b9a0e1f679221ba740857a393` |
| `plottypes.gda` | `packages/core/data/2da.erf` | 1,212 | `8596c50919d2d0fc4a35d22bef3d70e74027515c91ece99ad0659d3a52d6449e` |
| `script.ldf` | `packages/core/patch/patch003.erf` | 306,005 | `d402eed2c4b0f9726a7c5f81b3ee3e18f62eef3bfda030f4f5be9f204c96ce47` |
| `core_en-us.tlk` | `packages/core/data/talktables/` (loose) | — | `7b7ab607fe7f482719ad68ecd855927fa7e7dfd794f78c2aa8adb825f4a21909` |
| `singleplayer_en-us.tlk` | `modules/single player/data/talktables/` | — | `779e8e0603ce9dd0e4305f2b803cb335f826995807b0fa7de9a1a12487f89965` |

Atlas regions used by the journal baker (all in `atl_shared_dxt1_00.dds`):
`dxt1_paperspice.png.dds`, `dxt1_paperfold.png.dds`,
`dxt1_bgArt_journalR_75%.dds`, `dxt1_bgArt_journalL_75%.dds`,
`dxt1_bllood1_75%.dds`, `dxt1_bllood2_75%.dds`,
`dxt1_charrecblood04_crp.dds`, `dxt1_charrecblood03.dds`,
`dxt1_charrecblood02.dds`, `dxt1_spells_blood3_crp.dds`.
`journal.gfx` images 15/16 (`bgArt_journalR/L`) are white-matted watermark art
(mean RGB ~246/243/237); they are meant to be multiplied over the aged
parchment ground, not drawn opaque. Phase 73 initially filled that ground with
shared-atlas `paperspice`/`paperfold` crops and manually placed atlas blood
crops; phase 81 superseded that approximation: `bookback.gfx` frame 25 supplies
the real open-book pages/cover, and `journal.gfx` sprite 548 (final frame 156)
supplies the exact two-page blood timeline. See
`docs/reverse-engineering/phase-81-journal-bookback-and-offer-startup.md`.

## Engine behaviour (DaoDecomp facts)

- `PlotManager::RunPlotScript` (`0x0075BEA0`) builds the plot-flag event with:
  string 0 = plot GUID, string 1 = template resref; integer 1 = flag,
  2 = new value, 3 = old value, 4 = `flag > 127`, 5 = entry type; object 0 =
  owner id (`PlotManager.cpp:140-165`). `ScriptVm` previously answered
  `GetEventString`/`GetEventInteger` with empty/0, so plot scripts took no
  branches. Both the Python oracle and C++ VM now expose these maps.
- `PlotManager::SetPlotFlag` (`PlotManager.cpp:932`) calls the plot script when
  `callScript` is true, then applies journal side effects (`:995-1060`):
  - codex types (`IsCodexType` via plottypes.gda) update only when
    `text.HasText()`; tutorial codex types mark `unread = false`.
  - plot entry type 1 updates; `entry type 14 (0xe)` is a plot group
    (`IsPlotGroupType` `PlotManager.cpp:66`).
  - `Journal::UpdateEntry` (`Journal.cpp:1724`) auto-activates the first added
    quest when `activePlot` is unset.
  - `Journal::AddCodexEntry` is called for every codex-type plot when the
    plot table loads; `CodexEntry::SetDescription(index=flag, text, updated)`
    (`Journal.cpp:1293`) stores a per-flag description array. Discovered slots
    concatenate in flag order in the UI (Highever uses slots 0 and 3).
- `Journal::BeginConversationRecord` (`0x006F4A40`, `Journal.cpp:1681`) inserts
  a record at the front and trims to the engine's 25-record cap;
  `AddConversationLine`/`AddPlayerConversationLine` append speaker-name strref +
  line strref (player: speaker 0 + reply flag). Dialogue's line callback now
  records NTRY/RPLY lines exactly like `GameModeDialog`.
- `script.ldf` action 842 is `void SetTrainingMode(int)`; the VM had no case
  for it and `bhn000pt_talked_to` stopped at offset 16820. It is now an
  acknowledged void no-op in both VMs.

## Original new-game codex facts (measured)

- Real new-game save `Characters/Aedan/Saves/AutoSave_1/savegame.das`
  (`bhn100ar_castle_cousland`):
  - `unread_codex` = `cod_hst_highever`, `cod_cha_duncan`, `cod_cha_howe`,
    `cp3_credits`, `cp7_credits`; `QuickSave_1` adds `tut_explore`,
    `tut_plot_map`.
  - active quests = `shl000pt_main` (Offer/Sulcher's Pass; DLC protected) and
    `bhn100pt_father` ("Father's Task", description 34156 "Find Fergus").
  - conversation history = 2 records (19 lines starting speaker 34268/line
    25781; 11 lines starting speaker 34243/line 392432).
  - tutorial plot words are zero in this AutoSave, but the original new-game
    Codex shows Controls entries 284 `tut_explore` ("Exploration"), 290
    `tut_journal` ("Journal") and 297 `tut_plot_map` ("Plot Helpers")
    (`tut_explore` word 3 / `tut_plot_map` word 1 in QuickSave_1). The host
    seeds flag 0 for these three tutorial codex plots at startup.
- Real save `plot_flags` also carry module-randomized side-quest words
  (`lite_chant_rand_*` / `lite_chant_red_zombie`, `den200pt_*`, `pre100pt_mabari`)
  while the saved `journal_active` list contains only `shl000pt_main` and
  `bhn100pt_father`. The saved journal active/completed/unread lists are
  authoritative on load; replaying every stored word through `set_flag` would
  invent unaccepted side quests (observed: Chanter's Board/Denerim rows). Port
  saves written before the journal model have empty journal lists; their words
  cannot recover which flags were journal entries, so Castle Cousland's Human
  Noble starter journal is seeded directly at area entry instead.
- Human Noble starter journal seeded for `bhn100ar_castle_cousland`: an active
  `Father's Task` entry (title `bhn100pt_father` 34157, flag-0 description
  34156, group `bhn_plot_group`) written directly into `journal.active` (NOT by
  pre-setting `bhn100pt_father` flag 0, which the opening dialogue checks and
  updates itself), plus codex flags `cod_hst_highever` bits 0+3,
  `cod_cha_howe` bits 0+2, `cod_cha_duncan` bit 0 so the Codex shows Highever
  126, Duncan 169 and Arl Rendon Howe 176 from the start even if the opening
  conversation is dismissed early.
- Codex group labels are localized TLK strings `296632..296641`:
  Creatures, Items, Magic and Religion, Culture and History, Characters,
  Books and Songs, Notes, News Sheet, Spell Combinations, Controls; type 16
  uses `399130` Quest-Related. `plottypes.gda`'s internal "Codex - ..." row
  names are not the UI labels.
- Codex global index is one 1-based counter across groups in plottypes order,
  each group sorted by `resRef` (not title); verified against the original
  new-game screenshot/user numbers: Highever 126, Duncan 169, Arl Rendon Howe
  176, Controls 284/290/297, Notes credits 250/251.
- Protected V2.2 DLC payloads stay opaque. Their public codex resource names
  from the shipped Offers ERFs are counted as locked placeholders only:
  Culture `cod_gwb_history`..`history4`; Characters `cod_cha_shale`; Books
  `cod_bks_festivalshale`, `cod_bks_wilhelm_journal`,
  `cod_bks_wilhelmletter`, `cod_gwb_sophia_journal`; Notes `celeneletter`,
  `cod_gwb_arland_reign`, `cod_gwb_avernus_journal`,
  `cod_gwb_soldier_letter`, `cp3_credits`, `cp7_credits`, `eamonletter`,
  `empressletter`, `kcc_credits` (verified category totals/indices against the
  original numbers above). They unlock only if a loaded save has unread codex
  names for them; titles/text remain placeholders until DLC payload support.
  (Stone Prisoner's readable V2.0 offer startup is implemented in phase 81;
  the protected V2.2 codex payloads stay opaque.)

## Journal Scrollbar component (phase 74)

`journal.gfx` (hash above) exports the shared Scaleform scrollbar assets:
`Scrollbar` 299 contains `UpArrow_mc` 267 at local (6,0), `Slider_mc` 286 at
(12,29), `DownArrow_mc` 298 at (10,69); `Slider` 286 contains `Track_mc`
`scoll_shaft` 273 at (0,0) and `Thumb_mc` `scrollThumb_m` 285 at (-9,-1).
The natural rendered component is 26x98 px; the movie places it on
`ScrollingQuestList` at stage (469,176) and on `TextDescription` at
(893,144). The list mask (`QuestListMask` 440, shape 300) is 486 px tall
(y 176..662) and the runtime AS stretches the Slider to that height. The
retail Codex screenshot shows the resulting full-height thin gold shaft,
up/down arrow caps and diamond thumb near the top; scrolling to the bottom
moves the thumb to the lower end. The port now renders these four pieces
independently and drives the thumb from list/description scroll; the base
chrome no longer has the baked 98 px placeholder cluster.

`journal.gfx` Scrollbar assets are not encrypted and are covered by the
project's existing no-commit-art rule (only `.rgba`/`.size` outputs under
`native/build/menu`).
