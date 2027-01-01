# Reverse-engineering — Mouth-group morph sliders (phase 159)

- DAODecomp `GUIPaperdoll::ApplySliderValues` mouth pairs, all face mesh 0 base
  `UH_UHM_BASa_0`:
  - id0 Mouth Height (`SetMouthHeight`): negative `UH_MTH_05a_0`, positive
    `UH_MTH_14a_0`
  - id1 Lip Size (`SetLipSize`): negative `UH_MTH_08a_0`, positive
    `UH_MTH_07a_0`
  - id2 Mouth Width (`SetMouthWidth`): negative `UH_MTH_11a_0`, positive
    `UH_MTH_17a_0`
  - id3 Overbite / Underbite (`SetOverbiteUnderbite`): negative
    `UH_MTH_12a_0`, positive `UH_MTH_13a_0`
- `GetMorphSliderScales` ids 0..3 `(lo, hi)` by race/gender index (human m0 f1,
  dwarf m2 f3, elf m4 f5):
  - 0: (0.8,0.8),(0.6,0.6),(0.8,0.6),(0.8,0.6),(0.8,0.8),(0.6,0.6)
  - 1: all (1.0,1.0)
  - 2: (0.8,1.0),(0.6,0.6),(1.0,1.0),(0.8,1.0),(0.7,0.6),(0.5,1.0)
  - 3: all (1.0,1.0)
- Slider entries (`BuildSliderEntries`) ranges are -1..1 for all four mouth
  sliders, integer=false.
