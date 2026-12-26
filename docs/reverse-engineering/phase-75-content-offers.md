# Phase 75 — Offer manifest fields for the journal Content tab

## Source data

The Ultimate Edition install has 9 `Offers/*/manifest.xml` documents
(`Manifest Type="Offer"`, one `OfferItem` each). SHA-256 of the loose manifests:

| Manifest | SHA-256 |
|---|---|
| `Offers/dao_prc_drk_o/manifest.xml` | `dd95ac5ee2eac9c661135f717a7cb460172437ffcaaed4377ed89f6d6c8ca6c2` |
| `Offers/dao_prc_gib_o/manifest.xml` | `4762c35e900baa4fb870d66a7c38943b58ca69e85fd79bb1ba9ca4dd5102a40b` |
| `Offers/dao_prc_lel_o/manifest.xml` | `8c8c942b49ac70cfeb1f77390a8e82d87ed759637ff28d98bfd370ab75d9c06e` |
| `Offers/dao_prc_ocp_13/manifest.xml` | `94ea81f30187c66ec9c51814eb498cbbd92a2dbe937e9f0d74004529f741dc09` |
| `Offers/dao_prc_ocp_1/manifest.xml` | `4af413a383a7e21d18bd069601f384cf111e4a3756424d1e64d92eb260e502e2` |
| `Offers/dao_prc_ocp_2/manifest.xml` | `77803669df10e45d722cec27cfc020b93913447ea824cbb08d4ed659035506c9` |
| `Offers/dao_prc_onrx_1/manifest.xml` | `ec89ae98ac0ebb52c296a228b0d193ce6c0d1040b4396b07ee5e29e25112000e` |
| `Offers/DAO_PRC_OPROMO_ME/manifest.xml` | `3b14aae5ac1befda8f86a48f566b38c8bfbf767d0cfc51efae759ada88e7709b` |
| `Offers/dao_prc_str_o/manifest.xml` | `43c81aab42da10e204075b99f625696564179bfaee7636108095e49bb5b918fa` |

Extraction: Python `xml.etree.ElementTree` / the native `dao::xml` parser both
read the manifests read-only; `compare_content_catalog.py` and
`dao-content-catalog` produce identical rows for all 28 catalog items (19
`AddInItem` + 9 `OfferItem`).

## Facts

- Localized fields use `<Title DefaultText="...">` / `<Description
  DefaultText="...">` with per-language children (`<en-us><![CDATA[...]]></en-us>`);
  the English child text is preferred for descriptions and metadata, falling
  back to `DefaultText`. `ElementTree` normalises CRLF to LF, so the native
  parser normalises manifest line endings before storing/emitting values.
- Offer fields present in every shipped manifest: `Title`, `Description`,
  `Publisher` (DefaultText), `ReleaseDate`, `Version`, `GameVersion`, `Size`
  (MB-like integer, `PLACEHOLDER` for Feastday Combo Pack), `Price`, `Rating`,
  `RatingDescription`, `URL`, `Image`, `Type`, `Presentation`, `Priority`,
  `BioWare`, `Format`. The journal uses title/description/publisher/date/size/
  version/game version; sizes in the install are e.g. Warden's Keep 330,
  Stone Prisoner 515, Ostagar 266, Feastday `PLACEHOLDER`.
- Offer priorities in the install: Warden's Keep 1, Stone Prisoner 99, Golems
  of Amgarrak 100, Feastday Combo Pack 100, Return to Ostagar 199, Darkspawn
  Chronicles 503, Witch Hunt 503, Blood Dragon Plate 512, Leliana's Song 513.
  The journal lists offers in ascending priority then title, matching release
  order closely (the exact retail menu sort was not separately dumped).
- Journal label strings in `core_en-us.tlk`: `Downloadable Content` 5000979,
  `Installed Content` 378296, `Status:` 378294 (also 398200), `Installed.`
  395939, `Release date:` 378262, `File size:` 398703, `Required game version:`
  405887.
- `journal.gfx` root frame 98 has `ScrollingPRCWindow_mc` at (96,176) (shared
  Scrollbar at +373 = 469, same list scrollbar x) and `ContentPRC_mc` at
  (543,108) with `OfferDetails_mc` at (-1,0), its scrollbar at +346. The port
  reuses the existing parchment list/reading pane and dynamic scrollbars for
  the Content tab rather than the raw OfferDetails field chrome.
