# Reverse-engineering — Jaw/Cheeks-group morph sliders (phase 160)

- DAODecomp `GUIPaperdoll::ApplySliderValues` ids 11..21, face base
  `UH_UHM_BASa_0`:
  - id11 Cheekbone Depth: neg `UH_CHK_01a_0`, pos `UH_CHK_06a_0`
  - id12 Cheekbone Width: neg `UH_CHK_02a_0`, pos `UH_CHK_03a_0`
  - id13 Cheek Shallow / Full: positive only `UH_CHK_07a_0` (range 0..1, invert)
  - id14 Cheekbone Height: neg `UH_CHK_13a_0`, pos `UH_CHK_08a_0`
  - id15 Cheek Width: positive only `UH_CHK_04a_0` (range 0..1)
  - id16 Brow Depth: pos `UH_BRW_01a_0`, neg `UH_BRW_02a_0`
  - id17 Brow Height: pos `UH_BRW_04a_0`, neg `UH_BRW_05a_0`
  - id18 Chin Height: neg `UH_JAW_02a_0`, pos `UH_JAW_06a_0`
  - id19 Chin Depth: neg `UH_JAW_03a_0`, pos `UH_JAW_04a_0`
  - id20 Chin Width: neg `UH_JAW_05a_0`, pos `UH_JAW_07a_0`
  - id21 Jaw Width: neg `UH_JAW_09a_0`, pos `UH_JAW_10a_0`
- `GetMorphSliderScales` ids 11..21 `(lo, hi)` by race/gender index (human m0 f1,
  dwarf m2 f3, elf m4 f5):
  - 11: (0.4,1),(1,1),(1,1),(1,1),(0.4,1),(0.4,1)
  - 12: (0.5,0.4),(0.5,0.4),(1,0.4),(1,0.5),(0.5,0.4),(0.5,0.4)
  - 13: (1,1),(1,0.7),(1,1),(1,1),(1,1),(1,1)
  - 14: (1,0.5),(1,0.5),(0.1,0.5),(1,0.5),(1,0.5),(1,0.5)
  - 15: (1,0.4),(1,1),(1,1),(1,1),(1,1),(1,1)
  - 16: (1,1),(0.8,0.8),(1,1),(1,1),(1,0.8),(0.6,1)
  - 17: (1,0.8),(0.8,0.6),(1,1),(1,0.6),(1,0.6),(1,0.6)
  - 18: (0.8,0.8),(0.8,0.6),(1,1),(0.6,0.8),(0.8,0.8),(0.6,0.6)
  - 19: (1,0.6),(0.6,0.6),(1,1),(1,1),(1,0.6),(0.8,0.5)
  - 20: (0.8,1),(0.6,0.8),(1,1),(1,1),(0.6,1),(0.6,0.8)
  - 21: (0.6,0.4),(0.6,0.6),(1,0.5),(0.8,0.6),(0.6,0.8),(0.6,0.6)
- `SetCheekShallowFull` calls `SliderWeightFromValue(0xd, &value, true, true)`;
  `ReadSlidersFromRecipe` stores weight directly in `sliderValues`; positive
  weight maps to inverted slider value `(hi - weight)/hi` (0..1).
