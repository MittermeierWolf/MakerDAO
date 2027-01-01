# Phase 157 — Head morph target blending, Eyes-group sliders and persistence

## What changed

### Morph target engine (appearance / bodies)
- `HeadMorph` now parses field `23018` (`HeadPreset::weights`) into
  `HeadMorph::ModelWeight { mesh, weight }` entries in both `.mop` presets and
  decoded `.mor`/save MORP blobs.
- New `apply_head_morph_targets(manager, morph, model, target_cache)` in
  `viewer/appearance.cpp` reproduces `ObjectNodeMeshBlueprint::ApplyMorph`:
  - caches target `.mmh`/`.msh` render models by name;
  - matches a target sub-mesh by material name (lower-case) to the base
    sub-mesh (`uh_hed_masa`, `pn_eye_nrma`, `pf_ulm_basa`, ...);
  - aligns vertices by consecutive duplicate-position runs (`duplicate_flags`,
    skipping/rewinding seam duplicates exactly as the engine does; unique count
    must match, otherwise the target is skipped);
  - accumulates `weight * (target_position - base_position)` per base vertex
    over all weighted targets (zero weights skipped; max scale matches the
    decompiled `ApplyMorph`);
  - applies the accumulated delta to `RenderVertex` positions.
  It runs in `build_player_body` (walking body, paperdoll/portrait previews) and
  in `actor_binding` for the player-tagged actor (cutscene/dialogue body), using
  the same per-body target cache.
- `DAO_MORPH_DEBUG` logs `morph targets: model=... material=... vertices=...
  weights=... applied=... max_delta=...` per base sub-mesh.

### Eyes group UI
- New `ChargenEyesSettings { shape=-2, spacing=-2, height=-2, size=-2,
  color=-2 }` on `ChargenSelection` plus `ChargenMenu::appearance_eyes_settings()`.
- Appearance group index 3 (`Eyes`) now draws five rows (retail order/layout,
  pointer hit test + click handling):
  - Eye Shape 0..4 (`Preset` when untouched);
  - Eye Spacing / Eye Height / Eye Size signed -1..1 in 0.05 steps (`Preset`
    when untouched; displayed with sign);
  - Eye Color list index from `ChargenData::eye_colors` (`Preset` when
    untouched).
- Preset cycling, race/gender changes and reset clear the Eyes overrides like
  Hair/Skin.

### Overrides, CLI spec, persistence
- `HeadMorphOverrides` gained eye shape target names/weight, spacing/height/
  size weights (pre-scaled using the race/gender `GetMorphSliderScales` table
  from GUIPaperdoll: spacing id4, height id5=1, size id6 for human/dwarf/elf
  male/female indices) and eye tint.
- `apply_head_morph_overrides`:
  - sets `morph.eye_tint`;
  - reconstructs slider target weights from the preset weights (removes the
    existing target weights, returns their sum to the mesh base
    `UH_UHM_BASa_0`/`UH_UEM_BASa_0`/`UH_ULM_BASa_0`, then applies the new
    signed slider weight to the negative/positive target, matching
    `SetSliderTargetWeight`/`ApplySliderValues`);
  - eye shape clears all 24 race/gender face+lash shape targets and applies the
    selected pair at the per-race/gender shape weight; shape 0 removes the
    preset shape.
- `chargen_overrides.hpp` resolves `ChargenEyesSettings` against
  `ChargenData::eye_colors` and race/gender tables; `--hero-morph` serialization
  now emits 6 hair tokens + 12 skin tokens (all `-` when only eyes are touched)
  + 7 eye tokens: `shape_face|shape_lashes|shape_weight|spacing_weight|
  height_weight|size_weight|eye_tint` (25 total). The parser accepts 6, 18 or 25
  tokens; 25-token specs still parse the 12 skin tokens as well.
- `dao-game` launch + portrait preview and `dao-chargen-shot` pass
  `selection.eyes` / `appearance_eyes_settings()` into the override resolver;
  the portrait preview cache key includes the serialized spec so eye changes
  re-render the portrait/paperdoll. Save field 16950 `DMORPH1|preset|spec`
  envelopes carry the 25-token spec and reload through the same parser.

## Verification

- `dao-chargen-shot` real install (with `native/build/menu`): new shots
  `11_appearance_eyes_group` and `12_appearance_eyes_changed`, logged
  `eye sliders: shape=4 spacing=-1.00 height=1.00 size=1.00 color=10`; vision
  check confirmed the five rows/labels/values and plausible head/portrait
  geometry with the selected eye colour visibly applied (last palette entry is
  pink). Preset-geometry morph-target logs showed base head weights applied.
- Headless `--hero-morph` / save reload verification:
  - default HM_CPS_P01 body: `morph targets: model=hm_uhm_bas_0.msh
    material=uh_hed_masa vertices=2282 weights=24 applied=18 max_delta=0.12118`
    and eye mesh `vertices=373 weights=24 applied=2 max_delta=0.00151`;
  - generated save with `DMORPH1|HM_CPS_P03.mop|...25-token spec...` loaded via
    `dao-area-view --load-save` logged `save morph: preset HM_CPS_P03.mop,
    overrides ...`, then applied 32 weights (29 preset + eye additions):
    head `applied=19`, eye mesh `applied=6`.
- Build clean; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. New tests: `chargen-menu` `appearance-eyes-sliders`
  (row clicks, values, preset reset) and `viewer-options`
  `test_eye_hero_morph_spec_parses` (25-token eye spec, `none` shape removal,
  combined skin+eye 25-token parse).

## Still open

- Nose, Mouth, Jaw/Cheeks and Neck/Ears slider groups are still placeholders; the
  morph-weight override machinery (pair target tables, scales, preset preserve
  logic) now exists to wire them.
- Eye Shape slider currently exposes 0..4 (`0` = no shape target), matching the
  decompiled slider range; verify against retail UI ordering/strings if needed.
- Normals are not recomputed after morph target deltas (engine `ApplyMorph`
  likewise only blends positions; lighting normals stay base).
