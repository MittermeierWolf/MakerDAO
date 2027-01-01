# Phase 174 — Chargen body skin tone follows the head

## Bug

In character creation, changing Skin Tone recoloured the head but left exposed
body skin (arms/neck) at the preset colour; the same hero was uniformly tinted
once loaded in game.

## Cause

The phase-172 material-cache refactor stopped writing decoded textures into
`Batch::texture`/`Batch::tint_mask` for `PlayerBody`; `item.texture` and
`item.tint_mask` now point at the shared `MaterialResources`. The body skin-tint
branch in `player.cpp` still gated `skin_colour` on `batch.tint_mask.width > 0`,
which is always false now for body materials whose names do not contain
`_nud`/`_hed`/`_hnd`. The face still changed because its palette bake reads
`material_res.tint_mask` directly (and receives skin tone through
`tint_mask_colours[8]`). The in-game actor path (`actors.hpp::finalize`) used
`material.tint_mask`, so gameplay stayed correct.

## Fix

Use `material_res.tint_mask.width > 0` in the `PlayerBody` skin-tint condition,
matching the actor path and the face-palette decision.

## Verification

- Live Xvfb Vulkan run: elf male warrior, Appearance > Skin, Skin Tone from
  lightest to darkest: screenshots show face, neck and exposed upper arms
  changing to the same dark tan; changed-pixel diff spans the body rows, not
  just the head. `ctest --test-dir native/build --output-on-failure` 56/56,
  `.venv/bin/pytest -q` 529 passed, 20 skipped.
