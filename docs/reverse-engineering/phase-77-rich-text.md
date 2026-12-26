# Phase 77 — Journal rich-text markup facts

## Shipped strings

`packages/core/data/talktables/core_en-us.tlk` contains markup tags in its
strings; the journal/codex reading paths encounter at least:
`<summary>` (list summary block, skipped in reading panes), `<emp>` (88
occurrences in core), `<attrib>` (185), `<title>` (122), `<excerpt>` (11),
`<bodytitle>` (8), `<center>` (44), plus `<FirstName/>`/`<DogName/>` tokens.
`modules/single player/data/talktables/singleplayer_en-us.tlk` has `<emp>`
1,506 times, `<desc>` 1,665 (dialogue stage directions), `<act>` 664,
`<title>`/`<attrib>`/`<bodytitle>` codex strings, `<center>` 44 times.

Examples inspected:
- `cod_hst_highever` flag 3, strref 304584:
  `<attrib>--From <title>Ferelden: Folklore and History</title>, by Sister
  Petrine, Chantry scholar.</attrib>` — attribution is italic with the book
  title bold in the literal markup.
- `cod_hst_highever` flag 0, strref 299985 starts
  `<summary>On the Teyrnir of Highever.</summary>\r\nCastle Highever has
  stood...` (the summary is dropped by the reading pane).
- Core TLK strref 369170 contains `<emp>Emissaries</emp>` in a codex entry.
- `Addins/dao_prc_cp_1/manifest.xml` (SHA-256
  `83d2b800f6a2d5bd22aff7624bcba12eadffe38bbbdfe6b73a3f916d5de3fd74`)
  description is plain text with literal `Includes:` / `*` bullets and no
  markup tags.

## Mapping evidence

Dragon Age Toolset Wiki "Plot" (Journal entry section): text can be emphasized
with `<emp>`/`</emp>` and italics with `<i>`/`</i>`
(https://datoolset.net/wiki/Journal_entry). DAOLib API documentation for
`dao::tlk::Resolve` records that the talk tables' markup becomes Flash HTML
the movies show: `<emp>` becomes `<b>` and `<desc>` becomes `<i>`
(https://whocares66-dev.github.io/DAOLib/api/tlk.html). This project therefore
treats `<emp>`/`<b>`/`<strong>`/`<title>`/`<bodytitle>` as bold,
`<desc>`/`<i>`/`<em>`/`<attrib>`/`<excerpt>` as italic, `<u>` as underlining
and `<center>` as centered paragraphs. The game's GFX fonts have no separate
bold/italic files, so the software renderer synthesises bold (1 px double
strike), italic (row shear) and underline lines.

The retail Return to Ostagar details screenshot shows underlined proper names
(Duncan, Dog) even though the manifest description has no `<u>` markup; that
link recognizer is separate from talk-table tags and is not implemented here.
`<FirstName/>`/`<DogName/>` token replacement (hero/dog names) is also still
handled by stripping the token, not resolving the active party names.
