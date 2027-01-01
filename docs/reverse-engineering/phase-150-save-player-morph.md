# Reverse-engineering — embedded save player morph (phase 150)

Extracted from the sampled retail save
`native/build/scratch/portable_test/Characters/Aedan/Saves/Slot_2/savegame.das`
with the read-only oracle (`dao_port.gff4`):

- Player character struct 16208 has field `16950` (`SavegamePlayerMorph`,
  GFF4 FieldIds.h line 2139) of type uint8 list, length **53,270 bytes** in the
  sampled save. Bytes begin `GFF V4.0PC  MORPV0.1`.
- Parsing the blob with `read_gff4_bytes` yields type `MORP`, data_offset 320,
  5 templates, and top-level fields:
  - `2` string `"Head_Morph\0"`
  - `23000` string list of 6 meshes:
    `HM_UHM_BASa_0`, `hm_uem_basa_0`, `hm_har_hb4a_0`, `""`, `""`,
    `hm_ulm_basa_0`
  - `23001` string list of 12 texture names (skin, lip, eye, hair, makeup, blush,
    tattoo, stubble slots), e.g. `t1_skn_001`, `t3_eye_grn`, `t3_har_dbr`,
    `T1_TAT_BLK` ...
  - `23002` struct list of 42 morph nodes (`cheek_left`, `tongue1`, `FaceM1`,
    `lowerLip_left`, ...); node `FaceM1` carries fields 4 (vec3), 8013 (uint),
    8024 (float32 array), and 23004/23005/23006 texture/vector/float parameter
    lists.
- The save also has `SavegameAppearanceMorphName = 16328` (string; empty in the
  sampled save) in the player appearance struct, and `SavegameStatList` etc as
  documented in phase141/146.
- Our port save model does not yet parse/emit 16950; phase150 carries the
  Hair-group overrides into the new-game viewer session through `--hero-morph`,
  and storing the embedded `MORP` blob for reload is the next step.
