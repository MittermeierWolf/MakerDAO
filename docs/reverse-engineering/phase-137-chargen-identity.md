# Reverse-engineering — Chargen identity / head presets (phase 137)

## chargenmorphcfg.xml

Resolved from the install read-only; SHA-256 of the payload:
`f8c97983502ee447a7c293e839fb22a418a0c63e8391bca9e711e0dd5482c541` (16,017 bytes).

Sections under `<morph_config>`: `<heads>`, `<hairs>`, `<beards>`, `<hair_colors>`,
`<skin_colors>`, `<eyes_colors>`, `<eyes_makeup_colors>`, `<blush_makeup_colors>`,
`<lip_makeup_colors>`, `<brow_stubble_colors>`, `<crew_cut_colors>`, `<tattoo_colors>`,
`<tattoos>`, `<skins>`. `<heads>` has six race/gender sections with 9 `<resource name="...">`
entries each:

- `human_male`: HM_CPS_P01..P08.mop, HM_PCC_B01.mop
- `human_female`: HF_CPS_P01..P08.mop, HF_PCC_B01.mop
- `dwarf_male`: DM_CPS_P01..P08.mop, DM_PCC_B01.mop
- `dwarf_female`: DF_CPS_P01..P08.mop, DF_PCC_B01.mop
- `elf_male`: EM_CPS_P01..P08.mop, EM_PCC_B01.mop
- `elf_female`: EF_CPS_P01..P08.mop, EF_PCC_B01.mop

The native loader reads `<heads>` only (presets are wired; hair/beard/color/tattoo
lists are not yet consumed by the appearance UI). `--player-morph` already loads a
`.mop` preset head recipe via `dao::viewer::read_head_morph` / `build_player_body`.

## Hero identity flags

`native/src/viewer/startup.cpp` uses `hero_gender`/`hero_race`/`hero_class` to set the
`64f06db1ed4b49f18df326a0b1c2d06c` computed plot flags: female 259 / male 260, dwarf
261 / elf 262 / human 263, mage 256 / rogue 257 / warrior 258. `hero_class` is also
copied into the interactive context (`hero_class`, field 193) and used by
`interactive_loop.hpp` `member.uses_mana = index == 0 && lower_text(ctx.hero_class) ==
"mage"`, and by `save_snapshot.cpp` (`class_id`: mage 3, rogue 2, warrior 1).
`dao-area-view` previously had no `--hero-name` flag: `current_character_name` came
from the save metadata or the `--character` folder slug. Phase 137 adds `--hero-name`
for fresh games (`load_save_path.empty()`).
