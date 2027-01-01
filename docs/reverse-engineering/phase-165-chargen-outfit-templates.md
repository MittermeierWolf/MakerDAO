# Reverse-engineering — chargen preview outfit templates (phase 165)

- `background_defaults.gda` (`packages/core/data/2da.erf`, 13 rows) carries
  `10009` TEMPLATE `default_*.utc` per exact row id
  `race*1000 + class*100 + background`:
  - race: 1 dwarf, 2 elf, 3 human
  - class: 1 warrior, 2 mage, 3 rogue
  - background: 1 Dalish, 2 Commoner, 3 City, 4 Magi, 5 Noble
  - Rows observed: `1102 default_dw_comm_w.utc`, `1302 default_dw_comm_r.utc`,
    `1105 default_dw_noble_w.utc`, `1305 default_dw_noble_r.utc`,
    `2101 default_elf_dal_w.utc`, `2301 default_elf_dal_r.utc`,
    `2103 default_elf_city_w.utc`, `2303 default_elf_city_r.utc`,
    `2204 default_mage.utc`, `3204 default_mage.utc`,
    `3105 default_hm_noble.utc`, `3305 default_hm_noble_r.utc`.
  - `chargen_preload.gda` (15 rows) repeats the same 12 rows plus
    `1000/2000/3000 -> default_player.utc` placeholders, used by chargen asset
    preloading.
- Each `default_*` UTC has `Appearance Data/Appearance_Type = 2` (`Elf` in
  `apr_base.gda`) and `Gender = 1` (male) regardless of filename, plus
  `HeadMorph = ""`; they are preload/outfit containers, not final race/gender
  appearances. Their `Equip_ItemList` is class/origin specific:
  - `default_hm_noble.utc`: shield wdn, longsword lsw, chest/boots/gloves
    `lgt_rlr`, shortbow sbw.
  - `default_hm_noble_r.utc`: boots/chest/gloves `lgt_ltr`, two daggers.
  - `default_mage.utc`: clothing `gen_im_cth_mag_app` + boots `lgt_ltr`.
  - `default_elf_dal_w.utc`: chest/boots/gloves `lgt_dal`, longsword dar,
    shield cln, shortbow.
  - `default_dw_comm_w/r.utc`: chest/boots/gloves `lgt_dus`, two daggers.
  - etc.
- `world::assemble_body` only resolves equipment items whose UTI tag maps via
  `table_candidates` to armor/clothing tables (`arm_*`, `cth_*`, `clt_*` family
  `armor`/`boots`/`gloves`/`clothing`). Weapon/shield items
  (`gen_im_wep_*`, `gen_im_arm_shd_*`) do not produce body parts there, so using
  a preload template purely as `Equip_ItemList` source yields the complete
  armor/clothing outfit without misplaced weapon meshes.
- Combining the selected race/gender placeholder UTC (`Appearance_Type` Human
  15 / Elf 2 / Dwarf 3, correct `Gender` and `PartList`) with the preload
  template's `Equip_ItemList` through `assemble_body(equipment_doc,
  *selected_appearance, selected_gender, ...)` gives the correct race/gender
  body in the correct class/origin outfit.
