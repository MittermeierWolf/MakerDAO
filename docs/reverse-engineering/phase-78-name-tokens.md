# Phase 78 — Name token facts in shipped talk tables

Extraction (read-only, both talk tables):
`packages/core/data/talktables/core_en-us.tlk` and
`modules/single player/data/talktables/singleplayer_en-us.tlk` contain
`<FirstName/>` 161 times and `<DogName/>` 66 times, plus one
`<CurrentCharacterName/>` (core strref 5000647), `<SelectChar1..4/>` tutorial
tokens and 15 skill-description `<name/>`/`<guitypename/>` tokens. Individual
examples:
- core 274525: "assassinate Alistair and `<FirstName/>`. One failed attempt
  later..." (dialogue).
- core 371100: "Restriction: Only `<DogName/>`" (tactics).
- core 274859 (`cod_cha_howe` flag 4, codex Characters): "Howe died at the
  hands of `<FirstName/>` in Denerim."
- core 299977 / 370716 codex excerpts use `<bodytitle>`/`<excerpt>` markup,
  handled by phase 77 styling.

DAOLib's `dao::tlk::Resolve` documentation records that the game's screens
replace these tokens (hero/dog names, bound keys) when resolving talk-table
strings; tokens the game does not know are left as they are
(https://whocares66-dev.github.io/DAOLib/api/tlk.html). The dog's default and
fixed name in Origins is `Dog`. Our journal builder substitutes `<FirstName/>`
and `<CurrentCharacterName/>` with the current hero name and `<DogName/>` with
`Dog`; non-ASCII/empty hero names use the existing `Player` fallback until
FontFace supports a wider glyph range. Unknown self-closing tokens remain
stripped by the rich-text parser.
