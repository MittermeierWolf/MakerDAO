# Phase 152 — Hair-group overrides on the cutscene PLAYER body

## Symptom

After phase150, slider changes (Hair/Beard/Hair & Beard Color/Eyebrows/Stubble/
Eyebrow Color) showed on the walking in-game body but cutscenes still rendered
the selected `.mop` preset unchanged, because cutscene roles bind a separate
`PLAYER` creature body.

## Cause

`--player-morph` was applied to both `setup_player_body` (walking body) and the
cutscene role body in `actor_binding.cpp` (phase138), but the phase150
`--hero-morph` overrides were wired only into `PlayerSetupState` for
`setup_player_body`. The synthetic/preloaded `PLAYER` role body built by
`bind_placed_creatures` therefore loaded the preset `.mop` without
`apply_head_morph_overrides`.

## Fix

- `ActorBindingState` now carries `const HeadMorphOverrides* morph_overrides`.
- In `dao-area-view.cpp`, the startup `ActorBindingState` initializer sets
  `.morph_overrides = &hero_morph`.
- In `actor_binding.cpp`, after the selected `.mop` morph is loaded (and before
  the live body's tints/facial-hair fields and geometry are assembled), an
  object whose tag lowercases to `player` applies
  `apply_head_morph_overrides(manager, *state.morph_overrides, morph)`. This
  covers dialog player objects, cut-role `PLAYER` synthetic bodies and
  standalone `--cut` passes launched from `dao-game` (which already receive
  `--player`, `--player-morph` and `--hero-morph`).
- NPC bodies are untouched; all existing callers without overrides keep their
  previous behaviour.

## Verification

- Clean build; `ctest --test-dir native/build` 56/56 passed; `.venv/bin/pytest -q`
  528 passed / 20 skipped.
- Headless cut 26080 (`--cut-time 1`, `--player player_placeholder_human_f`,
  `--player-morph HF_CPS_P01.mop`) with `DAO_TRACE_VIEWER=1 DAO_AREA_DEBUG=1`:
  - preset-only run: `actor PLAYER meshes: ... hf_har_ha3a_0.mmh ...`
  - with `--hero-morph 'hf_har_hd2a_0|-|t3_har_blk|t1_stb_blk|-2|-2'`:
    `player morph overrides: hair=hf_har_hd2a_0 beard=- hair_tint=t3_har_blk
    brow_tint=t1_stb_blk eyebrows=-2 stubble=-2` and
    `actor PLAYER meshes: ... hf_har_hd2a_0.mmh ...`
  The cut-scene role body now carries the overridden hair mesh/textures before
  geometry/tint/facial-hair finalize, matching the in-game body; previously it
  kept `hf_har_ha3a_0` and the preset tint.

## Note

The 26080 camera shot frames the other cut actors; the synthetic `PLAYER` role
is still built and bound through this path, and the mesh swap is visible in the
trace regardless of camera. For a full visual check of the player-facing cut,
use any origin/dialogue cut that frames the `PLAYER` role with the same
`--hero-morph` spec.
