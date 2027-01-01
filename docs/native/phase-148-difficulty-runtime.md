# Phase 148 — Difficulty runtime state and GetGameDifficulty

## What changed

- Added `GameState::game_difficulty` (native `dao::content::GameState`, Python
  `dao_port.script_vm.GameState`), default `1` (Normal), matching the retail
  `difficulty.gda` row ids 0 Casual / 1 Normal / 2 Hardcore / 3 Nightmare.
- Implemented engine routine 15 `GetGameDifficulty()` in both the native VM
  (`kGetGameDifficulty = 15`) and the Python oracle (`GET_GAME_DIFFICULTY = 15`),
  returning that integer state value; previously both threw `UnimplementedRoutine`.
- `ViewerOptions` adds `--hero-difficulty <0..3>` (default 1, rejects out-of-range
  or non-numeric input with `dao-area-view: --hero-difficulty expects 0..3`).
  `dao-area-view` sets `script_state->game_difficulty` and logs
  `script: game difficulty <n>` when it differs from 1.
- `dao-game`'s chargen launch forwards `ChargenSelection::difficulty_id` as
  `--hero-difficulty` (and clears the launch variable at the same non-chargen
  sites as the other hero flags).
- Tests:
  - Python `test_game_difficulty_query` runs a synthetic `GetGameDifficulty()`
    call against default state (1) and with `game_difficulty=2`;
  - native `test_hero_properties_and_abilities` adds the same synthetic call,
    checking 1 by default and 2 after setting `state.game_difficulty`.

## Verification

- Clean build; `ctest --test-dir native/build` 55/55 passed; `.venv/bin/pytest -q`
  528 passed / 20 skipped.
- `parity.py --only script_run`: `oracle=253 native=253 matched=253 mismatched=0`
  PASS — adding routine 15 in both VMs did not disturb the script corpus.
- Headless `dao-area-view --area bhn100ar_castle_cousland --player
  player_placeholder_human_f --hero-difficulty 2` logs `script: game difficulty 2`;
  passing `4` reports `dao-area-view: --hero-difficulty expects 0..3`.

## Facts (difficulty.gda)

Resolved from `packages/core/patch/patch003.erf` (1016 bytes, sha256
`f303597c5b51a9ed3fea00d2f5adc92101d5d84d5eb69b2418df0e40123e547d`; 3-container
tie resolution note). GDA rows (id, label, label strref constants 10006/10007):
- 0 Casual (strref 371126, description 398111, name 10012 Casual)
- 1 Normal (strref 371127, description 398112, name Normal)
- 2 Hardcore (strref 371128, description 398113, name Hard)
- 3 Nightmare (strref 397737, description 398114, name Nmare)
Row numeric fields visible (10013..10025) differ by difficulty (e.g. armor/health/
damage multipliers); their exact column meanings are not yet mapped into combat.

## Still open

- Difficulty scaling of combat damage/XP/etc. uses no difficulty table yet; the
  runtime only exposes the selected row to scripts.
- Difficulty is not persisted in the save model (retail stores gameplay options in
  the profile/options INI rather than the save; port options menu already has its
  own `GameOptions.DifficultyLevel`).
- Non-Preset face/body morph sliders, provisional portrait backdrop palette, and
  non-animated expression remain later phases.
