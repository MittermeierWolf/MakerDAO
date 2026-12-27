# Phase 77 — Journal rich-text emphasis and formatting

## What changed

- **Rich-text parser and wrapper.** New header-only
  `native/include/dao/ui/rich_text.hpp` parses talk-table markup into plain
  text plus per-character styles instead of stripping it. `<emp>`, `<b>`,
  `<strong>`, `<title>` and `<bodytitle>` are bold; `<desc>`, `<i>`, `<em>`,
  `<attrib>` and `<excerpt>` are italic; `<u>`/`<underline>` are underlined;
  `<center>` marks centered paragraphs. `<summary>...</summary>` blocks stay
  skipped in reading panes, HTML entities decode as before, CRLF/tabs
  normalise, and unknown/self-closing tags are dropped. `wrap_rich_text`
  wraps paragraphs by word and keeps style runs intact across line breaks.
- **Styled drawing.** Journal description drawing now uses a styled-line
  renderer: bold is a one-pixel double strike, italic a per-row horizontal
  shear, underline a solid line under the span, and centered paragraphs are
  centered within the reading-pane width. Both the generic quest/codex/
  conversation pane and the Content tab description (including `*` bullets)
  use it, so `<emp>`, italic attribution (`<attrib>`/`<title>`), and content
  bullets render as styled spans. The shipped GFX fonts have no separate
  bold/italic faces, so the runtime synthesises those styles.
- **Scroll bounds** use the same rich-text wrapping line counts for the
  generic right pane and the PRC body.
- **Tests:** hermetic parser/wrapper coverage in `journal-menu` checks tag
  mapping (`<emp>` bold, `<desc>`/`<attrib>` italic, `<title>`/
  `<bodytitle>` bold, `<u>` underlined, `<center>` centered), summary
  skipping, entity decoding, CRLF handling, and style preservation when a
  bold phrase wraps.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48; `.venv/bin/pytest -q` 504 passed / 17 skipped; ruff clean.
- Headless 1920x1080 loaded-save checks:
  - Codex Highever reading pane shows the article and an italic attribution
    ending with the bold title `Ferelden: Folklore and History`, without
    overlapping lines or chrome (stain contrast unchanged from before).
  - Downloadable Content → Return to Ostagar still shows the thumbnail,
    metadata, wrapped Information paragraph and all three hanging-indent
    `Includes:` bullets after switching to rich-text rendering.

## Remaining

- Automatic underlined proper-name links in Content descriptions were checked
  against the zoomed retail `downloadble.jpeg`: the reference text is plain
  with no underlines, so none are needed.
- `<FirstName/>`/`<DogName/>` token substitution landed in phase 78
  (`docs/native/phase-78-journal-tokens.md`); UTF-8 FontFace glyph coverage
  landed in phase 79 (`docs/native/phase-79-font-unicode.md`); codex unread
  highlights and updated/completed subplot bullets landed in phase 80;
  bookback.gfx chrome and DLC offer startup landed in phase 81; only the
  retired-server store flow remains out of scope.
