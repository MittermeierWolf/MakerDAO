# Reverse-engineering — chargen sheathed weapon sockets (phase 166)

- `background_defaults.gda` primary weapon items per outfit template:
  - `default_hm_noble.utc`: slot 0 `gen_im_wep_mel_lsw_lsw` (SetNumber 0,
    primary), slot 1 `gen_im_arm_shd_sml_wdn` (SetNumber 0); slot 0 shortbow is
    SetNumber 1 (secondary set, skipped by `resolve_combat_loadout`).
  - `default_hm_noble_r.utc`: slot 0 and slot 1 `gen_im_wep_mel_dag_dag`
    (two primary daggers).
  - `default_elf_dal_w.utc`: primary longsword `gen_im_wep_mel_lsw_dar` (set 1)
    + shield `gen_im_arm_shd_sml_cln` (set 1), plus set-0 shortbow.
  - `default_mage.utc`: no weapon items.
- `weaponparts.gda` + `bitm_base.gda` resolution (already used by
  `resolve_combat_loadout`) gives sheathed node `Prop10` for the noble sword.
- `cut_weapon_table` mapping matched `gen_im_wep_mel_dgr_*` but shipped generated
  dagger UTIs are `gen_im_wep_mel_dag_*` (e.g. `dag_dag`, `dag_dar`, `dag_drk`,
  `dag_var`), so `dag` must map to `dagger_variation.gda` like `dgr`
  (`w_dgr_dg01a_0.mmh` mesh naming stays `dgr`).
- Weapon bodies are not skinned; they rigidly follow the skeleton socket node
  matrix (`PlayerBody::node_world(socket)`), same as the inventory paper-doll
  (`PaperdollPart::model`). The body and weapon parts share `render_paperdoll`'s
  combined posed bounds so the hilt above the shoulder remains in frame.
