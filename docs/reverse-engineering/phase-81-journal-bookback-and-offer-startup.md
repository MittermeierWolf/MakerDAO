# Phase 81 — bookback.gfx frame, journal blood timeline, Stone Prisoner startup facts

Read-only extraction from the GOG install with
`PYTHONPATH=src .venv/bin/python` and
`dao_port.resource_manager.ResourceManager`; all hashes are SHA-256 of the
resolved payload.

## Shipped resources

| Resource | Winner container | Version | Size | SHA-256 |
|---|---|---|---:|---|
| `bookback.gfx` | `packages/core/patch/patch003.erf` | V2.0 | 29,301 | `57b48c9cff0f056113f12d7e0a7746ba89cd9575a9a2f0f06799f526a76f2ed5` |
| `journal.gfx` | `packages/core/patch/patch003.erf` | V2.0 | 155,370 | `db25f153d02e2acc22ca1399620e56092642be77de3e6881900f1d75d828b874` |

## BookBack open-book background

- `bookback.gfx` has a 1024x768 stage and 51 root frames. Frame 0 starts with
  root depth 3 sprite 5 at (61.4,46.0) with alpha 0, scale 0.88; frames 1..18
  fade/scale it in towards (0,0); frame 19 reaches (0,0) at alpha 1 and frames
  20..29 hold the fully open book. Frames 30+ animate the background away.
  Frame 25 is the settled open-book background used by the journal.
- Root depth 1 is sprite 2 (`BlackBack`) drawing shape 1 as the black screen
  backing. Depth 3 is sprite 5 `Background_mc` -> shape 4 with bitmap id 3,
  external image `BookBack_I3.dds` (1024x768). This single texture contains the
  full open-book cover: leather frame around both pages, gold corner ornament
  at top-left/top-right/bottom-left/bottom-right, central spine/gutter,
  deckled page edges and aged-parchment page grounds. It is the source of the
  right-page outer frame and top-right/right/bottom details.

## journal.gfx static layers over BookBack

Root frame 28 (the settled Current/Completed Quests frame) places, by depth:

| Depth | Character | Content | Blend | Placement |
|---:|---:|---|---|---|
| 1 | 548 | 157-frame blood-reveal sprite | — | (63,47) |
| 17 | 551 | `journalR_75` page watermark (shape549/image15) | multiply | (521,78) |
| 71 | 456 | bottom `printy` divider (shape455/image454) | multiply | (545,654) |
| 73 | 456 | top `printy` divider | multiply | (545,130) |
| 89 | 560 | `journalL_75` list watermark (shape558/image16) | multiply | (100,235) |
| 91 | 557 | left leather panel frame (shape556) | — | (43,42) |
| 120 | 651 | header ribbon + footer crest | — | (65,44), frame override 6 |
| 202 | 654 | right header medallion | — | (436,55) |
| 204 | 657 | left header medallion | — | (64,52) |

`sprite 548` frames 0..156: frame 0 has no blood, blood layers (sprites 542,
545, 547, 539, 537 wrapping white-matted atlas textures `bllood1/2_75`,
`Spells_blood2`, `charRecBlood04`, `charRecBlood02`) are added with multiply
blend and increasing alpha, and frame 156 is the settled full-opacity overlay.
Its depth-1 child shape 535 carries `clip_depth = 4` to mask the depth-2 blood
layer; the other blood layers are unclipped. Using frame 156 over BookBack
reproduces the original left-page edge smear/lower-right spot and right-page
large lower-left wash/lower-right blot without the old manual crop placement.

The `journalR`/`journalL` textures are white-matted artwork
(`dxt1_bgArt_journalR_75%` 310x432, `dxt1_bgArt_journalL_75%` 269x249):
white pixels are 255, 255, 255 so multiply leaves the BookBack parchment
untouched; ink/watercolour pixels darken it. They are not opaque paper fills.

Renderer notes (oracle/tool `dao_port.gfx`): blend modes on timeline
placements apply to descendant shapes; clipped bitmap fills must blend against
the destination canvas (not a transparent intermediate); clip groups render
children over a copy of the canvas before applying the mask coverage. The
earlier per-shape blend-against-transparent path turned multiply layers black.

## Stone Prisoner / DLC offer startup

Readable V2.0 offer resources (not the protected V2.2 Addins payloads):

- `Offers/dao_prc_ocp_2/module/data/designerplots.erf` `V2.0`:
  `plt_shl000pt_main.plo` GUID `83CA726284D348AF92357FBA3C4B63AE`, resref
  `shl000pt_main`, name strref 402878, entry type 1 (quest), priority 1,
  script `shl000pt_main`, parent `gwb_plot_group`. Flags include
  id 0 `SHL_TALKED_TO_FELIX` (strref 402875), id 2
  `SHL_OPEN_HONNLEATH` (402877, ends_plot), and id 8 `SHL_INSTALLED`
  (journal strref 404370).
- `modules/single player/data/designerplots.erf` `V2.0`:
  `plt_gwb_plot_group.plo` GUID `5A5C0ECE5C1243F0AA6C23F172EEE762`, resref
  `gwb_plot_group`, entry type 14, name strref 395092.
- Talk tables: 402878 = "Sulcher's Pass"; 404370 = `<emp>Travel to Sulcher's
  Pass</emp>\r\nJourney to Sulcher’s Pass where a troubled merchant awaits
  with a deal that may just be too good to be true.`; 395092 = "Premium
  Content".
- The offer package also has V2.0 `designerscripts.erf` entries
  `shl000pt_main.ncs`, `module_o_shl.ncs`, `zz_shl_offer.ncs`; the plot's
  script/parent/flag data above is all that is needed for the startup journal
  entry, and the V2.2 Addins equivalents remain untouched.

Observed original save ground truth
(`compatdata/47810/.../Characters/Aedan/Saves/AutoSave_1/savegame.das`):
- `journal_active[0]` = resref `shl000pt_main`, title strref 402878, text
  strref 404370, offer_id empty, group_name `gwb_plot_group`, updated true.
- `journal_active[1]` = `bhn100pt_father` (Father's Task, title 34157, text
  34156, group `bhn_plot_group`, updated true).
- journal field 16510 (ActivePlot resref) = `shl000pt_main`.
- plot flags GUID `83CA726284D348AF92357FBA3C4B63AE` words `(256,0,0,0)`:
  bit 8 set; Warden's Keep `spo000pt_offer` GUID
  `B8E3DAA0A77444499D968713F3D2E48D` words `(0,0,0,0)` (no startup entry).

Conclusion: DLC offer startup seeds only the Stone Prisoner offer's installed
flag (`SHL_INSTALLED`) for a new game; it does not start Warden's Keep or the
other offers, which remains consistent with the original save.
