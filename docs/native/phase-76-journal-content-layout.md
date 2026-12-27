# Phase 76 — Journal Downloadable Content layout fidelity

## What changed

The phase 75 Content tab was a first pass built from OfferItems in the
parchment list style. Comparing with the original `downloadble.jpeg`
reference showed the retail screen is different:

- **Active Content list from AddInItems.** The list now shows the 19 active
  `AddInItem` records (not the 9 `OfferItem` records) in ascending priority
  then UID order, under the localized **Active Content** banner (TLK 386267).
  With the shipped manifests this reproduces the reference order exactly:
  Warden's Keep, Blood Dragon Armor, The Stone Prisoner, Golem's Might (for
  Origins), Witch Hunt, Dragon Age: Awakening, Return to Ostagar, Feastday
  Gifts, Feastday Pranks, Golem's Might (for Awakening), The Darkspawn
  Chronicles, Blightblood (for Origins), Witchcraft (for Origins), Blightblood
  (for Awakening), Witchcraft (for Awakening), Leliana's Song, then
  Battledress entries and The Golems of Amgarrak below the fold.
- **Compact PRC list rows.** `JournalListRow::Kind::ContentGroup` /
  `ContentEntry` use 18 px rows, showing 16 entries in the 331 px parchment
  viewport, centered title text, and a dark olive selection band with white
  text (the quest/codex strip art is not used there). Keyboard/mouse
  selection, group collapse and the dynamic scrollbar are unchanged.
- **OfferDetails reading pane matching journal.gfx.** The right pane is
  rendered at the GFX OfferDetails coordinates: 132×132 DLC thumbnail at
  (547,110) with a thin dark frame, title at (680,111), Status at y212 with
  the value **Enabled** in red (TLK 378294/381983), Created by:
  (378261) with the manifest `Publisher` right-aligned at x889, Release date:
  (378262) with `dd/mm/yyyy` zero-stripped to `d/m/yyyy`, Information:
  (378263), and the wrapped description from y350. Wrapped `* ` lines become
  hanging-indent asterisk bullets with continuation indent 12 px. Thin
  horizontal rules separate Status, Created by and Release date. The
  description viewport is 342×272 and scrolls with the existing wheel/key
  path and right scrollbar at x888, y108.
- **Per-DLC icon images.** Catalog `ContentItem` now also carries the
  localized `Image` field; `build_content_tab` copies the AddIn image name,
  publisher, release date and description into the Journal row. The renderer
  resolves `<Image>.dds` through `ResourceManager` (covering loose
  `Addins/`, `Offers/` and packaged resources) and decodes/caches the DDS via
  `dao::render::parse_dds` + `decode_rgba8`; each AddIn's own image is used
  (e.g. `cp1_module` for Return to Ostagar, `gwb_module` for Warden's Keep,
  `feather...`/Feastday gift and prank images, `awake_module` for Awakening).
- Add/Buy content balance and buttons remain intentionally omitted (the
  BioWare Points store servers are gone).
- Catalog parity output adds the new `image` column to both
  `dao-content-catalog` and `compare_content_catalog.py`; fixtures/tests cover
  the new field and the Active Content builder.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48; `.venv/bin/pytest -q` 504 passed / 17 skipped; ruff clean on touched
  Python files.
- `compare_content_catalog.py` vs `dao-content-catalog`: 0 differences for
  all 28 items (19 addins, 9 offers), including descriptions, metadata and
  image names.
- Headless 1920x1080 loaded-save checks:
  - Content tab opens with Active Content and Warden's Keep selected in the
    dark olive band; right pane shows its keep/waterfall thumbnail, title,
    red Enabled, Electronic Arts, 3/11/2009, Information paragraph with
    `(1)`/`(2)` inline content.
  - Six Down presses select Return to Ostagar: helmet thumbnail, title,
    Status: Enabled (red), Created by: Electronic Arts, Release date:
    29/1/2010, Information paragraph, and all three `Includes:` asterisk
    bullets fully visible with hanging indents; the following paragraph is
    below the fold and scrolls.

## Remaining

- DLC offer startup / Stone Prisoner active quest landed in phase 81
  (`shl000pt_main` `SHL_INSTALLED` -> Premium Content / Sulcher's Pass); the
  open-book bookback.gfx frame and exact blood timeline also landed there.
  Tag-driven rich-text emphasis and styling landed in phase 77
  (`docs/native/phase-77-journal-rich-text.md`), and wide UTF-8 FontFace
  glyphs in phase 79. The zoomed retail reference text is plain (no
  underlined links).
