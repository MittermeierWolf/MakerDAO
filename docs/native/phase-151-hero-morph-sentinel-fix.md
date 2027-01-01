# Phase 151 — Fix chargen launch crash from `--hero-morph` sentinel validation

## Symptom

Starting a game from the character creator failed immediately at the viewer launch:

```
dao-game: Chargen -> bhn100ar_castle_cousland (race human class warrior gender male origin 5, template player_placeholder_human_m, morph HM_CPS_P03.mop, name Aedan Cousland)
dao-area-view: --hero-morph expects hair|beard|hairtint|browtint|eyebrows|stubble
dao-game: loading screen animated 0 frame(s) over 0 ms while the area loaded
```

## Cause

`dao-game` always forwards `--hero-morph` with six tokens. When no Hair-group
override was touched, the eyebrows/stubble tokens are the untouched sentinel `-2`
(`-|-|-|-|-2|-2`). `parse_viewer_options` accepted the tokens but then validated
`hero_morph.eyebrows` with `-1..3`, rejecting `-2`. The parser returned
`status=2` with the error message, so the viewer exited before loading the area and
the game appeared to crash/hang on the loading screen.

## Fix

- Allow `-2` (untouched sentinel) in the `--hero-morph` eyebrows validation
  (`-2..3`, with `-1..3` still handling disable/shape when explicit).
- Added `native/tests/viewer_options_tests.cpp` (`dao_add_test(viewer-options ...)`):
  - accepts the chargen default spec `-|-|-|-|-2|-2` and leaves all overrides off;
  - parses an explicit `hair|beard|hairtint|browtint|eyebrows|stubble` spec;
  - recognises `none` as beard removal and `-1` eyebrows;
  - rejects out-of-range eyebrows (`4`) and stubble (`16`).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 56/56 passed;
  `.venv/bin/pytest -q` 528 passed / 20 skipped.
- Reproduced the user's launch parameters headlessly without the crash:
  `dao-area-view <root> --area bhn100ar_castle_cousland --player
  player_placeholder_human_m --player-morph HM_CPS_P03.mop
  --hero-morph '-|-|-|-|-2|-2' --offscreen ...` builds the player body
  (`meshes 9 vertices 13605 bones 133`) and loads the area instead of rejecting
  the options.
