# Reverse-engineering — Head preset morph targets and Eyes sliders (phase 157)

- DAODecomp `Rendering/ObjectNodeMeshBlueprint.cpp` `ApplyMorph`
  (0x0057D940) and `ObjectNodeBlueprint.cpp` `ApplyMorph` (0x0057D5? slot)
  show head presets blend full model targets:
  `output_vertex = base_vertex + Σ_i weight_i * (target_i_vertex - base_vertex)`
  for target models matching the base node's material (`FindBlueprintNode` by
  node name).
- Vertex alignment across target/base meshes: duplicates are adjacent vertices
  with all three position axes equal to the previous vertex (`duplicates` flag,
  `uniqueCount = count - duplicates`). Targets whose `uniqueCount` differs from
  the base are skipped. The merge loop advances target/base independently,
  skipping extra target seams and rewinding target indices for extra base seams,
  then adds the weighted position delta.
- `GUIPaperdoll` `ApplySliderValues` / `SetSliderTargetWeight` show each shape
  slider maps to a positive/negative target pair (3 mesh prefixes UHM/UEM/ULM)
  and adjusts the base target weight (`UH_UHM_BASa_0` etc) so the weight sum is
  preserved. `SliderWeightFromValue` and `GetMorphSliderScales` (race/gender
  index: human m0 f1, dwarf m2 f3, elf m4 f5) supply the weight scale; eye
  spacing id 4, height id 5 (default 1,1), size id 6 (scales per race/gender).
- Eye shape table `GetEyeShapeTargets`: 4 shapes per race/gender pair
  (`UHM_CHM_09..12`/`UHM_CHF_07..10`/`UHM_CDM_02..05`/`UHM_CDF_02..05`/
  `UHM_CEM_03..06`/`UHM_CEF_02..05` faces with matching `ULM_*` lashes) and
  weights `{1,1,1,0.8}`, `{0.7,1,0.7,0.8}`, `{0.6,0.8,0.8,0.6}`,
  `{0.6,0.7,0.6,0.7}`, `{0.7,0.7,0.8,0.7}`, `{0.7,0.8,0.8,0.6}`.
- Eye shape slider id 10 range 0..4 (`0` = no eye-shape target; 1..4 selects a
  shape); spacing id 4, height id 5, size id 6.
- Field `23018` (`HeadPreset::weights`) is a list of structs with string field
  `23016` (model name) and float field `23017` (weight); the weights sum to 0 in
  sampled presets (`HM_CPS_P01` sum ~-4.2e-7, two identical head parts HM/HF
  `HF_CPS_P01` entries pair base -0.75 / target +0.75).
