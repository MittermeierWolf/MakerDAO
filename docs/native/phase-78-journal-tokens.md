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
- Empty hero names fall back to `Player`. (Phase 79 widened FontFace to UTF-8
  and Latin/Greek/Cyrillic glyphs, so non-ASCII hero names now render directly
  instead of falling back to `Player`.)
- Hermetic `journal-menu` test covers token replacement in label/title/
  description and the empty-name fallback.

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
- Unread codex highlights and updated/completed subplot bullets landed in
  phase 80; bookback.gfx chrome and DLC offer startup landed in phase 81
  (journal feature-complete apart from the retired store flow).
