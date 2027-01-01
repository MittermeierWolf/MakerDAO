# Reverse-engineering — Neck / Ears morph sliders (phase 161)

- DAODecomp `GUIPaperdoll::ApplySliderValues` ids 31..33, face mesh 0 base
  `UH_UHM_BASa_0`:
  - id31 Ear Height: neg `UH_EAR_01a_0`, pos `UH_EAR_06a_0`
  - id32 Ear Size: pos `UH_EAR_03a_0`, neg `UH_EAR_05a_0`
  - id33 Neck Thickness: neg `UH_NEC_02a_0`, pos `UH_NEC_03a_0`
- `GetMorphSliderScales` ids 31..33 `(lo, hi)` by race/gender index (human m0 f1,
  dwarf m2 f3, elf m4 f5):
  - 31 Ear Height: (1,0.6),(0.6,1),(1,1),(1,1),(1,0.6),(1,1)
  - 32 Ear Size: (0.2,1),(0.2,1),(1,1),(1,1),(0.4,1),(0.4,1)
  - 33 Neck Thickness: (1,0.4),(0.6,0.4),(1,0.4),(0.6,1),(0.8,0.2),(0.4,0.3)
- `SetEarSize` calls `SliderWeightFromValue(0x20, &value, false, false)`
  (invert=false, isSigned=false) while the slider range is -1..1; the weight is
  `(value + 1) * 0.5 * (lo + hi) - lo`, which can be negative or positive and
  feeds the negative `UH_EAR_05` / positive `UH_EAR_03` targets.
  `SetEarHeight` and `SetNeckThickness` use signed mapping
  (`value < 0 ? lo*value : hi*value`, no invert).
