# Phase 79 — UTF-8 / wider FontFace glyph range

## What changed

- **Glyph coverage.** `FontFace` now decodes UTF-8 via `next_utf8_codepoint` and
  rasterises the selected Unicode ranges into its atlas: ASCII 0x20..0x7E,
  Latin-1 Supplement 0xA0..0xFF, Latin Extended-A/B 0x100..0x24F, Greek and
  Cyrillic 0x370..0x4FF, common dashes/quotes/ellipsis 0x2010..0x2027 and the
  Euro sign 0x20AC. Only codepoints the font actually maps are loaded
  (`FT_Get_Char_Index`); missing/out-of-range codepoints keep the `?` fallback
  metric and a non-zero advance. The atlas is packed with the same shelf
  layout as before, now indexed by codepoint instead of ASCII offset.
- **UTF-8-aware measurement and drawing.** `FontFace::text_width`, `advance`
  and `glyph` take codepoints; all software draw loops (journal renderer,
  pause/game menu, save menu, loading screen, HUD vertex text) decode UTF-8,
  so accented Latin and Cyrillic names render instead of collapsing to `?` or
  `Player`. `journal_menu_ops` now falls back to `Player` only for an empty
  hero name; non-ASCII names flow through token substitution unchanged.
- **Tests:** `journal-menu` covers UTF-8 decoding (including malformed bytes),
  `text_width` consistency, a Cyrillic glyph with non-zero width/advance
  (`Иван`), and the out-of-range `?` fallback (`中`).

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48; `.venv/bin/pytest -q` 504 passed / 17 skipped; ruff clean.
- Headless 1920x1080 Content tab render with the enlarged atlas still opens
  and draws the journal correctly (`wide_font.png`); no layout or font-size
  regression.
- Tested face `FontFace::load_default(14)` (DejaVuSans) provides U+0418 with
  a real bitmap; the game's `nogard.ttf`/`nogard_text.ttf` cmap also includes
  Cyrillic 0x410..0x451, Latin Extended and common punctuation (fc-query), so
  `Иван`-style hero names draw with the retail fonts.

## Remaining

- Unread codex highlights and updated/completed subplot bullets landed in
  phase 80; DLC offer startup / Stone Prisoner active quest remain open
  journal follow-ups. CJK codepoints are outside the
  selected ranges and game fonts lack them, so they fall back to `?`.
