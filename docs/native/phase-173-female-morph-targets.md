# Phase 173 — Face shape sliders and preset targets for all races/genders

## Bug

Mouth sliders (and the other shared face-shape sliders plus the `.mop` preset
weights that use the same targets) only changed geometry on human/elf male
characters. Female humans/elves/dwarves and dwarf males ignored mouth, nose,
cheek, brow, jaw, ear/neck and eye-shape/lash morph targets.

`apply_head_morph_targets` selected a target submesh by comparing its material
name with the base submesh material. Shared shape targets (`UH_MTH_*`,
`UH_NOS_*`, `UH_CHK_*`, ... and `UHM_CHF_*`) all use the male face material
`uh_hed_masa` (see `docs/reverse-engineering/phase-173-female-morph-targets.md`),
while the female base head uses `uh_hed_fema` and dwarf-male uses
`UH_HED_DWFa`. Material equality therefore rejected every shared target on
those bases (and female lashes use `pf_ulm_basa` vs male `pm_ulm_bas`). Retail
`ObjectNodeMeshBlueprint::ApplyMorph` matches target nodes by node name, not
material; all bases and targets share the same 1872-unique-vertex face topology.

## Fix

`apply_head_morph_targets` now falls back to matching the target submesh's role
suffix after the last underscore (`FaceM1`, `EyesM1`, `LashesM1`) when no
material-equal submesh exists, then keeps the existing unique-count / index
alignment checks. Exact material matching is still preferred, so male paths are
unchanged. Also added `DAO_MORPH_DEBUG` logging of parsed `.mop` meshes and
weights (`read_head_morph`) while diagnosing.

## Verification

- Live Xvfb Vulkan run on human female warrior, Mouth category, clicking Mouth
  Height / Lip Size / Mouth Width / Overbite to extremes:
  `DAO_MORPH_DEBUG` shows `morph targets: model=hf_uhm_bas_0.msh
  material=uh_hed_fema ... applied=2..6` (was `applied=0` for face), and
  screenshots show the mouth visibly widening/fulling/opening without mesh
  corruption; face region pixel diff over the slider sequence increased
  progressively (7k -> 18k changed pixels).
- Female preset `HF_CPS_P01.mop` (weights `UH_UHM_BASa_0=-0.75,
  UHM_CHF_12a_0=+0.75`, `ULM_CHF_12a_0`, ...) now applies its face/lash targets;
  `hf_uhm_bas_0.msh` reports applied targets in the debug log.
- Regression risk: male human/elf exact-material path unchanged; role fallback
  is only consulted when materials differ, and non-head body submeshes have no
  matching role suffix.
- `ctest --test-dir native/build --output-on-failure` 56/56;
  `.venv/bin/pytest -q` 529 passed, 20 skipped.
