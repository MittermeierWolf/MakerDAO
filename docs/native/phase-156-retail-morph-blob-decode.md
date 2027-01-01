# Phase 156 — Decode retail embedded MORP save blobs on load

## What changed

- Refactored `read_head_morph` in `native/src/viewer/appearance.cpp`: the document
  parsing body is now `parse_head_morph_document(document, entry, morph)`, used by
  both the resource-name reader and the new byte reader
  `read_head_morph_blob(std::span<const std::byte>, source)` (declared in
  `appearance.hpp`).
  The parser already understood the `.mor`-style top-level fields 23000 mesh list,
  23001 texture list, 23002 material nodes (`FaceM1` textures 23004 and vector
  parameters 23005 -> 0x59dd, including `mml_vTintMaskColours`,
  `g_vFacialHairColour/Weights`, `mml_vTattooParameters`, `mml_fAgeBlendWeight`),
  so the same code decodes retail save blobs.
- `dao-area-view` on `--load-save` now decodes a non-`DMORPH1` blob whose bytes
  start with `GFF ` through `read_head_morph_blob`; when it yields meshes it is
  stored in a new `saved_morph` optional and the log prints
  `save morph: embedded MORP blob <N> bytes decoded (<meshes> meshes, face=...
  hair=... skin=... eye=...)`. Unrecognized blobs log `unrecognized blob` and
  undecodable MORPs log `could not be decoded`.
- `saved_morph` is threaded into:
  - `PlayerSetupState::saved_morph` -> `build_player_body(..., saved_morph)` so
    the walking player body uses the save's decoded final morph (over the launch
    preset) when present;
  - `ActorBindingState::saved_morph` -> for the player-tagged object the cutscene /
    dialogue `PLAYER` body uses the decoded save morph instead of loading the
    preset `.mop`.
  Port `DMORPH1|preset|spec` envelopes still go through the preset + overrides
  path as in phase155.

## Verification

- Clean build; `ctest --test-dir native/build` 56/56 passed; `.venv/bin/pytest -q`
  529 passed / 20 skipped; `compare_savegame` on Aedan save 1240/1240 matched +
  byte-identical patch.
- Headless real-install save load of the retail Aedan save
  (`native/build/scratch/portable_test/Characters/Aedan/Saves/Slot_2/savegame.das`)
  logs:
  `save morph: embedded MORP blob 53270 bytes decoded (4 meshes,
  face=uh_hed_dwfa_0d hair=t3_har_dbr skin=t1_skn_001 eye=t3_eye_grn)`
  and then loads the area/player body normally.
- Port-envelope reload check from phase155 still logs
  `save morph: preset HF_CPS_P01.mop, overrides ...` and applies the overrides.

## Still open

- MPORP target-weight facial-shape morphs (23018 target weights) are still not
  decoded/applied, so Eyes/Nose/Mouth/Jaw/Neck shape sliders remain future work;
  decoded MORP face textures/tints/facial-hair/tattoo are applied.
- Saving a loaded retail save keeps its original embedded MORP bytes unchanged
  (the port does not re-encode retail MORP yet); port-created saves use the
  `DMORPH1` envelope.
