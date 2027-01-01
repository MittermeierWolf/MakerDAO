# Reverse-engineering — Nose-group morph sliders (phase 158)

- DAODecomp `GUIPaperdoll::ApplySliderValues` maps nose sliders to face morph
  target pairs (all use mesh 0 base `UH_UHM_BASa_0`):
  - id22 Bridge Depth: `sliders[22]` negative `UH_NOS_07a_0`, positive `UH_NOS_08a_0`
  - id23 Bridge Width: negative `UH_NOS_09a_0`, positive `UH_NOS_10a_0`
  - id24 Nose Height: negative `UH_NOS_11a_0`, positive `UH_NOS_18a_0`
  - id25 Nose Depth: positive `UH_NOS_35a_0`, negative `UH_NOS_36a_0`
  - id26 Tip Width: negative `UH_NOS_13a_0`, positive `UH_NOS_15a_0`
  - id27 Nose Size: negative `UH_NOS_33a_0`, positive `UH_NOS_34a_0`
  - id28 Tip Depth: positive `UH_NOS_37a_0`, negative `UH_NOS_38a_0`
  - id29 Nostril Width: positive `UH_NOS_01a_0`, negative `UH_NOS_02a_0`
- `GetMorphSliderScales` id22..29 tables `(lo, hi)` by race/gender index
  (human m0 f1, dwarf m2 f3, elf m4 f5), dev values:
  - 22: (1.0,0.6),(0.6,0.6),(1.0,1.0),(0.6,1.0),(0.6,1.0),(0.6,0.3)
  - 23: (0.8,1.0),(0.2,0.8),(1.0,1.0),(0.3,0.6),(1.0,1.0),(0.2,0.5)
  - 24: (0.5,0.6),(0.5,0.6),(0.6,0.8),(0.5,0.6),(0.5,0.6),(0.5,0.4)
  - 25: (1.0,0.8),(0.6,0.6),(1.0,1.0),(0.6,1.0),(0.6,0.6),(0.6,0.4)
  - 26: (0.8,1.0),(0.2,0.8),(1.0,1.0),(0.3,1.0),(0.5,0.8),(0.2,1.0)
  - 27: (0.4,1.0),(0.3,0.8),(1.0,1.0),(0.3,1.0),(0.5,0.8),(0.3,0.6)
  - 28: (0.8,0.8),(0.6,0.8),(1.0,1.0),(0.6,1.0),(0.6,0.6),(0.4,0.8)
  - 29: (0.6,0.6),(0.3,1.0),(1.0,1.0),(0.3,1.0),(0.4,0.6),(0.3,0.5)
- Nose shape slider id30 (`GetNoseShapeCount`/`GetNoseShapeTarget`): count
  6/4/6/6/5/6 by race/gender; target names & weights:
  - human male: CHM_04,02,01,03,05,06 weights .8,.8,.8,.8,1,1
  - human female: CHF_02,04,01,03 weights .9,.7,.8,.7
  - dwarf male: CDM_04,03,08,09,01,02 weights .6,.8,.6,.7,1,.7
  - dwarf female: CDF_06,03,05,01,01,04 weights .1,.6,.5,.7,.5,.6
  - elf male: CEM_04,03,05,02,01 weights .7,.8,.8,.8,.6
  - elf female: CEF_03,02,06,01,04,05 weights .6,.7,.7,.8,.8,.8
  All prefixed `UH_` with `a_0` (e.g. `UH_CHM_04a_0`); selected shape is applied
  positive-side on `UH_UHM_BASa_0`.
