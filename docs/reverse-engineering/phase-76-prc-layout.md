# Phase 76 — Retail Downloadable Content (PRC) layout facts

## Reference and source data

- Reference screenshot: `native/build/scratch/downloadble.jpeg` (journal
  Downloadable Content tab, Return to Ostagar selected).
- The journal Content tab lists **AddInItems** under the group heading
  **Active Content** (core_en-us.tlk 386267), not OfferItems. `Addins` holds
  19 manifest items; sorted ascending `Priority`, then UID, they produce the
  visible retail order, including the clipped bottom entries below the fold:
  Warden's Keep (1, DAO_PRC_NRX_1), Blood Dragon Armor (1,
  DAO_PRC_PROMO_ME), The Stone Prisoner (100, DAO_PRC_CP_2), Golem's Might
  (for Origins) (100, DAO_PRC_GIB_DAO), Witch Hunt (100, DAO_PRC_STR),
  Dragon Age: Awakening (110, DAO_PRC_EP_1), Return to Ostagar (200,
  DAO_PRC_CP_1), Feastday Gifts (300, DAO_PRC_CP_3), Feastday Pranks (302,
  DAO_PRC_CP_7), Golem's Might (for Awakening) (450, DAO_PRC_GIB_EP1),
  The Darkspawn Chronicles (500, DAO_PRC_DRK), Blightblood (for Origins)
  (501, DAO_PRC_DRK_DAO), Witchcraft (for Origins) (501, DAO_PRC_STR_DAO),
  Blightblood (for Awakening) (502, DAO_PRC_DRK_EP1), Witchcraft (for
  Awakening) (502, DAO_PRC_STR_EP1), Leliana's Song (510, DAO_PRC_LEL),
  Battledress of the Provocateur (for Origins) (511, DAO_PRC_LEL_DAO),
  Battledress of the Provocateur (for Awakening) (512, DAO_PRC_LEL_EP1),
  The Golems of Amgarrak (595, DAO_PRC_GIB).
- Each AddIn manifest carries the same display fields as OfferItem:
  `Title`, `Description` (DefaultText plus `en-us` CDATA with CRLF),
  `Publisher`, `ReleaseDate`, `Size`, `Image`, `Version`, `GameVersion`.
  Sampled manifest SHA-256: `Addins/dao_prc_cp_1/manifest.xml`
  `83d2b800f6a2d5bd22aff7624bcba12eadffe38bbbdfe6b73a3f916d5de3fd74`,
  `Addins/dao_prc_ep_1/manifest.xml`
  `b2523582fe54e1e86a922c7425deca88ea0dc364e5ec6dc61ce9a11a49b89a01`,
  `Addins/dao_prc_nrx_1/manifest.xml`
  `b84148900b44c0bc9d549496e712ee29b7c0358770b7b90da6cf60b6a1f52466`.
  Offer/image sample: `Offers/dao_prc_ocp_1/cp1_module.dds`
  `74050d5601448280f349c0f719ddc05d8c9347a8315fd46736dc4a1b2f6fb633`.
- `<Image>` names map to DDS resources: `cp1_module` -> cp1_module.dds
  (Offers/dao_prc_ocp_1), `gwb_module` -> gwb_module.dds (Addins/dao_prc_nrx_1
  or Offers/dao_prc_onrx_1/module), `shl_module` -> shl_module.dds
  (Addins/dao_prc_cp_2 or Offers/dao_prc_ocp_2/module), `awake_module` ->
  awake_module.dds (resolved through the resource index although no loose
  file was found by filename search), `blood_dragon_armor_module` (Offers/
  DAO_PRC_OPROMO_ME), `gib_module`, `lel_module`, `witch_hunt_module`,
  `dao_prc_drk`, `feastday_gifts_module`, `feastday_pranks_module`.
- Localized label strrefs used by the detail pane and list: `Active Content`
  386267, `Status:` 378294 (also 398200), `Enabled` 381983, `Created by:`
  378261, `Release date:` 378262, `Information:` 378263, `Installed.`
  395939.
- `journal.gfx` frame 98 PRC layout: `ScrollingPRCWindow_mc` root (96,176)
  with a scaled Viewport mask (shape 300 bounds 7599×9720 twips) and
  Scrollbar at x469; `ContentPRC_mc` (543,108) contains `OfferDetails_mc`
  (offset -1,0), whose container places: thumbnail sprite 423 at ~(3,0)
  scaled 4.714× of a 560×560 shape = 132×132 stage px; title
  `OfferDetailsLabel_mc` at (133,1) relative container; status rows around
  y101.6/104 stage; Publisher/Sizes/ReleaseDate labels at y135..190;
  `InformationLabel_mc` at y216 and `InformationDetails_mc` at y240; the
  shared Scrollbar at x346 relative OfferDetails (=888 stage). The rendered
  port uses pane origin (547,110), title x680/y111, status y212, created
  y268, release y295, Information y326, description y350, and scrollbar
  (888,108). Description text includes literal `Includes:` lines and `* `
  bullets; the retail viewport shows all three Return to Ostagar bullets
  before the following paragraph and has a red `Enabled` status, Electronic
  Arts publisher, and date `29/1/2010` (zero-stripped from manifest
  `29/01/2010`). Balance/Add Points/Buy Content are server-point-of-sale
  controls and intentionally not drawn.
