# Reverse-engineering — Morph target submesh matching across race/gender (phase 173)

Resolved from the retail install with the Python oracle
(`ResourceManager` + `read_entry_payload` + `read_mmh_bytes` from
`dao_port.model`); all payloads below resolve from
`packages/core/patch/patch002.erf`.

| Entry | sha256 | Submesh (name, material) | Vertices / unique |
|---|---|---|---|
| `hf_uhm_basa_0.mmh` | `6cdafac257ccf229a8db85f9ae6128b4166a0b416197c8bb523949362a761ca2` | `HF_UHM_BAS_FaceM1`, `uh_hed_fema` | 2280 / 1872 |
| `hm_uhm_basa_0.mmh` | `5d760dea841d8a873028f6d15cd9f874238b9dd992da421bcc7e055a707b91b7` | `HM_UHM_BAS_FaceM1`, `uh_hed_masa` | 2282 / 1872 |
| `dm_uhm_basa_0.mmh` | `d1e0038c65dc5bc476abf61b53aca2e83cb73e3310687fdc4d7bf2fb6c120bc5` | `DM_UHM_BAS_FaceM1`, `UH_HED_DWFa` | 2282 / 1872 |
| `hf_ulm_basa_0.mmh` | `a33fa3c49fc01e7ccd142113138a1fba61226dfe0e3c31221d3cbbfcb98a57a4` | `HF_ULM_BAS_LashesM1`, `pf_ulm_basa` | 271 / - |
| `uh_mth_05a_0.mmh` | `35a07ed759a6632871e3c1a1f4a014bdd5140e4702f550c809b2fc2c03be0b90` | `UH_MTH_05_FaceM1`, `uh_hed_masa` | 2216 / 1872 |
| `uh_mth_14a_0.mmh` | `837e7198351085b8f972e49e2e5171507e51a7deb53fea0b14dea545298a1e28` | `UH_MTH_14_FaceM1`, `uh_hed_masa` | 2209 / 1872 |
| `uh_nos_07a_0.mmh` | `847c3dc06148a4706596d5fec732b4a8cd25c47a5cdbb9c1719752c8f2f402bb` | `UH_NOS_07_FaceM1`, `uh_hed_masa` | 2210 / 1872 |
| `uhm_chf_07a_0.mmh` | `b701db12e00c34bf3e75b4c779f8449873d7f542f306964cf8a6d7312b1e1391` | `UHM_CHF_07_FaceM1`, `uh_hed_masa` | 2208 / 1872 |
| `ulm_chf_07a_0.mmh` | `70a6792b8b6f2a205e3385fa08c3b4f989cd827392cacc248ca6f082cbb3955c` | `ULM_CHF_07_LashesM1`, `pf_ulm_basa` | 271 / - |

Facts:

- The shared shape targets (`uh_mth_*`, `uh_nos_*`, `uh_chk_*`, `uh_brw_*`,
  `uh_jaw_*`, `uh_ear_*`, `uh_nec_*`, `uhm_chf_*`) all carry the male face
  material `uh_hed_masa`, regardless of which race/gender they are used for.
- Female base head (`hf_/ef_/df_uhm_basa_0`) uses `uh_hed_fema`; dwarf male base
  head uses `UH_HED_DWFa`; male human/elf base heads use `uh_hed_masa`.
  Female lashes use `pf_ulm_basa` while male/dwarf-female lashes use
  `pm_ulm_bas`.
- All base/target face submeshes share the same topology (`unique = 1872`
  adjacent-position runs, index count 10788), so the target deltas apply to any
  race/gender base head.
- DAODecomp `GraphicsStructures::ObjectNodeMeshBlueprint::ApplyMorph`
  (`0x0057D940`) looks up the target node via
  `Morph::FindBlueprintNode(target, *GetName())` and matches the node by
  name; it does not require the target submesh material to equal the base
  material. Our C++ port previously selected the target submesh by material
  equality only, so female and dwarf-male bases rejected every shared face and
  lash target (female human/elf/dwarf sliders silently did nothing; elf/human
  male worked). Verified via `dao-chargen-shot` / live Xvfb log
  `DAO_MORPH_DEBUG=1`: female `HF_CPS_P01.mop` has weights
  `UH_UHM_BASa_0=-0.75, UHM_CHF_12a_0=+0.75` etc., but `apply_head_morph_targets`
  reported `applied=0` for `hf_uhm_bas_0.msh` before the fix.
- Matching rule now: prefer a target submesh with the same material; otherwise
  match the submesh role suffix after the last underscore (`facem1`, `eyesm1`,
  `lashesm1`), then apply the existing unique-count alignment check.
