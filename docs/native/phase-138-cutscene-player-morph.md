# Phase 138 — Cutscene player body uses the chosen head preset

## Bug

Starting a new game from the character creator showed the chosen head preset on the
walking player body, but cutscenes always showed the origin template's default head
morph (the "same character" in every cutscene).

## Root cause

`--player-morph` was only consumed by `setup_player_body` / `build_player_body` for
the walking `PlayerBody`. Dialogue line cuts and standalone cuts bind a separate
`PLAYER` creature body built from the player template (`dialog_player_object` /
synthetic cut role) through `dao::viewer::bind_placed_creatures` in
`native/src/viewer/actor_binding.cpp`. That path read the `HeadMorph` from the
placeholder `.utc` (or `default_head_morph`), never the selected character-creator
`.mop`, so both the face/hair morph and its textures were the origin default.

## Fix

- `ActorBindingState` carries `player_morph` (`--player-morph`); in
  `bind_placed_creatures`, any creature whose tag is `PLAYER` uses
  `read_head_morph(manager, player_morph)` instead of the template head morph
  (falling back to the template/default only when the override is empty or
  unreadable). Normal NPCs are unchanged.
- Standalone cut passes launched from `dao-game` now also receive `--player
  <player_template>` and `--player-morph <morph>`, so cuts that bind a `PLAYER` role
  in their own pass use the selected placeholder/template + preset as well.
- A `DAO_TRACE_VIEWER` trace line logs when the override applies:
  `actor binding: PLAYER uses morph <file> (<N> meshes)`.

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55;
  `.venv/bin/pytest -q` 524 passed / 20 skipped.
- Headless `dao-area-view "$DAO_ROOT" --area bhn100ar_castle_cousland --cut 26080.cut
  --cut-time 4 --player player_placeholder_human_f --player-morph HF_CPS_P02.mop
  --offscreen ...` with `DAO_TRACE_VIEWER=1`:
  `cut role PLAYER template=player_placeholder_human_f`,
  `actor binding: PLAYER uses morph HF_CPS_P02.mop (4 meshes)`,
  `cut actor PLAYER clips=5 visible=1`, and the frame renders the player body in the
  cut. Repeating for HF_CPS_P01/P05/P08/HF_PCC_B01 logs each selected morph file; the
  head textures/meshes now come from the chosen preset.
- `--player-morph` continues to drive the walking body unchanged.
