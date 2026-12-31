# Reverse-engineering — Appearance voice / playersoundsets.gda (phase 140)

Resource: `playersoundsets.gda` (m2da_base table 212), resolved via ResourceManager
(`packages/core/patch/patch003.erf` tie winner), 2,910 bytes, SHA-256
`1239709362000ba0b9f4553839cb944d7aa7798fc3381a98cfb0cee59eb84a8c`.

Columns (labels in GDA): ID, Label (10006), StrIdName (10007), unknown 0/2 fields,
Gender (10009), SoundSet (10010), Race (10011).

- Gender uses `gender.gda` ids (1 male, 2 female); Race uses `race_base.gda` ids
  (1 dwarf, 2 elf, 3 human).
- 35 rows, 6 per male section and 5 per female human section. Labels/strrefs:
  - Wise 368753 -> `ss_pc_<x>_wise`
  - Cocky 368748 -> `ss_pc_<x>_cocky`
  - Experienced 368749 -> `ss_pc_<x>_exp`
  - Mystical 368750 -> `ss_pc_<x>_mystic`
  - Sultry 368751 -> `ss_pc_<x>_sultry`
  - Suave 368754 -> `ss_pc_<x>_suave`
  - Violent 368752 -> `ss_pc_<x>_violent`
  - Smart 368755 -> `ss_pc_<x>_smart`
  where `<x>` is `mhuman`, `fhuman`, `melf`, `felf`, `mdwarf`, `fdwarf`.
- `AppearanceSoundSetScene.as` builds `SoundSetList_mc` by iterating rows 1..N,
  filtering `Gender == RaceGenderScene.m_nGender && Race == RaceGenderScene.m_nRace`,
  displaying `GetTlkString(StrIdName)` (fallback `?Label`) and storing the `SoundSet`
  resource. The selected sound set is sent through `GUI.SetSoundSet` and
  `GUICharGen.CharGenSelectName`; the engine writes it to the save player's sound set
  field (already parsed as `SavedPlayer::sound_set` in savegame.cpp).
- Phase 140 native UI filters and orders rows the same way; group index 9 is
  `SOUNDSET_GROUP` in the scaleform scene.
