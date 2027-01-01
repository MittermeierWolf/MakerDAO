# Phase 165 — Chargen preview wears the origin/class starting outfit

## What changed

- `content/origins.hpp/.cpp`: added
  `chargen_outfit_template(manager, race, class_id, background)`. It reads
  `background_defaults.gda` (the same 13-row table used by the origin picker),
  looks up the exact row id `race*1000 + class_id*100 + background`, and
  returns its `default_*.utc` template when it resolves.
  - Row id encoding (already documented in phase 56): race 1 dwarf / 2 elf /
    3 human; class 1 warrior / 2 mage / 3 rogue; background 1 Dalish /
    2 Commoner / 3 City / 4 Magi / 5 Noble.
  - Examples: human noble warrior -> `default_hm_noble.utc`, human noble rogue
    -> `default_hm_noble_r.utc`, human/elf mage -> `default_mage.utc`, Dalish
    warrior -> `default_elf_dal_w.utc`, dwarf commoner rogue ->
    `default_dw_comm_r.utc`.
- `viewer/player.hpp/.cpp`: `build_player_body` gained a trailing
  `equipment_template` argument. When supplied, the template is parsed and its
  `Equip_ItemList` is fed to `world::assemble_body` for the armor/clothing
  pieces, while the selected placeholder UTC still provides race/gender/head,
  skin, skeleton and part variation rules. Missing/unreadable outfit templates
  fall back to the main template's own equipment.
- `dao-game` chargen preview (`update_chargen_portrait`):
  - body cache key now includes class id and background id alongside
    race/gender/preset/morph spec;
  - on a body rebuild it resolves the exact origin/class
    `chargen_outfit_template` and passes it to `build_player_body`.
  - Outfit lookup runs only on `body_changed`; portrait-slider traffic does not
    re-read the table or rebuild the body.
- `dao-chargen-shot`: same outfit resolution in `refresh_portrait`, class/
  background in the portrait key, and `DAO_CHARGEN_OUTFIT_DEBUG=1` logging.
  Added env-gated `DAO_CHARGEN_OUTFIT_PROBE=1` shots:
  `outfit_probe_mage`, `outfit_probe_rogue`, `outfit_probe_rogue_female`
  (restores the default human noble warrior flow when off).

## Evidence from real install

`background_defaults.gda` resolves all 13 shipped rows (no `0000` placeholder
rows). Probe output:

```
outfit probe mage: class=2 bg=4
preview outfit: race=3 class=2 bg=4 template=default_mage.utc
outfit probe rogue: class=3 bg=5
preview outfit: race=3 class=3 bg=5 template=default_hm_noble_r.utc
preview outfit: race=3 class=1 bg=5 template=default_hm_noble.utc
```

- Human noble warrior (`default_hm_noble.utc`): preview changed from the
  placeholder `ltr` leather set to the noble `rlr` ornate armor (dark quilted
  cuirass, silver-embossed pauldrons, leather cross-straps/belt, leather
  tassets, knee guards, strapped brown boots) — matching the reference
  warrior-noble screenshot much more closely.
- Human mage (`default_mage.utc`): complete long apprentice robe with shoulder
  mantle, patterned sleeves, front sash/tabard, belt and shoes; 39,003 lit
  preview pixels, no missing meshes.
- Human noble rogue (`default_hm_noble_r.utc`): complete dark leather bodice,
  shoulder guards, bracers/gloves, tasset skirt and tall boots; 27,748 lit
  preview pixels.
- Human female rogue: complete body with rogue leather outfit (no missing
  torso/limbs); 29,574 lit preview pixels.
- Vision checks on all four confirmed complete head/torso/arms/hands/legs/boots
  with no detached or missing geometry and no misplaced weapons (weapons/shield
  items are ignored by `table_candidates`, which only resolves armor/clothing
  body parts).

## Tests

Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
passed / 20 skipped.

## Notes

- `default_*.utc` are chargen preload templates with `Appearance_Type 2` (Elf)
  and `Gender 1`; they are used here **only** as `Equip_ItemList` outfit
  sources. The visible race/gender/head continues to come from
  `player_placeholder_<race>_<gender>.utc`, so no elf-bodied human or male-bodied
  female regression is introduced.
- Equipped weapons are still not attached to the chargen paperdoll; the
  reference screenshot shows a sheathed sword on the noble. That can reuse the
  Prop01/Prop02 socket logic from gameplay (`spawn_equipped_weapons`) in a
  follow-up.
- The stone-chamber background behind the 3D preview in retail is still the
  plain dark stage; also an open fidelity item.
