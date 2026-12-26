# Phase 78 — Journal name-token substitution

## What changed

- `build_journal_menu_state` now resolves the talk-table name tokens in every
  journal list row (`label`, `title`, `description`) across all five tabs
  (including conversation transcripts, codex descriptions and Content offer
  descriptions):
  - `<FirstName/>` -> the current hero name (`ops.player_name`, from the loaded
    save/character metadata or new-game session state);
  - `<CurrentCharacterName/>` -> the same current character name;
  - `<DogName/>` -> `Dog` (the mabari's fixed in-game name in Origins).
- Empty or non-ASCII hero names fall back to `Player`, matching the existing
  conversation-history display fallback while FontFace only rasterises ASCII
  glyphs. `build_conversations` shares the same helper.
- Hermetic `journal-menu` test covers token replacement in label/title/
  description, the non-ASCII fallback and the empty-name fallback.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  48/48; `.venv/bin/pytest -q` 504 passed / 17 skipped; ruff clean.
- Example real data: `cod_cha_howe` flag 4 strref 274859 contains
  "Howe died at the hands of `<FirstName/>` in Denerim."; with a hero named
  `Hero` the journal description now reads "Howe died at the hands of Hero in
  Denerim." instead of dropping the token.

## Remaining

- Automatic underlined proper-name links in Content descriptions were
  investigated against the retail `downloadble.jpeg`: the zoomed reference
  shows plain text (no underlines on Duncan/Dog), so no implementation is
  needed.
- Coloured updated/completed bullets, wider FontFace glyph range beyond ASCII,
  and DLC offer startup / Stone Prisoner active quest remain open.
